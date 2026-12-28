/*
 * sglumen.c - Standalone streaming LUMEN v1.0 helper & worker daemon.
 *
 * Commands:
 *   sglumen validate <file.lumen>
 *   sglumen inspect  <file.lumen>
 *   sglumen prev     <file.lumen> <out.png>
 *   sglumen decode-layer <file.lumen> <layer_idx> <out.rle> [--maxrun 72|125]
 *   sglumen proxy    <file.lumen> [out.lumen.goo] [--machine "Name"]
 *   sglumen serve    <file.lumen> [--maxrun 72|125]
 *
 * Build (ARMv7 glibc 2.28 via tools/build_sglumen.sh, or host gcc with zstddeclib.c).
 * Zero strtol/strtoull/atoi/sscanf/scanf; enforces ZSTD_d_windowLogMax = 23 (8 MB cap).
 */
#define _LARGEFILE64_SOURCE
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>

#define ZSTD_STATIC_LINKING_ONLY
#include "zstd.h"

#include "sglumen_crc.h"
#include "sglumen_json.h"
#include "sglumen_ree.h"
#include "sglumen_rle.h"
#include "sglumen_meta.h"
#include "sglumen_goo.h"

#ifdef SGL_HAVE_STB_PNG
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-value"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#include "stb_image.h"
#pragma GCC diagnostic pop
#endif

#define SGL_MAX_WINDOW_LOG   23u          /* 8 MB max zstd window on 116 MB printer RAM */
#define SGL_MAX_SLICE_BYTES  (16u << 20)  /* 16 MB safety cap per decompressed layer slice */
#define SGL_MAX_CHUNK_BYTES  (8u << 20)   /* 8 MB safety cap for metadata/dict chunks */
#define SGL_IN_BUF_SZ        65536u
#define SGL_OUT_BUF_SZ       65536u

typedef struct {
    int fd;
    uint64_t file_size;
    sgl_header_t hdr;
    uint32_t trailer_crc;
    sgl_chunk_t *chunks;
    sgl_head_t head;
    sgl_meta_t meta;
    sgl_sectors_t sectors;
    char *meta_json;
    size_t meta_json_len;
    char *prof_json;
    size_t prof_json_len;
    uint32_t ltbl_idx;
    int has_ltbl;
    sgl_ltbl_entry_t *ltbl;
    uint32_t ltbl_count;
    uint32_t *layer_off;          /* LTBL start index for each layer 0..total_layers-1 */
    uint32_t *layer_cnt;          /* sector entry count (1 + additional_sector_count) per layer */
    uint32_t max_sectors;
    uint32_t zdic_idx;
    int has_zdic;
    uint32_t zdic_id;
    uint8_t *zdic_bytes;
    size_t zdic_size;
    int has_prev;
    uint32_t prev_idx;
    int prev_role;
    int has_auth;
    int is_multi_sector;
    /* Persistent streaming decode state (for `serve` sequential layers) */
    ZSTD_DStream *ds;
    ZSTD_DDict *ddict;
    uint32_t active_layr_idx;
    uint64_t active_layr_pos;     /* bytes already consumed from decompressed frame */
    uint64_t active_layr_csize;   /* declared content size of active frame */
    uint64_t active_layr_in_rem;  /* remaining compressed bytes in active LAYR chunk */
    uint8_t *in_buf;
    size_t in_pos;
    size_t in_len;
    uint8_t *out_buf;
    size_t out_pos;
    size_t out_len;
    const char *err;
} sgl_doc_t;

static int sgl_parse_u32_str(const char *s, uint32_t *out)
{
    if (!s || !*s) return -1;
    uint64_t v = 0;
    for (const char *p = s; *p; p++) {
        if (*p < '0' || *p > '9') return -1;
        v = v * 10u + (uint64_t)(*p - '0');
        if (v > 0xFFFFFFFFu) return -1;
    }
    *out = (uint32_t)v;
    return 0;
}

static int sgl_pread_all(int fd, void *buf, size_t n, uint64_t off)
{
    uint8_t *p = (uint8_t *)buf;
    if (lseek64(fd, (off64_t)off, SEEK_SET) < 0)
        return -1;
    while (n > 0) {
        ssize_t r = read(fd, p, n);
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (r == 0) return -1;
        p += r;
        n -= (size_t)r;
    }
    return 0;
}

static int sgl_write_all(int fd, const void *buf, size_t n)
{
    const uint8_t *p = (const uint8_t *)buf;
    while (n > 0) {
        ssize_t w = write(fd, p, n);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

static void sgl_doc_reset_stream(sgl_doc_t *d)
{
    d->active_layr_idx = 0xFFFFFFFFu;
    d->active_layr_pos = 0;
    d->active_layr_csize = 0;
    d->active_layr_in_rem = 0;
    d->in_pos = d->in_len = 0;
    d->out_pos = d->out_len = 0;
}

static void sgl_doc_close(sgl_doc_t *d)
{
    if (d->ds) ZSTD_freeDStream(d->ds);
    if (d->ddict) ZSTD_freeDDict(d->ddict);
    free(d->in_buf);
    free(d->out_buf);
    free(d->chunks);
    free(d->ltbl);
    free(d->layer_off);
    free(d->layer_cnt);
    free(d->meta_json);
    free(d->prof_json);
    free(d->zdic_bytes);
    if (d->fd >= 0) close(d->fd);
    memset(d, 0, sizeof(*d));
    d->fd = -1;
}

static int sgl_decompress_buf(ZSTD_DStream *ds, ZSTD_DDict *ddict,
                              const uint8_t *src, size_t src_len,
                              uint8_t *dst, size_t dst_cap, size_t *out_len)
{
    if (ZSTD_DCtx_reset(ds, ZSTD_reset_session_only) != 0)
        return -1;
    ZSTD_DCtx_setParameter(ds, ZSTD_d_windowLogMax, (int)SGL_MAX_WINDOW_LOG);
    unsigned long long did = ZSTD_getDictID_fromFrame(src, src_len);
    if (did != 0) {
        if (!ddict) return -1;
        ZSTD_DCtx_refDDict(ds, ddict);
    } else {
        ZSTD_DCtx_refDDict(ds, NULL);
    }
    ZSTD_inBuffer in = { src, src_len, 0 };
    ZSTD_outBuffer out = { dst, dst_cap, 0 };
    size_t rc = 1;
    while (rc != 0) {
        rc = ZSTD_decompressStream(ds, &out, &in);
        if (ZSTD_isError(rc))
            return -1;
        if (rc != 0 && in.pos == in.size && out.pos == out.size)
            return -1;
    }
    *out_len = out.pos;
    return 0;
}

/* Read chunk payload; if zstd_compressed!=0, decompress into malloc'd buffer. */
static uint8_t *sgl_load_chunk(sgl_doc_t *d, const sgl_chunk_t *c,
                               int zstd_compressed, size_t *out_len)
{
    if (c->flags & SGL_CHUNK_FLAG_ENC) {
        d->err = "encrypted chunk not supported on printer";
        return NULL;
    }
    uint64_t stored = c->size_compressed ? c->size_compressed : c->size_uncompressed;
    if (stored > SGL_MAX_CHUNK_BYTES || c->size_uncompressed > SGL_MAX_CHUNK_BYTES) {
        d->err = "chunk exceeds memory cap";
        return NULL;
    }
    if (c->offset < 32u || c->offset > d->hdr.dir_offset ||
        stored > d->hdr.dir_offset - c->offset) {
        d->err = "chunk extent out of range";
        return NULL;
    }
    uint8_t *raw = (uint8_t *)malloc((size_t)(stored ? stored : 1u));
    if (!raw) { d->err = "oom"; return NULL; }
    if (stored && sgl_pread_all(d->fd, raw, (size_t)stored, c->offset) != 0) {
        free(raw); d->err = "chunk read failed"; return NULL;
    }
    if (!zstd_compressed) {
        *out_len = (size_t)stored;
        return raw;
    }
    if (!d->ds) {
        d->ds = ZSTD_createDStream();
        if (!d->ds) { free(raw); d->err = "zstd init failed"; return NULL; }
    }
    size_t cap = (size_t)(c->size_uncompressed ? c->size_uncompressed : 1u);
    uint8_t *dec = (uint8_t *)malloc(cap);
    if (!dec) { free(raw); d->err = "oom"; return NULL; }
    size_t got = 0;
    if (sgl_decompress_buf(d->ds, NULL, raw, (size_t)stored, dec, cap, &got) != 0 ||
        got != (size_t)c->size_uncompressed) {
        free(raw); free(dec); d->err = "chunk zstd decompress failed"; return NULL;
    }
    free(raw);
    *out_len = got;
    return dec;
}

static int sgl_doc_open(sgl_doc_t *d, const char *path, int verify_crc)
{
    memset(d, 0, sizeof(*d));
    d->fd = -1;
    d->active_layr_idx = 0xFFFFFFFFu;
    d->fd = open64(path, O_RDONLY);
    if (d->fd < 0) { d->err = "cannot open file"; return -1; }

    off64_t fsz = lseek64(d->fd, 0, SEEK_END);
    if (fsz < 40) {
        d->err = "file too small"; return -1;
    }
    d->file_size = (uint64_t)fsz;

    uint8_t tr[8];
    if (sgl_pread_all(d->fd, tr, 8, d->file_size - 8u) != 0 || !sgl_tag_eq(tr, "LEND")) {
        d->err = "missing LEND trailer"; return -1;
    }
    d->trailer_crc = sgl_le32(tr + 4);

    if (verify_crc) {
        uint8_t buf[65536];
        uint32_t crc = 0xFFFFFFFFu;
        uint64_t rem = d->file_size - 8u;
        if (lseek64(d->fd, 0, SEEK_SET) < 0) { d->err = "seek failed"; return -1; }
        while (rem > 0) {
            size_t want = rem > sizeof(buf) ? sizeof(buf) : (size_t)rem;
            ssize_t r = read(d->fd, buf, want);
            if (r <= 0) { d->err = "crc read failed"; return -1; }
            crc = sgl_crc32c_update(crc, buf, (size_t)r);
            rem -= (uint64_t)r;
        }
        if (sgl_crc32c_finish(crc) != d->trailer_crc) {
            d->err = "trailer CRC-32C mismatch"; return -1;
        }
    }

    uint8_t hb[32];
    if (sgl_pread_all(d->fd, hb, 32, 0) != 0 || sgl_parse_header(hb, &d->hdr) != 0) {
        d->err = "invalid LUMN header"; return -1;
    }
    if (d->hdr.version != 1u) { d->err = "unsupported lumen version"; return -1; }
    if (d->hdr.flags & SGL_FLAG_RETIRED_MASK) { d->err = "retired header flags set"; return -1; }
    if (d->hdr.flags & SGL_FLAG_ENCRYPTED) {
        d->has_auth = 1;
        d->err = "encrypted AUTH files not supported on printer";
        return -1;
    }
    if (d->hdr.flags & SGL_FLAG_MULTI_SECTOR) {
        d->is_multi_sector = 1;
    }
    uint64_t dir_bytes = (uint64_t)d->hdr.chunk_count * 32u;
    if (d->hdr.chunk_count == 0 || d->hdr.chunk_count > 65536u ||
        d->hdr.dir_offset < 32u || d->hdr.dir_offset + dir_bytes != d->file_size - 8u) {
        d->err = "invalid chunk directory bounds"; return -1;
    }

    d->chunks = (sgl_chunk_t *)calloc(d->hdr.chunk_count, sizeof(sgl_chunk_t));
    if (!d->chunks) { d->err = "oom"; return -1; }

    uint64_t sum_uncomp = 0;
    for (uint32_t i = 0; i < d->hdr.chunk_count; i++) {
        uint8_t db[32];
        if (sgl_pread_all(d->fd, db, 32, d->hdr.dir_offset + (uint64_t)i * 32u) != 0) {
            d->err = "dir read failed"; return -1;
        }
        sgl_parse_chunk_desc(db, &d->chunks[i]);
        const sgl_chunk_t *c = &d->chunks[i];
        if (c->offset == 0) continue;
        sum_uncomp += c->size_uncompressed;
        if (c->flags & SGL_CHUNK_FLAG_ENC) {
            d->err = "encrypted chunk not supported"; return -1;
        }
        uint64_t stored = c->size_compressed ? c->size_compressed : c->size_uncompressed;
        if (c->offset < 32u || c->offset > d->hdr.dir_offset ||
            stored > d->hdr.dir_offset - c->offset) {
            d->err = "chunk extent outside payload region"; return -1;
        }
        if (sgl_tag_eq(c->type, "EXTD") && (c->flags & 1u)) {
            d->err = "unimplemented critical EXTD chunk"; return -1;
        }
        if (sgl_tag_eq(c->type, "LTBL")) {
            d->has_ltbl = 1; d->ltbl_idx = i;
        } else if (sgl_tag_eq(c->type, "ZDIC")) {
            d->has_zdic = 1; d->zdic_idx = i;
        } else if (sgl_tag_eq(c->type, "PREV")) {
            int role = (int)(c->flags & 0x0Fu);
            static const int rank[4] = { 1, 0, 2, 3 }; /* prefer 1=large, 0=unspec, 2=small, 3=icon */
            if (!d->has_prev || (role < 4 && rank[role] < rank[d->prev_role])) {
                d->has_prev = 1; d->prev_idx = i; d->prev_role = role < 4 ? role : 3;
            }
        }
    }
    if (d->hdr.total_uncompressed_size != 0 && d->hdr.total_uncompressed_size != sum_uncomp) {
        d->err = "total_uncompressed_size mismatch"; return -1;
    }

    /* HEAD must be chunk 0 */
    if (!sgl_tag_eq(d->chunks[0].type, "HEAD") || d->chunks[0].offset == 0) {
        d->err = "missing HEAD chunk at index 0"; return -1;
    }
    size_t hlen = 0;
    uint8_t *hdata = sgl_load_chunk(d, &d->chunks[0], 0, &hlen);
    if (!hdata) return -1;
    if (sgl_parse_head(hdata, hlen, &d->head) != 0) {
        free(hdata); d->err = "invalid HEAD chunk"; return -1;
    }
    free(hdata);

    /* Find and parse META */
    int found_meta = 0;
    for (uint32_t i = 0; i < d->hdr.chunk_count; i++) {
        if (d->chunks[i].offset != 0 && sgl_tag_eq(d->chunks[i].type, "META")) {
            size_t mlen = 0;
            uint8_t *mdata = sgl_load_chunk(d, &d->chunks[i], 1, &mlen);
            if (!mdata) return -1;
            if (sgl_parse_meta((const char *)mdata, mlen, &d->meta) != 0) {
                free(mdata); d->err = "invalid META JSON"; return -1;
            }
            if (sgl_parse_meta_sectors((const char *)mdata, mlen, &d->meta, &d->sectors) != 0) {
                free(mdata); d->err = "invalid META.sectors JSON"; return -1;
            }
            d->meta_json = (char *)malloc(mlen + 1);
            if (d->meta_json) {
                memcpy(d->meta_json, mdata, mlen);
                d->meta_json[mlen] = '\0';
                d->meta_json_len = mlen;
            }
            free(mdata);
            found_meta = 1;
            break;
        }
    }
    if (!found_meta) { d->err = "missing META chunk"; return -1; }

    /* Optional PROF */
    for (uint32_t i = 0; i < d->hdr.chunk_count; i++) {
        if (d->chunks[i].offset != 0 && sgl_tag_eq(d->chunks[i].type, "PROF")) {
            size_t plen = 0;
            uint8_t *pdata = sgl_load_chunk(d, &d->chunks[i], 1, &plen);
            if (!pdata) return -1;
            d->prof_json = (char *)malloc(plen + 1);
            if (d->prof_json) {
                memcpy(d->prof_json, pdata, plen);
                d->prof_json[plen] = '\0';
                d->prof_json_len = plen;
            }
            free(pdata);
            break;
        }
    }

    /* Optional ZDIC */
    if (d->has_zdic) {
        size_t zlen = 0;
        uint8_t *zdata = sgl_load_chunk(d, &d->chunks[d->zdic_idx], 0, &zlen);
        if (!zdata) return -1;
        if (zlen < 12 || sgl_le32(zdata) != 1u) {
            free(zdata); d->err = "invalid ZDIC header"; return -1;
        }
        uint32_t did = sgl_le32(zdata + 4);
        uint32_t dsz = sgl_le32(zdata + 8);
        if (dsz > 112640u || (size_t)(12u + dsz) != zlen) {
            free(zdata); d->err = "invalid ZDIC size"; return -1;
        }
        d->zdic_id = did;
        d->zdic_size = dsz;
        d->zdic_bytes = (uint8_t *)malloc(dsz ? dsz : 1u);
        if (!d->zdic_bytes) { free(zdata); d->err = "oom"; return -1; }
        if (dsz) memcpy(d->zdic_bytes, zdata + 12, dsz);
        free(zdata);
    }

    /* Required LTBL */
    if (!d->has_ltbl) { d->err = "missing LTBL chunk"; return -1; }
    size_t llen = 0;
    uint8_t *ldata = sgl_load_chunk(d, &d->chunks[d->ltbl_idx], 0, &llen);
    if (!ldata) return -1;
    if (llen < 16 || sgl_le32(ldata) != 1u) {
        free(ldata); d->err = "invalid LTBL header"; return -1;
    }
    uint32_t lcount = sgl_le32(ldata + 4);
    uint32_t esize = sgl_le32(ldata + 8);
    uint32_t ecount = sgl_le32(ldata + 12);
    if (lcount != d->head.total_layers || esize < 28u ||
        llen != (size_t)(16u + (uint64_t)ecount * esize)) {
        free(ldata); d->err = "invalid LTBL geometry"; return -1;
    }
    d->ltbl = (sgl_ltbl_entry_t *)calloc(ecount ? ecount : 1u, sizeof(sgl_ltbl_entry_t));
    if (!d->ltbl) { free(ldata); d->err = "oom"; return -1; }
    d->ltbl_count = ecount;
    for (uint32_t i = 0; i < ecount; i++) {
        const uint8_t *ep = ldata + 16u + (size_t)i * esize;
        d->ltbl[i].data_size = sgl_le32(ep + 0);
        d->ltbl[i].first_lrov = sgl_le32(ep + 4);
        d->ltbl[i].first_layr = sgl_le32(ep + 8);
        d->ltbl[i].additional_sector_count = sgl_le32(ep + 12);
        d->ltbl[i].data_offset = sgl_le64(ep + 16);
        d->ltbl[i].sector_id = sgl_le32(ep + 24);
        if (d->ltbl[i].first_layr >= d->hdr.chunk_count ||
            !sgl_tag_eq(d->chunks[d->ltbl[i].first_layr].type, "LAYR")) {
            free(ldata); d->err = "LTBL first_layr invalid"; return -1;
        }
        if (d->ltbl[i].first_lrov != 0 &&
            (d->ltbl[i].first_lrov >= d->hdr.chunk_count ||
             !sgl_tag_eq(d->chunks[d->ltbl[i].first_lrov].type, "LROV"))) {
            free(ldata); d->err = "LTBL first_lrov invalid"; return -1;
        }
    }
    free(ldata);

    /* Index per-layer sector ranges in LTBL (validating §4.7 invariants) */
    d->layer_off = (uint32_t *)calloc(lcount ? lcount : 1u, sizeof(uint32_t));
    d->layer_cnt = (uint32_t *)calloc(lcount ? lcount : 1u, sizeof(uint32_t));
    if (!d->layer_off || !d->layer_cnt) { d->err = "oom"; return -1; }
    uint32_t pos = 0;
    d->max_sectors = 1u;
    for (uint32_t L = 0; L < lcount; L++) {
        if (pos >= ecount) { d->err = "LTBL truncated"; return -1; }
        if (d->ltbl[pos].sector_id != 0) { d->err = "LTBL first sector must be 0"; return -1; }
        uint32_t cnt = 1u + d->ltbl[pos].additional_sector_count;
        if (cnt > SGL_MAX_SECTORS || pos + cnt > ecount) {
            d->err = "LTBL sector count out of bounds"; return -1;
        }
        uint32_t prev_sid = 0;
        for (uint32_t s = 1; s < cnt; s++) {
            const sgl_ltbl_entry_t *se = &d->ltbl[pos + s];
            if (se->additional_sector_count != 0 || se->sector_id <= prev_sid) {
                d->err = "LTBL non-first sector invalid"; return -1;
            }
            prev_sid = se->sector_id;
        }
        d->layer_off[L] = pos;
        d->layer_cnt[L] = cnt;
        if (cnt > d->max_sectors) d->max_sectors = cnt;
        pos += cnt;
    }
    if (pos != ecount) { d->err = "LTBL trailing entries"; return -1; }
    return 0;
}

/* Open a LAYR chunk for streaming decompression */
static int sgl_open_layr_stream(sgl_doc_t *d, uint32_t layr_idx)
{
    sgl_doc_reset_stream(d);
    const sgl_chunk_t *c = &d->chunks[layr_idx];
    if (c->size_uncompressed < 4u || c->size_compressed != 0) {
        d->err = "invalid LAYR chunk descriptor"; return -1;
    }
    uint8_t lv[4];
    if (sgl_pread_all(d->fd, lv, 4, c->offset) != 0 || sgl_le32(lv) != 1u) {
        d->err = "invalid LAYR version"; return -1;
    }
    if (!d->ds) {
        d->ds = ZSTD_createDStream();
        if (!d->ds) { d->err = "zstd dstream alloc failed"; return -1; }
    }
    if (!d->in_buf) d->in_buf = (uint8_t *)malloc(SGL_IN_BUF_SZ);
    if (!d->out_buf) d->out_buf = (uint8_t *)malloc(SGL_OUT_BUF_SZ);
    if (!d->in_buf || !d->out_buf) { d->err = "oom"; return -1; }

    size_t frame_len = (size_t)(c->size_uncompressed - 4u);
    size_t peek = frame_len < 64u ? frame_len : 64u;
    if (sgl_pread_all(d->fd, d->in_buf, peek, c->offset + 4u) != 0) {
        d->err = "LAYR header read failed"; return -1;
    }
    unsigned long long csize = ZSTD_getFrameContentSize(d->in_buf, peek);
    if (csize == ZSTD_CONTENTSIZE_UNKNOWN || csize == ZSTD_CONTENTSIZE_ERROR) {
        d->err = "LAYR frame missing content size"; return -1;
    }
    unsigned long long did = ZSTD_getDictID_fromFrame(d->in_buf, peek);
    if (ZSTD_DCtx_reset(d->ds, ZSTD_reset_session_only) != 0) {
        d->err = "zstd reset failed"; return -1;
    }
    ZSTD_DCtx_setParameter(d->ds, ZSTD_d_windowLogMax, (int)SGL_MAX_WINDOW_LOG);
    if (did != 0) {
        if (!d->has_zdic || did != d->zdic_id) {
            d->err = "LAYR dict_id mismatch"; return -1;
        }
        if (!d->ddict) {
            d->ddict = ZSTD_createDDict(d->zdic_bytes, d->zdic_size);
            if (!d->ddict) { d->err = "zstd ddict failed"; return -1; }
        }
        ZSTD_DCtx_refDDict(d->ds, d->ddict);
    } else {
        ZSTD_DCtx_refDDict(d->ds, NULL);
    }

    if (lseek64(d->fd, (off64_t)(c->offset + 4u), SEEK_SET) < 0) {
        d->err = "LAYR seek failed"; return -1;
    }
    d->active_layr_idx = layr_idx;
    d->active_layr_csize = (uint64_t)csize;
    d->active_layr_in_rem = (uint64_t)frame_len;
    d->active_layr_pos = 0;
    d->in_pos = d->in_len = 0;
    d->out_pos = d->out_len = 0;
    return 0;
}

/* Pull more decompressed bytes from the active LAYR stream. Returns 0 on ok, -1 on error. */
static int sgl_stream_refill(sgl_doc_t *d)
{
    d->out_pos = 0;
    d->out_len = 0;
    while (d->out_len == 0) {
        if (d->in_pos == d->in_len && d->active_layr_in_rem > 0) {
            size_t want = d->active_layr_in_rem > SGL_IN_BUF_SZ ? SGL_IN_BUF_SZ : (size_t)d->active_layr_in_rem;
            ssize_t r = read(d->fd, d->in_buf, want);
            if (r <= 0) { d->err = "LAYR stream read error"; return -1; }
            d->in_pos = 0;
            d->in_len = (size_t)r;
            d->active_layr_in_rem -= (uint64_t)r;
        }
        ZSTD_inBuffer in = { d->in_buf, d->in_len, d->in_pos };
        ZSTD_outBuffer out = { d->out_buf, SGL_OUT_BUF_SZ, 0 };
        size_t rc = ZSTD_decompressStream(d->ds, &out, &in);
        if (ZSTD_isError(rc)) {
            d->err = "LAYR zstd decode error"; return -1;
        }
        d->in_pos = in.pos;
        d->out_len = out.pos;
        if (d->out_len == 0 && rc == 0)
            break;
    }
    return 0;
}

static int sgl_stream_read(sgl_doc_t *d, uint8_t *dst, size_t n)
{
    size_t got = 0;
    while (got < n) {
        size_t avail = d->out_len - d->out_pos;
        if (avail == 0) {
            if (sgl_stream_refill(d) != 0) return -1;
            avail = d->out_len - d->out_pos;
            if (avail == 0) { d->err = "unexpected end of LAYR stream"; return -1; }
        }
        size_t take = (n - got) < avail ? (n - got) : avail;
        if (dst) memcpy(dst + got, d->out_buf + d->out_pos, take);
        d->out_pos += take;
        d->active_layr_pos += take;
        got += take;
    }
    return 0;
}

/* Read an LTBL entry's slice bytes (caller frees returned buffer if non-NULL and size > 0). */
static int sgl_read_entry_slice(sgl_doc_t *d, uint32_t eidx,
                                uint8_t **out_buf, uint32_t *out_sz)
{
    *out_buf = NULL;
    *out_sz = 0;
    if (eidx >= d->ltbl_count) { d->err = "ltbl index out of range"; return -1; }
    const sgl_ltbl_entry_t *e = &d->ltbl[eidx];
    if (e->data_size == 0) return 0;
    if (e->data_size > SGL_MAX_SLICE_BYTES) { d->err = "layer slice exceeds cap"; return -1; }

    if (d->active_layr_idx != e->first_layr || e->data_offset < d->active_layr_pos) {
        if (sgl_open_layr_stream(d, e->first_layr) != 0)
            return -1;
    }
    if (e->data_offset + e->data_size > d->active_layr_csize) {
        d->err = "layer slice past LAYR frame end"; return -1;
    }
    if (e->data_offset > d->active_layr_pos) {
        if (sgl_stream_read(d, NULL, (size_t)(e->data_offset - d->active_layr_pos)) != 0)
            return -1;
    }
    uint8_t *buf = (uint8_t *)malloc(e->data_size);
    if (!buf) { d->err = "oom"; return -1; }
    if (sgl_stream_read(d, buf, e->data_size) != 0) {
        free(buf); return -1;
    }
    *out_buf = buf;
    *out_sz = e->data_size;
    return 0;
}

static int sgl_file_writer(void *ctx, const uint8_t *data, size_t len)
{
    int fd = *(int *)ctx;
    return sgl_write_all(fd, data, len);
}

static int sgl_decode_entry_to_rle(sgl_doc_t *d, uint32_t eidx, uint32_t max_run,
                                   const char *out_path, uint64_t *out_bytes, uint64_t *out_lit)
{
    uint8_t *slice = NULL;
    uint32_t slice_sz = 0;
    if (sgl_read_entry_slice(d, eidx, &slice, &slice_sz) != 0)
        return -1;

    char tmp[1024];
    snprintf(tmp, sizeof(tmp), "%s.tmp", out_path);
    int fd = open64(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { free(slice); d->err = "cannot create output rle"; return -1; }

    sgl_rle_enc_t enc;
    sgl_rle_init(&enc, d->head.display_width_px, d->head.display_height_px,
                 max_run, sgl_file_writer, &fd);
    uint32_t total_px = d->head.display_width_px * d->head.display_height_px;
    int rc = sgl_ree_decode_slice(slice, slice_sz, total_px, sgl_rle_emit, &enc);
    free(slice);
    if (rc == 0) rc = sgl_rle_finish(&enc);
    close(fd);
    if (rc != 0) {
        unlink(tmp);
        d->err = "REE -> FPGA RLE decode failed";
        return -1;
    }
    if (rename(tmp, out_path) != 0) {
        unlink(tmp);
        d->err = "atomic rename failed";
        return -1;
    }
    if (out_bytes) *out_bytes = enc.out_bytes;
    if (out_lit) *out_lit = enc.lit_px;
    return 0;
}

static int sgl_decode_layer_to_rle(sgl_doc_t *d, uint32_t layer_idx, uint32_t max_run,
                                   const char *out_path, uint64_t *out_bytes, uint64_t *out_lit)
{
    if (layer_idx >= d->head.total_layers) { d->err = "layer index out of range"; return -1; }
    return sgl_decode_entry_to_rle(d, d->layer_off[layer_idx], max_run, out_path, out_bytes, out_lit);
}

static int sgl_resolve_entry_params(sgl_doc_t *d, uint32_t layer_idx, uint32_t eidx,
                                    uint32_t *cached_lrov, sgl_meta_t *lrov_ov,
                                    sgl_layer_params_t *out)
{
    const sgl_ltbl_entry_t *e = &d->ltbl[eidx];
    const sgl_meta_t *ovp = NULL;
    if (e->first_lrov != 0) {
        if (e->first_lrov != *cached_lrov) {
            size_t olen = 0;
            uint8_t *odata = sgl_load_chunk(d, &d->chunks[e->first_lrov], 1, &olen);
            if (!odata || sgl_parse_lrov((const char *)odata, olen, lrov_ov) != 0) {
                free(odata);
                d->err = "invalid LROV chunk";
                return -1;
            }
            free(odata);
            *cached_lrov = e->first_lrov;
        }
        ovp = lrov_ov;
    }
    const sgl_meta_t *base = sgl_sector_meta(&d->meta, &d->sectors, e->sector_id);
    sgl_resolve_layer(base, layer_idx, ovp, out);
    return 0;
}

static void sgl_print_info_json(const sgl_doc_t *d, int ok)
{
    printf("{\"ok\":%s", ok ? "true" : "false");
    if (!ok) {
        printf(",\"err\":\"%s\"}\n", d->err ? d->err : "error");
        return;
    }
    printf(",\"w\":%u,\"h\":%u,\"layers\":%u,\"lh_um\":%u"
           ",\"build_w_um\":%u,\"build_d_um\":%u,\"build_h_um\":%u"
           ",\"bot_n\":%llu,\"trans_n\":%llu,\"exp_ms\":%llu,\"bot_exp_ms\":%llu"
           ",\"wait_before_ms\":%llu,\"pwm\":%llu,\"has_prev\":%d,\"has_prof\":%d"
           ",\"multi_sector\":%d,\"max_sectors\":%u"
           ",\"crc\":\"%08x\",\"encoder\":\"%s\"",
           d->head.display_width_px, d->head.display_height_px,
           d->head.total_layers, d->head.layer_height_um,
           d->head.build_width_um, d->head.build_depth_um, d->head.build_height_um,
           (unsigned long long)d->meta.bottom_layer_count,
           (unsigned long long)d->meta.transition_layer_count,
           (unsigned long long)d->meta.normal_exposure_ms,
           (unsigned long long)d->meta.bottom_exposure_ms,
           (unsigned long long)d->meta.wait_before_ms,
           (unsigned long long)d->meta.light_pwm,
           d->has_prev, d->prof_json ? 1 : 0,
           d->is_multi_sector, d->max_sectors,
           d->trailer_crc, d->head.encoder_name);
    if (d->meta.has_vat_temp_c)
        printf(",\"vat_temp_c\":%.1f", d->meta.vat_temp_c);
    if (d->meta.has_est_time_sec)
        printf(",\"est_sec\":%llu", (unsigned long long)d->meta.est_time_sec);
    if (d->meta.has_est_resin_ml)
        printf(",\"est_ml\":%.2f", d->meta.est_resin_ml);
    if (d->prof_json)
        printf(",\"prof\":%s", d->prof_json);
    printf("}\n");
}

static int sgl_cmd_proxy(const char *in_path, const char *out_path, const char *machine_name)
{
    sgl_doc_t d;
    if (sgl_doc_open(&d, in_path, 0) != 0) {
        fprintf(stderr, "error: %s\n", d.err ? d.err : "open failed");
        sgl_doc_close(&d);
        return 1;
    }

    char out_buf[1024], tmp_buf[1040];
    if (!out_path) {
        snprintf(out_buf, sizeof(out_buf), "%s.goo", in_path);
        out_path = out_buf;
    }
    snprintf(tmp_buf, sizeof(tmp_buf), "%s.tmp", out_path);

    int fd = open64(tmp_buf, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        fprintf(stderr, "error: cannot create %s (%d)\n", tmp_buf, errno);
        sgl_doc_close(&d);
        return 2;
    }

    uint8_t *hdr = (uint8_t *)calloc(1, SGL_GOO_HDR_SZ);
    if (!hdr) { close(fd); unlink(tmp_buf); sgl_doc_close(&d); return 1; }
    uint16_t *t116 = NULL, *t290 = NULL;
#ifdef SGL_HAVE_STB_PNG
    if (d.has_prev) {
        size_t plen = 0;
        uint8_t *pdata = sgl_load_chunk(&d, &d.chunks[d.prev_idx], 0, &plen);
        if (pdata) {
            int pw = 0, ph = 0, pcomp = 0;
            unsigned char *rgb = stbi_load_from_memory(pdata, (int)plen, &pw, &ph, &pcomp, 3);
            free(pdata);
            if (rgb && pw > 0 && ph > 0) {
                t116 = (uint16_t *)malloc(116u * 116u * sizeof(uint16_t));
                t290 = (uint16_t *)malloc(290u * 290u * sizeof(uint16_t));
                if (t116) sgl_goo_rgb_to_thumb(rgb, pw, ph, t116, 116u, 116u);
                if (t290) sgl_goo_rgb_to_thumb(rgb, pw, ph, t290, 290u, 290u);
            }
            if (rgb) stbi_image_free(rgb);
        }
    }
#endif
    sgl_goo_fill_header(hdr, &d.head, &d.meta, d.trailer_crc, machine_name, t116, t290);
    free(t116);
    free(t290);
    if (sgl_write_all(fd, hdr, SGL_GOO_HDR_SZ) != 0) {
        free(hdr); close(fd); unlink(tmp_buf); sgl_doc_close(&d); return 1;
    }
    free(hdr);

    /* Minimal black RLE payload shared by every dummy layer */
    uint8_t brle[32];
    uint32_t total_px = d.head.display_width_px * d.head.display_height_px;
    size_t blen = sgl_goo_encode_black_rle(total_px, brle, sizeof(brle));
    uint32_t sum = 0;
    for (size_t i = 0; i < blen; i++) sum = (sum + brle[i]) & 0xFFu;
    uint8_t chk = (uint8_t)((~sum) & 0xFFu);
    uint32_t data_sz = (uint32_t)(1u + blen + 1u);

    /* Cache parsed LROV chunks by chunk index */
    uint32_t cached_lrov = 0;
    sgl_meta_t lrov_ov;

    for (uint32_t L = 0; L < d.head.total_layers; L++) {
        uint32_t off0 = d.layer_off[L];
        uint32_t cnt = d.layer_cnt[L];
        sgl_layer_params_t lp;
        if (sgl_resolve_entry_params(&d, L, off0, &cached_lrov, &lrov_ov, &lp) != 0) {
            fprintf(stderr, "error: %s\n", d.err ? d.err : "LROV failed");
            close(fd); unlink(tmp_buf); sgl_doc_close(&d); return 1;
        }
        if (cnt > 1u) {
            /* Sum non-empty sector exposures so .goo layer timing matches multi-sector total */
            uint32_t sum_exp = 0, active_cnt = 0;
            uint16_t first_pwm = lp.light_pwm;
            for (uint32_t s = 0; s < cnt; s++) {
                if (d.ltbl[off0 + s].data_size == 0) continue;
                sgl_layer_params_t slp;
                if (sgl_resolve_entry_params(&d, L, off0 + s, &cached_lrov, &lrov_ov, &slp) != 0) {
                    fprintf(stderr, "error: %s\n", d.err ? d.err : "LROV failed");
                    close(fd); unlink(tmp_buf); sgl_doc_close(&d); return 1;
                }
                if (active_cnt == 0) first_pwm = slp.light_pwm;
                sum_exp += slp.exposure_ms;
                active_cnt++;
            }
            if (active_cnt > 0) {
                lp.exposure_ms = sum_exp;
                lp.light_pwm = first_pwm;
            }
        }

        uint8_t rec[70];
        memset(rec, 0, sizeof(rec));
        float z_mm = (float)(L + 1u) * ((float)lp.layer_height_um / 1000.0f);
        sgl_bef32(rec + 6, z_mm);
        sgl_bef32(rec + 10, (float)lp.exposure_ms / 1000.0f);
        sgl_bef32(rec + 26, (float)lp.wait_before_ms / 1000.0f);
        sgl_be16(rec + 62, lp.light_pwm);
        rec[64] = 0x0d; rec[65] = 0x0a;
        sgl_be32(rec + 66, data_sz);
        uint8_t u55 = 0x55;
        uint8_t tail[3] = { chk, 0x0d, 0x0a };
        if (sgl_write_all(fd, rec, sizeof(rec)) != 0 ||
            sgl_write_all(fd, &u55, 1) != 0 ||
            sgl_write_all(fd, brle, blen) != 0 ||
            sgl_write_all(fd, tail, 3) != 0) {
            close(fd); unlink(tmp_buf); sgl_doc_close(&d); return 1;
        }
    }
    static const uint8_t eof_magic[11] = {
        0x00,0x00,0x00,0x07,0x00,0x00,0x00,0x44,0x4c,0x50,0x00
    };
    if (sgl_write_all(fd, eof_magic, sizeof(eof_magic)) != 0 || fsync(fd) != 0) {
        close(fd); unlink(tmp_buf); sgl_doc_close(&d); return 1;
    }
    close(fd);
    if (rename(tmp_buf, out_path) != 0) {
        unlink(tmp_buf);
        fprintf(stderr, "error: rename failed\n");
        sgl_doc_close(&d);
        return 1;
    }
    printf("OK %s %08x %u\n", out_path, d.trailer_crc, d.head.total_layers);
    sgl_doc_close(&d);
    return 0;
}

static int sgl_cmd_serve(const char *path, uint32_t max_run)
{
    sgl_doc_t d;
    if (sgl_doc_open(&d, path, 0) != 0) {
        fprintf(stdout, "ERR %s\n", d.err ? d.err : "open failed");
        fflush(stdout);
        sgl_doc_close(&d);
        return 1;
    }
    fprintf(stdout, "READY %u %u %u %08x\n",
            d.head.display_width_px, d.head.display_height_px,
            d.head.total_layers, d.trailer_crc);
    fflush(stdout);

    uint32_t cached_lrov = 0;
    sgl_meta_t lrov_ov;
    char line[1280];
    while (fgets(line, sizeof(line), stdin)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (strcmp(line, "QUIT") == 0) {
            fprintf(stdout, "BYE\n");
            fflush(stdout);
            break;
        }
        if (strcmp(line, "INFO") == 0) {
            sgl_print_info_json(&d, 1);
            fflush(stdout);
            continue;
        }
        if (strncmp(line, "SECLAYER ", 9) == 0) {
            char *sp = strchr(line + 9, ' ');
            if (!sp) { fprintf(stdout, "ERR bad args\n"); fflush(stdout); continue; }
            *sp = '\0';
            uint32_t lidx = 0;
            if (sgl_parse_u32_str(line + 9, &lidx) != 0 || lidx >= d.head.total_layers) {
                fprintf(stdout, "ERR bad layer index\n"); fflush(stdout); continue;
            }
            const char *out_p = sp + 1;
            uint32_t off0 = d.layer_off[lidx], cnt = d.layer_cnt[lidx];
            uint32_t act_idx[SGL_MAX_SECTORS], nact = 0;
            for (uint32_t s = 0; s < cnt && nact < SGL_MAX_SECTORS; s++) {
                if (d.ltbl[off0 + s].data_size > 0)
                    act_idx[nact++] = off0 + s;
            }
            if (nact <= 1u) {
                uint32_t eidx = nact ? act_idx[0] : off0;
                uint64_t bytes = 0, lit = 0;
                sgl_layer_params_t lp;
                if (sgl_resolve_entry_params(&d, lidx, eidx, &cached_lrov, &lrov_ov, &lp) != 0 ||
                    sgl_decode_entry_to_rle(&d, eidx, max_run, out_p, &bytes, &lit) != 0) {
                    fprintf(stdout, "ERR %s\n", d.err ? d.err : "decode failed");
                } else {
                    fprintf(stdout, "OK %u %llu %llu %u %u\n", lidx,
                            (unsigned long long)bytes, (unsigned long long)lit,
                            (unsigned)lp.exposure_ms, (unsigned)lp.light_pwm);
                }
            } else {
                sgl_layer_params_t lps[SGL_MAX_SECTORS];
                int ok = 1;
                for (uint32_t k = 0; k < nact; k++) {
                    char spath[1100];
                    snprintf(spath, sizeof spath, "%s.s%u", out_p, (unsigned)k);
                    if (sgl_resolve_entry_params(&d, lidx, act_idx[k], &cached_lrov, &lrov_ov, &lps[k]) != 0 ||
                        sgl_decode_entry_to_rle(&d, act_idx[k], max_run, spath, NULL, NULL) != 0) {
                        ok = 0; break;
                    }
                }
                if (!ok) {
                    fprintf(stdout, "ERR %s\n", d.err ? d.err : "multi-sector decode failed");
                } else {
                    fprintf(stdout, "MULTI %u %u", lidx, (unsigned)nact);
                    for (uint32_t k = 0; k < nact; k++)
                        fprintf(stdout, " %u:%u", (unsigned)lps[k].exposure_ms, (unsigned)lps[k].light_pwm);
                    fprintf(stdout, "\n");
                }
            }
            fflush(stdout);
            continue;
        }
        if (strncmp(line, "LAYER ", 6) == 0) {
            char *sp = strchr(line + 6, ' ');
            if (!sp) {
                fprintf(stdout, "ERR bad args\n");
                fflush(stdout);
                continue;
            }
            *sp = '\0';
            uint32_t lidx = 0;
            if (sgl_parse_u32_str(line + 6, &lidx) != 0) {
                fprintf(stdout, "ERR bad layer index\n");
                fflush(stdout);
                continue;
            }
            const char *out_p = sp + 1;
            uint64_t bytes = 0, lit = 0;
            if (sgl_decode_layer_to_rle(&d, lidx, max_run, out_p, &bytes, &lit) != 0) {
                fprintf(stdout, "ERR %s\n", d.err ? d.err : "decode failed");
            } else {
                fprintf(stdout, "OK %u %llu %llu\n", lidx,
                        (unsigned long long)bytes, (unsigned long long)lit);
            }
            fflush(stdout);
            continue;
        }
        fprintf(stdout, "ERR unknown cmd\n");
        fflush(stdout);
    }
    sgl_doc_close(&d);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: sglumen <validate|inspect|prev|decode-layer|proxy|serve> <file.lumen> [...]\n");
        return 2;
    }
    const char *cmd = argv[1];
    const char *path = argv[2];
    uint32_t max_run = 72u;
    const char *machine = NULL;
    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "--maxrun") == 0 && i + 1 < argc) {
            if (sgl_parse_u32_str(argv[++i], &max_run) != 0 || max_run < 1u || max_run > 127u)
                max_run = 72u;
        } else if (strcmp(argv[i], "--machine") == 0 && i + 1 < argc) {
            machine = argv[++i];
        }
    }

    if (strcmp(cmd, "validate") == 0 || strcmp(cmd, "inspect") == 0) {
        sgl_doc_t d;
        int verify_crc = (strcmp(cmd, "validate") == 0);
        int rc = sgl_doc_open(&d, path, verify_crc);
        sgl_print_info_json(&d, rc == 0);
        sgl_doc_close(&d);
        return rc == 0 ? 0 : 1;
    }
    if (strcmp(cmd, "prev") == 0 && argc >= 4) {
        sgl_doc_t d;
        if (sgl_doc_open(&d, path, 0) != 0 || !d.has_prev) {
            fprintf(stderr, "error: %s\n", d.err ? d.err : "no PREV chunk");
            sgl_doc_close(&d);
            return 1;
        }
        size_t plen = 0;
        uint8_t *pdata = sgl_load_chunk(&d, &d.chunks[d.prev_idx], 0, &plen);
        if (!pdata) { sgl_doc_close(&d); return 1; }
        int fd = open64(argv[3], O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0 || sgl_write_all(fd, pdata, plen) != 0) {
            if (fd >= 0) close(fd);
            free(pdata); sgl_doc_close(&d); return 1;
        }
        close(fd);
        free(pdata);
        sgl_doc_close(&d);
        return 0;
    }
    if (strcmp(cmd, "decode-layer") == 0 && argc >= 5) {
        uint32_t lidx = 0;
        if (sgl_parse_u32_str(argv[3], &lidx) != 0) return 2;
        sgl_doc_t d;
        if (sgl_doc_open(&d, path, 0) != 0) {
            fprintf(stderr, "error: %s\n", d.err ? d.err : "open failed");
            sgl_doc_close(&d);
            return 1;
        }
        uint64_t bytes = 0, lit = 0;
        int rc = sgl_decode_layer_to_rle(&d, lidx, max_run, argv[4], &bytes, &lit);
        if (rc != 0)
            fprintf(stderr, "error: %s\n", d.err ? d.err : "decode failed");
        else
            printf("OK %u %llu %llu\n", lidx, (unsigned long long)bytes, (unsigned long long)lit);
        sgl_doc_close(&d);
        return rc == 0 ? 0 : 1;
    }
    if (strcmp(cmd, "proxy") == 0) {
        const char *out_p = (argc >= 4 && argv[3][0] != '-') ? argv[3] : NULL;
        return sgl_cmd_proxy(path, out_p, machine);
    }
    if (strcmp(cmd, "serve") == 0) {
        return sgl_cmd_serve(path, max_run);
    }
    fprintf(stderr, "unknown command: %s\n", cmd);
    return 2;
}
