/*
 * sgbootmark.c — On-printer OrbitOS boot animation marker (all 6 targets).
 *
 * Usage:
 *   sgbootmark <customer_dir> <target_id> <mark_png>
 *   sgbootmark selftest
 *
 * Applies <mark_png> (8-bit RGBA, e.g. /customer/mod/orbitos.png) onto the
 * stock boot animation frames already present in <customer_dir>/resources/image/:
 *   m5u_*    -> 3001..3036.png (36 frames, Mars 5 Ultra)
 *   s4u12k_* -> 2801..2836.png (36 frames, Saturn 4 Ultra 12K)
 *   s4u16k_* -> 2801..2851.png (51 frames, Saturn 4 Ultra 16K)
 *
 * Safety:
 * - Zero Elegoo pixels in repo or OTA bundles; modifies only stock frames on /customer.
 * - Kill switch: <customer_dir>/mod/bootmark_disable skips cleanly (exit 0).
 * - Idempotent: stores FNV-1a stamp in <customer_dir>/mod/.bootmark_stamp.
 * - Validates every frame (dimensions, opacity, background) before writing any file.
 * - Atomic per-frame write (<n>.png.tmp -> fsync -> rename) + final sync.
 * - Links only against libc.so.6 (glibc 2.28) and libz.so.1; no strtol/sscanf/atoi.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Direct zlib 1.2.x ABI declarations (avoids requiring zlib.h on host/cross). */
extern int uncompress(unsigned char *dest, unsigned long *destLen,
                      const unsigned char *source, unsigned long sourceLen);
extern int compress2(unsigned char *dest, unsigned long *destLen,
                     const unsigned char *source, unsigned long sourceLen,
                     int level);
extern unsigned long crc32(unsigned long crc, const unsigned char *buf,
                           unsigned int len);

#define FRAME_W   480u
#define FRAME_H   800u
#define MARK_X    106u
#define MARK_Y    414u
#define MAX_BG    16u
#define MAX_PNG   (4u * 1024u * 1024u)

static const uint8_t PNG_SIG[8] = {137, 80, 78, 71, 13, 10, 26, 10};

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  |  (uint32_t)p[3];
}

static void put_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)(v);
}

static uint64_t fnv1a_update(uint64_t h, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)data[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static uint8_t *read_file_all(const char *path, size_t *out_len) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    off_t end = lseek(fd, 0, SEEK_END);
    if (end <= 0 || (uint64_t)end > MAX_PNG || lseek(fd, 0, SEEK_SET) != 0) {
        close(fd);
        return NULL;
    }
    size_t sz = (size_t)end;
    uint8_t *buf = malloc(sz);
    if (!buf) {
        close(fd);
        return NULL;
    }
    size_t off = 0;
    while (off < sz) {
        ssize_t n = read(fd, buf + off, sz - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            free(buf);
            close(fd);
            return NULL;
        }
        if (n == 0) break;
        off += (size_t)n;
    }
    close(fd);
    if (off != sz) {
        free(buf);
        return NULL;
    }
    *out_len = sz;
    return buf;
}

static int write_file_atomic(const char *path, const uint8_t *data, size_t len) {
    char tmp[512];
    int n = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (n <= 0 || (size_t)n >= sizeof(tmp)) return -1;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;
    size_t off = 0;
    while (off < len) {
        ssize_t w = write(fd, data + off, len - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            close(fd);
            unlink(tmp);
            return -1;
        }
        off += (size_t)w;
    }
    if (fsync(fd) != 0) {
        close(fd);
        unlink(tmp);
        return -1;
    }
    if (close(fd) != 0) {
        unlink(tmp);
        return -1;
    }
    if (rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

typedef struct {
    uint32_t w;
    uint32_t h;
    uint32_t bpp; /* 3 (RGB) or 4 (RGBA) */
    uint8_t *px;
} img_t;

static uint8_t paeth_pred(uint8_t a, uint8_t b, uint8_t c) {
    int p = (int)a + (int)b - (int)c;
    int pa = p > (int)a ? p - (int)a : (int)a - p;
    int pb = p > (int)b ? p - (int)b : (int)b - p;
    int pc = p > (int)c ? p - (int)c : (int)c - p;
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

static int decode_png(const uint8_t *buf, size_t len, img_t *out) {
    memset(out, 0, sizeof(*out));
    if (len < 33 || memcmp(buf, PNG_SIG, 8) != 0) return -1;

    uint32_t w = 0, h = 0, bpp = 0;
    int have_ihdr = 0;
    uint8_t *idat = NULL;
    size_t idat_len = 0, idat_cap = 0;

    size_t pos = 8;
    while (pos + 12 <= len) {
        uint32_t clen = be32(buf + pos);
        const uint8_t *kind = buf + pos + 4;
        if (pos + 12 + (size_t)clen > len) {
            free(idat);
            return -1;
        }
        const uint8_t *cdata = buf + pos + 8;
        if (memcmp(kind, "IHDR", 4) == 0) {
            if (clen != 13) { free(idat); return -1; }
            w = be32(cdata);
            h = be32(cdata + 4);
            uint8_t depth = cdata[8];
            uint8_t ctype = cdata[9];
            uint8_t interlace = cdata[12];
            if (w == 0 || h == 0 || w > 2048 || h > 2048) { free(idat); return -1; }
            if (depth != 8 || (ctype != 2 && ctype != 6) || interlace != 0) { free(idat); return -1; }
            bpp = (ctype == 2) ? 3u : 4u;
            have_ihdr = 1;
        } else if (memcmp(kind, "IDAT", 4) == 0) {
            if (idat_len + clen > idat_cap) {
                size_t ncap = idat_cap ? idat_cap * 2 : 65536;
                while (ncap < idat_len + clen) ncap *= 2;
                if (ncap > MAX_PNG) { free(idat); return -1; }
                uint8_t *ni = realloc(idat, ncap);
                if (!ni) { free(idat); return -1; }
                idat = ni;
                idat_cap = ncap;
            }
            memcpy(idat + idat_len, cdata, clen);
            idat_len += clen;
        }
        pos += 12 + (size_t)clen;
    }

    if (!have_ihdr || !idat || idat_len == 0) {
        free(idat);
        return -1;
    }

    size_t stride = (size_t)w * bpp;
    size_t raw_sz = (size_t)h * (stride + 1);
    uint8_t *raw = malloc(raw_sz);
    if (!raw) { free(idat); return -1; }

    unsigned long dest_len = (unsigned long)raw_sz;
    int zrc = uncompress(raw, &dest_len, idat, (unsigned long)idat_len);
    free(idat);
    if (zrc != 0 || dest_len != (unsigned long)raw_sz) {
        free(raw);
        return -1;
    }

    uint8_t *px = malloc((size_t)h * stride);
    if (!px) { free(raw); return -1; }

    for (uint32_t y = 0; y < h; y++) {
        uint8_t f = raw[y * (stride + 1)];
        const uint8_t *src = raw + y * (stride + 1) + 1;
        uint8_t *dst = px + (size_t)y * stride;
        const uint8_t *prev = (y > 0) ? (px + (size_t)(y - 1) * stride) : NULL;

        if (f == 0) {
            memcpy(dst, src, stride);
        } else if (f == 1) {
            for (size_t i = 0; i < stride; i++) {
                uint8_t a = (i >= bpp) ? dst[i - bpp] : 0;
                dst[i] = (uint8_t)(src[i] + a);
            }
        } else if (f == 2) {
            for (size_t i = 0; i < stride; i++) {
                uint8_t u = prev ? prev[i] : 0;
                dst[i] = (uint8_t)(src[i] + u);
            }
        } else if (f == 3) {
            for (size_t i = 0; i < stride; i++) {
                uint8_t a = (i >= bpp) ? dst[i - bpp] : 0;
                uint8_t u = prev ? prev[i] : 0;
                dst[i] = (uint8_t)(src[i] + (((unsigned)a + (unsigned)u) >> 1));
            }
        } else if (f == 4) {
            for (size_t i = 0; i < stride; i++) {
                uint8_t a = (i >= bpp) ? dst[i - bpp] : 0;
                uint8_t u = prev ? prev[i] : 0;
                uint8_t c = (prev && i >= bpp) ? prev[i - bpp] : 0;
                dst[i] = (uint8_t)(src[i] + paeth_pred(a, u, c));
            }
        } else {
            free(px);
            free(raw);
            return -1;
        }
    }

    free(raw);
    out->w = w;
    out->h = h;
    out->bpp = bpp;
    out->px = px;
    return 0;
}

static size_t append_chunk(uint8_t *dst, const char kind[4],
                           const uint8_t *data, uint32_t len) {
    put_be32(dst, len);
    memcpy(dst + 4, kind, 4);
    if (len > 0) memcpy(dst + 8, data, len);
    unsigned long c = crc32(0L, NULL, 0);
    c = crc32(c, dst + 4, 4 + len);
    put_be32(dst + 8 + len, (uint32_t)c);
    return (size_t)len + 12u;
}

static uint8_t *encode_png_rgb(uint32_t w, uint32_t h, const uint8_t *rgb,
                               int level, size_t *out_len) {
    size_t stride = (size_t)w * 3u;
    size_t raw_sz = (size_t)h * (stride + 1u);
    uint8_t *raw = malloc(raw_sz);
    if (!raw) return NULL;
    for (uint32_t y = 0; y < h; y++) {
        raw[y * (stride + 1u)] = 0; /* filter None */
        memcpy(raw + y * (stride + 1u) + 1u, rgb + (size_t)y * stride, stride);
    }

    unsigned long zcap = (unsigned long)(raw_sz + raw_sz / 100u + 64u);
    uint8_t *zbuf = malloc(zcap);
    if (!zbuf) { free(raw); return NULL; }
    unsigned long zlen = zcap;
    int zrc = compress2(zbuf, &zlen, raw, (unsigned long)raw_sz, level);
    free(raw);
    if (zrc != 0) { free(zbuf); return NULL; }

    /* 8 sig + 25 IHDR + (12 + zlen) IDAT + 12 IEND */
    size_t total = 8u + 25u + 12u + (size_t)zlen + 12u;
    uint8_t *out = malloc(total);
    if (!out) { free(zbuf); return NULL; }

    size_t p = 0;
    memcpy(out + p, PNG_SIG, 8); p += 8;
    uint8_t ihdr[13];
    put_be32(ihdr, w);
    put_be32(ihdr + 4, h);
    ihdr[8] = 8;  /* bit depth */
    ihdr[9] = 2;  /* RGB */
    ihdr[10] = 0; /* compression */
    ihdr[11] = 0; /* filter */
    ihdr[12] = 0; /* interlace */
    p += append_chunk(out + p, "IHDR", ihdr, 13);
    p += append_chunk(out + p, "IDAT", zbuf, (uint32_t)zlen);
    p += append_chunk(out + p, "IEND", NULL, 0);
    free(zbuf);
    *out_len = p;
    return out;
}

static int target_range(const char *target, int *first, int *last) {
    if (strcmp(target, "m5u") == 0 || strncmp(target, "m5u_", 4) == 0) {
        *first = 3001; *last = 3036; return 0;
    }
    if (strcmp(target, "s4u12k") == 0 || strncmp(target, "s4u12k_", 7) == 0) {
        *first = 2801; *last = 2836; return 0;
    }
    if (strcmp(target, "s4u16k") == 0 || strncmp(target, "s4u16k_", 7) == 0) {
        *first = 2801; *last = 2851; return 0;
    }
    return -1;
}

static int validate_and_composite(const img_t *frame, const img_t *mark,
                                  int allow_overwrite, uint8_t **out_rgb) {
    if (frame->w != FRAME_W || frame->h != FRAME_H) return -1;
    if (MARK_X + mark->w > FRAME_W || MARK_Y + mark->h > FRAME_H) return -1;

    uint8_t *rgb = malloc((size_t)FRAME_W * FRAME_H * 3u);
    if (!rgb) return -1;

    if (frame->bpp == 4) {
        for (size_t i = 0; i < (size_t)FRAME_W * FRAME_H; i++) {
            if (frame->px[i * 4 + 3] != 255) {
                free(rgb);
                return -1;
            }
            rgb[i * 3 + 0] = frame->px[i * 4 + 0];
            rgb[i * 3 + 1] = frame->px[i * 4 + 1];
            rgb[i * 3 + 2] = frame->px[i * 4 + 2];
        }
    } else {
        memcpy(rgb, frame->px, (size_t)FRAME_W * FRAME_H * 3u);
    }

    for (uint32_t y = 0; y < mark->h; y++) {
        uint8_t *row = rgb + ((size_t)(MARK_Y + y) * FRAME_W + MARK_X) * 3u;
        if (!allow_overwrite) {
            for (uint32_t x = 0; x < mark->w * 3u; x++) {
                if (row[x] > MAX_BG) {
                    free(rgb);
                    return -2;
                }
            }
        } else {
            memset(row, 0, (size_t)mark->w * 3u);
        }
        for (uint32_t x = 0; x < mark->w; x++) {
            const uint8_t *m = mark->px + ((size_t)y * mark->w + x) * 4u;
            uint32_t a = m[3];
            uint32_t inv = 255u - a;
            uint8_t *dst = row + x * 3u;
            dst[0] = (uint8_t)((m[0] * a + dst[0] * inv + 127u) / 255u);
            dst[1] = (uint8_t)((m[1] * a + dst[1] * inv + 127u) / 255u);
            dst[2] = (uint8_t)((m[2] * a + dst[2] * inv + 127u) / 255u);
        }
    }

    *out_rgb = rgb;
    return 0;
}

static int apply_bootmark(const char *cust_dir, const char *target, const char *mark_path) {
    char disable_path[512];
    snprintf(disable_path, sizeof(disable_path), "%s/mod/bootmark_disable", cust_dir);
    if (access(disable_path, F_OK) == 0) {
        printf("sgbootmark: disabled (%s exists)\n", disable_path);
        return 0;
    }

    int first = 0, last = 0;
    if (target_range(target, &first, &last) != 0) {
        fprintf(stderr, "sgbootmark: unsupported target '%s'\n", target);
        return 1;
    }

    size_t mark_raw_len = 0;
    uint8_t *mark_raw = read_file_all(mark_path, &mark_raw_len);
    if (!mark_raw) {
        fprintf(stderr, "sgbootmark: cannot read %s\n", mark_path);
        return 1;
    }
    img_t mark;
    if (decode_png(mark_raw, mark_raw_len, &mark) != 0 || mark.bpp != 4) {
        fprintf(stderr, "sgbootmark: %s is not a valid 8-bit RGBA PNG\n", mark_path);
        free(mark_raw);
        free(mark.px);
        return 1;
    }

    /* Compute expected stamp from target + POS + mark file bytes */
    uint64_t h = 14695981039346656037ULL;
    h = fnv1a_update(h, (const uint8_t *)target, strlen(target));
    uint32_t pos_tag[2] = {MARK_X, MARK_Y};
    h = fnv1a_update(h, (const uint8_t *)pos_tag, sizeof(pos_tag));
    h = fnv1a_update(h, mark_raw, mark_raw_len);
    free(mark_raw);

    char want_stamp[64];
    snprintf(want_stamp, sizeof(want_stamp), "%016llx\n", (unsigned long long)h);

    char stamp_path[512];
    snprintf(stamp_path, sizeof(stamp_path), "%s/mod/.bootmark_stamp", cust_dir);
    int had_stamp = 0;
    size_t old_stamp_len = 0;
    uint8_t *old_stamp = read_file_all(stamp_path, &old_stamp_len);
    if (old_stamp) {
        had_stamp = 1;
        if (old_stamp_len == strlen(want_stamp) &&
            memcmp(old_stamp, want_stamp, old_stamp_len) == 0) {
            free(old_stamp);
            free(mark.px);
            printf("sgbootmark (%s): already up to date\n", target);
            return 0;
        }
        free(old_stamp);
    }

    /* Pass 1: validate EVERY frame before touching disk */
    for (int n = first; n <= last; n++) {
        char fpath[512];
        snprintf(fpath, sizeof(fpath), "%s/resources/image/%d.png", cust_dir, n);
        size_t flen = 0;
        uint8_t *fraw = read_file_all(fpath, &flen);
        if (!fraw) {
            fprintf(stderr, "sgbootmark: missing %s; nothing changed\n", fpath);
            free(mark.px);
            return 1;
        }
        img_t frame;
        int drc = decode_png(fraw, flen, &frame);
        free(fraw);
        if (drc != 0) {
            fprintf(stderr, "sgbootmark: bad PNG %s; nothing changed\n", fpath);
            free(mark.px);
            return 1;
        }
        uint8_t *rgb = NULL;
        int crc = validate_and_composite(&frame, &mark, had_stamp, &rgb);
        free(frame.px);
        free(rgb);
        if (crc != 0) {
            fprintf(stderr, "sgbootmark: %s failed validation (rc=%d); nothing changed\n", fpath, crc);
            free(mark.px);
            return 1;
        }
    }

    /* Pass 2: composite, encode (level 6 = fast on ARM + strong savings), atomic replace */
    unsigned long old_bytes = 0, new_bytes = 0;
    for (int n = first; n <= last; n++) {
        char fpath[512];
        snprintf(fpath, sizeof(fpath), "%s/resources/image/%d.png", cust_dir, n);
        size_t flen = 0;
        uint8_t *fraw = read_file_all(fpath, &flen);
        if (!fraw) { free(mark.px); return 1; }
        old_bytes += (unsigned long)flen;

        img_t frame;
        if (decode_png(fraw, flen, &frame) != 0) {
            free(fraw); free(mark.px); return 1;
        }
        free(fraw);

        uint8_t *rgb = NULL;
        if (validate_and_composite(&frame, &mark, had_stamp, &rgb) != 0) {
            free(frame.px); free(mark.px); return 1;
        }
        free(frame.px);

        size_t png_len = 0;
        uint8_t *png = encode_png_rgb(FRAME_W, FRAME_H, rgb, 6, &png_len);
        free(rgb);
        if (!png) { free(mark.px); return 1; }

        int wrc = write_file_atomic(fpath, png, png_len);
        free(png);
        if (wrc != 0) {
            fprintf(stderr, "sgbootmark: write failed for %s\n", fpath);
            free(mark.px);
            return 1;
        }
        new_bytes += (unsigned long)png_len;
    }

    free(mark.px);
    if (write_file_atomic(stamp_path, (const uint8_t *)want_stamp, strlen(want_stamp)) != 0) {
        fprintf(stderr, "sgbootmark: warning: failed to write %s\n", stamp_path);
    }
    sync();
    printf("sgbootmark (%s): %d frames, %lu -> %lu bytes\n",
           target, last - first + 1, old_bytes, new_bytes);
    return 0;
}

static int run_selftest(void) {
    /* 1. Encode -> decode round-trip on RGB */
    uint8_t rgb[16 * 12 * 3];
    for (size_t i = 0; i < sizeof(rgb); i++) rgb[i] = (uint8_t)((i * 37u + 13u) & 255u);
    size_t plen = 0;
    uint8_t *png = encode_png_rgb(16, 12, rgb, 6, &plen);
    if (!png) { fprintf(stderr, "selftest: encode failed\n"); return 1; }
    img_t dec;
    if (decode_png(png, plen, &dec) != 0 || dec.w != 16 || dec.h != 12 || dec.bpp != 3 ||
        memcmp(dec.px, rgb, sizeof(rgb)) != 0) {
        fprintf(stderr, "selftest: round-trip mismatch\n");
        free(png); free(dec.px);
        return 1;
    }
    free(png); free(dec.px);

    /* 2. Target ranges */
    int a, b;
    if (target_range("m5u_revB", &a, &b) != 0 || a != 3001 || b != 3036) return 1;
    if (target_range("s4u12k_revB", &a, &b) != 0 || a != 2801 || b != 2836) return 1;
    if (target_range("s4u16k_revA", &a, &b) != 0 || a != 2801 || b != 2851) return 1;
    if (target_range("unknown", &a, &b) == 0) return 1;

    /* 3. Compositing + non-empty background rejection */
    img_t frame = {FRAME_W, FRAME_H, 3, calloc(FRAME_W * FRAME_H * 3u, 1)};
    img_t mark  = {4, 4, 4, calloc(4 * 4 * 4u, 1)};
    if (!frame.px || !mark.px) { free(frame.px); free(mark.px); return 1; }
    frame.px[0] = 10; frame.px[1] = 20; frame.px[2] = 30;
    mark.px[0] = 200; mark.px[1] = 100; mark.px[2] = 50; mark.px[3] = 255;

    uint8_t *out = NULL;
    if (validate_and_composite(&frame, &mark, 0, &out) != 0) return 1;
    if (out[0] != 10 || out[1] != 20 || out[2] != 30) return 1;
    size_t mo = ((size_t)MARK_Y * FRAME_W + MARK_X) * 3u;
    if (out[mo] != 200 || out[mo + 1] != 100 || out[mo + 2] != 50) return 1;

    /* Second pass without overwrite must fail (-2); with overwrite must succeed (0) */
    img_t marked = {FRAME_W, FRAME_H, 3, out};
    uint8_t *out2 = NULL;
    if (validate_and_composite(&marked, &mark, 0, &out2) != -2) return 1;
    if (validate_and_composite(&marked, &mark, 1, &out2) != 0) return 1;
    if (out2[mo] != 200 || out2[mo + 1] != 100 || out2[mo + 2] != 50) return 1;

    free(out2); free(out); free(frame.px); free(mark.px);
    printf("sgbootmark selftest OK\n");
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "selftest") == 0) {
        return run_selftest();
    }
    if (argc != 4) {
        fprintf(stderr, "usage: sgbootmark <customer_dir> <target_id> <mark_png>\n"
                        "       sgbootmark selftest\n");
        return 2;
    }
    return apply_bootmark(argv[1], argv[2], argv[3]);
}
