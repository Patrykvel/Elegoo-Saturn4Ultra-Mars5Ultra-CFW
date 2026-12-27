/*
 * sgverify.c - Standalone RFC 8032 Ed25519 + SHA-256 package verifier for the printer.
 *
 * Zero external dependencies, glibc 2.28 safe (no strtol/sscanf/atoi).
 * Cross-compiled with tools/build_sgverify.sh -> /customer/mod/sgverify (~14 KB stripped).
 *
 * Usage:
 *   sgverify pkg <pubkey_file> <pkg_dir>
 *       Verifies <pkg_dir>/MANIFEST SIG_ED25519=<128 hex> over canonical:
 *         (MANIFEST lines excluding SIG_ED25519) + "---\n" +
 *         "<sha256(files/<rel>)> <mode> <rel>\n" for each line in FILES.md5.
 *       Exit codes: 0 = valid signature, 2 = unsigned (no SIG_ED25519), 1 = invalid/error.
 *   sgverify file <pubkey_file> <sig_file> <target_file>
 *       Exit codes: 0 = valid, 1 = invalid/error.
 *   sgverify selftest
 *       Runs RFC 8032 test vectors; exit 0 on pass.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- SHA-256 (FIPS 180-4) ---- */
typedef struct {
    uint32_t s[8];
    uint64_t len;
    uint8_t buf[64];
    size_t idx;
} sha256_ctx;

static const uint32_t sha256_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static inline uint32_t ror32(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

static void sha256_compress(sha256_ctx *c, const uint8_t b[64])
{
    uint32_t w[64], a, b0, c0, d, e, f, g, h, t1, t2;
    for (int i = 0; i < 16; i++)
        w[i] = ((uint32_t)b[4 * i] << 24) | ((uint32_t)b[4 * i + 1] << 16) |
               ((uint32_t)b[4 * i + 2] << 8) | (uint32_t)b[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ror32(w[i - 15], 7) ^ ror32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ror32(w[i - 2], 17) ^ ror32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = c->s[0]; b0 = c->s[1]; c0 = c->s[2]; d = c->s[3];
    e = c->s[4]; f = c->s[5]; g = c->s[6]; h = c->s[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = ror32(e, 6) ^ ror32(e, 11) ^ ror32(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        t1 = h + S1 + ch + sha256_k[i] + w[i];
        uint32_t S0 = ror32(a, 2) ^ ror32(a, 13) ^ ror32(a, 22);
        uint32_t maj = (a & b0) ^ (a & c0) ^ (b0 & c0);
        t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c0; c0 = b0; b0 = a; a = t1 + t2;
    }
    c->s[0] += a; c->s[1] += b0; c->s[2] += c0; c->s[3] += d;
    c->s[4] += e; c->s[5] += f; c->s[6] += g; c->s[7] += h;
}

static void sha256_init(sha256_ctx *c)
{
    c->s[0] = 0x6a09e667u; c->s[1] = 0xbb67ae85u; c->s[2] = 0x3c6ef372u; c->s[3] = 0xa54ff53au;
    c->s[4] = 0x510e527fu; c->s[5] = 0x9b05688cu; c->s[6] = 0x1f83d9abu; c->s[7] = 0x5be0cd19u;
    c->len = 0;
    c->idx = 0;
}

static void sha256_update(sha256_ctx *c, const uint8_t *p, size_t n)
{
    c->len += (uint64_t)n;
    while (n > 0) {
        size_t take = 64 - c->idx;
        if (take > n) take = n;
        memcpy(c->buf + c->idx, p, take);
        c->idx += take;
        p += take;
        n -= take;
        if (c->idx == 64) {
            sha256_compress(c, c->buf);
            c->idx = 0;
        }
    }
}

static void sha256_final(sha256_ctx *c, uint8_t out[32])
{
    uint64_t bits = c->len * 8;
    c->buf[c->idx++] = 0x80;
    if (c->idx > 56) {
        memset(c->buf + c->idx, 0, 64 - c->idx);
        sha256_compress(c, c->buf);
        c->idx = 0;
    }
    memset(c->buf + c->idx, 0, 56 - c->idx);
    for (int i = 0; i < 8; i++)
        c->buf[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_compress(c, c->buf);
    for (int i = 0; i < 8; i++) {
        out[4 * i] = (uint8_t)(c->s[i] >> 24);
        out[4 * i + 1] = (uint8_t)(c->s[i] >> 16);
        out[4 * i + 2] = (uint8_t)(c->s[i] >> 8);
        out[4 * i + 3] = (uint8_t)c->s[i];
    }
}

/* ---- SHA-512 (FIPS 180-4) ---- */
typedef struct {
    uint64_t s[8];
    uint64_t len;
    uint8_t buf[128];
    size_t idx;
} sha512_ctx;

static const uint64_t sha512_k[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
    0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
    0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
    0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
    0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
    0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL
};

static inline uint64_t ror64(uint64_t x, unsigned n) { return (x >> n) | (x << (64 - n)); }

static void sha512_compress(sha512_ctx *c, const uint8_t b[128])
{
    uint64_t w[80], a, b0, c0, d, e, f, g, h, t1, t2;
    for (int i = 0; i < 16; i++) {
        uint64_t v = 0;
        for (int j = 0; j < 8; j++) v = (v << 8) | b[8 * i + j];
        w[i] = v;
    }
    for (int i = 16; i < 80; i++) {
        uint64_t s0 = ror64(w[i - 15], 1) ^ ror64(w[i - 15], 8) ^ (w[i - 15] >> 7);
        uint64_t s1 = ror64(w[i - 2], 19) ^ ror64(w[i - 2], 61) ^ (w[i - 2] >> 6);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = c->s[0]; b0 = c->s[1]; c0 = c->s[2]; d = c->s[3];
    e = c->s[4]; f = c->s[5]; g = c->s[6]; h = c->s[7];
    for (int i = 0; i < 80; i++) {
        uint64_t S1 = ror64(e, 14) ^ ror64(e, 18) ^ ror64(e, 41);
        uint64_t ch = (e & f) ^ (~e & g);
        t1 = h + S1 + ch + sha512_k[i] + w[i];
        uint64_t S0 = ror64(a, 28) ^ ror64(a, 34) ^ ror64(a, 39);
        uint64_t maj = (a & b0) ^ (a & c0) ^ (b0 & c0);
        t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c0; c0 = b0; b0 = a; a = t1 + t2;
    }
    c->s[0] += a; c->s[1] += b0; c->s[2] += c0; c->s[3] += d;
    c->s[4] += e; c->s[5] += f; c->s[6] += g; c->s[7] += h;
}

static void sha512_init(sha512_ctx *c)
{
    c->s[0] = 0x6a09e667f3bcc908ULL; c->s[1] = 0xbb67ae8584caa73bULL;
    c->s[2] = 0x3c6ef372fe94f82bULL; c->s[3] = 0xa54ff53a5f1d36f1ULL;
    c->s[4] = 0x510e527fade682d1ULL; c->s[5] = 0x9b05688c2b3e6c1fULL;
    c->s[6] = 0x1f83d9abfb41bd6bULL; c->s[7] = 0x5be0cd19137e2179ULL;
    c->len = 0;
    c->idx = 0;
}

static void sha512_update(sha512_ctx *c, const uint8_t *p, size_t n)
{
    c->len += (uint64_t)n;
    while (n > 0) {
        size_t take = 128 - c->idx;
        if (take > n) take = n;
        memcpy(c->buf + c->idx, p, take);
        c->idx += take;
        p += take;
        n -= take;
        if (c->idx == 128) {
            sha512_compress(c, c->buf);
            c->idx = 0;
        }
    }
}

static void sha512_final(sha512_ctx *c, uint8_t out[64])
{
    uint64_t bits = c->len * 8;
    c->buf[c->idx++] = 0x80;
    if (c->idx > 112) {
        memset(c->buf + c->idx, 0, 128 - c->idx);
        sha512_compress(c, c->buf);
        c->idx = 0;
    }
    memset(c->buf + c->idx, 0, 120 - c->idx);
    for (int i = 0; i < 8; i++)
        c->buf[120 + i] = (uint8_t)(bits >> (56 - 8 * i));
    sha512_compress(c, c->buf);
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 8; j++)
            out[8 * i + j] = (uint8_t)(c->s[i] >> (56 - 8 * j));
}

/* ---- Ed25519 verification (TweetNaCl-style GF(2^255 - 19) in 16x16-bit limbs) ---- */
typedef int64_t gf[16];

static const gf gf0 = {0};
static const gf gf1 = {1};
static const gf D_GF = {
    0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
    0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203
};
static const gf D2_GF = {
    0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0,
    0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406
};
static const gf X_GF = {
    0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c,
    0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169
};
static const gf Y_GF = {
    0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
    0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666
};
static const gf I_GF = {
    0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43,
    0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83
};

static void set25519(gf r, const gf a)
{
    for (int i = 0; i < 16; i++) r[i] = a[i];
}

static void car25519(gf o)
{
    for (int i = 0; i < 16; i++) {
        o[i] += (1LL << 16);
        int64_t c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c << 16;
    }
}

static void sel25519(gf p, gf q, int b)
{
    int64_t c = ~(int64_t)(b - 1);
    for (int i = 0; i < 16; i++) {
        int64_t t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

static void pack25519(uint8_t *o, const gf n)
{
    int b;
    gf m, t;
    for (int i = 0; i < 16; i++) t[i] = n[i];
    car25519(t); car25519(t); car25519(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        b = (int)((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        sel25519(t, m, 1 - b);
    }
    for (int i = 0; i < 16; i++) {
        o[2 * i] = (uint8_t)(t[i] & 0xff);
        o[2 * i + 1] = (uint8_t)(t[i] >> 8);
    }
}

static int neq25519(const gf a, const gf b)
{
    uint8_t c[32], d[32];
    pack25519(c, a);
    pack25519(d, b);
    uint8_t diff = 0;
    for (int i = 0; i < 32; i++) diff |= (uint8_t)(c[i] ^ d[i]);
    return diff != 0;
}

static uint8_t par25519(const gf a)
{
    uint8_t d[32];
    pack25519(d, a);
    return (uint8_t)(d[0] & 1);
}

static void unpack25519(gf o, const uint8_t *n)
{
    for (int i = 0; i < 16; i++)
        o[i] = (int64_t)n[2 * i] + ((int64_t)n[2 * i + 1] << 8);
    o[15] &= 0x7fff;
}

static void A(gf o, const gf a, const gf b)
{
    for (int i = 0; i < 16; i++) o[i] = a[i] + b[i];
}

static void Z(gf o, const gf a, const gf b)
{
    for (int i = 0; i < 16; i++) o[i] = a[i] - b[i];
}

static void M(gf o, const gf a, const gf b)
{
    int64_t t[31];
    for (int i = 0; i < 31; i++) t[i] = 0;
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < 16; j++)
            t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; i++) o[i] = t[i];
    car25519(o); car25519(o);
}

static void S(gf o, const gf a) { M(o, a, a); }

static void inv25519(gf o, const gf i)
{
    gf c;
    set25519(c, i);
    for (int a = 253; a >= 0; a--) {
        S(c, c);
        if (a != 2 && a != 4) M(c, c, i);
    }
    set25519(o, c);
}

static void pow2523(gf o, const gf i)
{
    gf c;
    set25519(c, i);
    for (int a = 250; a >= 0; a--) {
        S(c, c);
        if (a != 1) M(c, c, i);
    }
    set25519(o, c);
}

static void add_pt(gf p[4], gf q[4])
{
    gf a, b, c, d, t, e, f, g, h;
    Z(a, p[1], p[0]); Z(t, q[1], q[0]); M(a, a, t);
    A(b, p[0], p[1]); A(t, q[0], q[1]); M(b, b, t);
    M(c, p[3], q[3]); M(c, c, D2_GF);
    M(d, p[2], q[2]); A(d, d, d);
    Z(e, b, a); Z(f, d, c); A(g, d, c); A(h, b, a);
    M(p[0], e, f); M(p[1], h, g); M(p[2], g, f); M(p[3], e, h);
}

static void cswap_pt(gf p[4], gf q[4], uint8_t b)
{
    for (int i = 0; i < 4; i++) sel25519(p[i], q[i], b);
}

static void pack_pt(uint8_t r[32], gf p[4])
{
    gf tx, ty, zi;
    inv25519(zi, p[2]);
    M(tx, p[0], zi);
    M(ty, p[1], zi);
    pack25519(r, ty);
    r[31] ^= (uint8_t)(par25519(tx) << 7);
}

static void scalarmult_pt(gf p[4], gf q[4], const uint8_t *s)
{
    set25519(p[0], gf0); set25519(p[1], gf1);
    set25519(p[2], gf1); set25519(p[3], gf0);
    for (int i = 255; i >= 0; --i) {
        uint8_t b = (uint8_t)((s[i / 8] >> (i & 7)) & 1);
        cswap_pt(p, q, b);
        add_pt(q, p);
        add_pt(p, p);
        cswap_pt(p, q, b);
    }
}

static void scalarbase_pt(gf p[4], const uint8_t *s)
{
    gf q[4];
    set25519(q[0], X_GF); set25519(q[1], Y_GF);
    set25519(q[2], gf1);  M(q[3], X_GF, Y_GF);
    scalarmult_pt(p, q, s);
}

/* Reject non-canonical y >= p (2^255 - 19) */
static int y_is_canonical(const uint8_t s[32])
{
    static const uint8_t p_le[32] = {
        0xed, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f
    };
    for (int i = 31; i >= 0; i--) {
        uint8_t b = (i == 31) ? (uint8_t)(s[i] & 0x7f) : s[i];
        if (b < p_le[i]) return 1;
        if (b > p_le[i]) return 0;
    }
    return 0; /* equal to p */
}

/* Reject non-canonical scalar s >= L */
static int scalar_is_canonical(const uint8_t s[32])
{
    static const uint8_t l_le[32] = {
        0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10
    };
    for (int i = 31; i >= 0; i--) {
        if (s[i] < l_le[i]) return 1;
        if (s[i] > l_le[i]) return 0;
    }
    return 0; /* equal to L */
}

static int unpackneg(gf r[4], const uint8_t p[32])
{
    gf t, chk, num, den, den2, den4, den6;
    if (!y_is_canonical(p))
        return -1;
    set25519(r[2], gf1);
    unpack25519(r[1], p);
    S(num, r[1]);
    M(den, num, D_GF);
    Z(num, num, r[2]);
    A(den, r[2], den);
    S(den2, den);
    S(den4, den2);
    M(den6, den4, den2);
    M(t, den6, num);
    M(t, t, den);
    pow2523(t, t);
    M(t, t, num);
    M(t, t, den);
    M(t, t, den);
    M(r[0], t, den);

    S(chk, r[0]);
    M(chk, chk, den);
    if (neq25519(chk, num)) M(r[0], r[0], I_GF);
    S(chk, r[0]);
    M(chk, chk, den);
    if (neq25519(chk, num)) return -1;

    if (!neq25519(r[0], gf0) && (p[31] >> 7))
        return -1;
    if (par25519(r[0]) == (p[31] >> 7)) Z(r[0], gf0, r[0]);
    M(r[3], r[0], r[1]);
    return 0;
}

static void modL(uint8_t r[32], int64_t x[64])
{
    static const uint8_t L[32] = {
        0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10
    };
    for (int i = 63; i >= 32; --i) {
        int64_t carry = 0;
        for (int j = i - 32; j < i - 12; ++j) {
            x[j] += carry - 16 * x[i] * L[j - (i - 32)];
            carry = (x[j] + 128) >> 8;
            x[j] -= carry << 8;
        }
        x[i - 12] += carry;
        x[i] = 0;
    }
    int64_t carry = 0;
    for (int j = 0; j < 32; ++j) {
        x[j] += carry - (x[31] >> 4) * L[j];
        carry = x[j] >> 8;
        x[j] &= 255;
    }
    for (int j = 0; j < 32; ++j) x[j] -= carry * L[j];
    for (int i = 0; i < 32; ++i) {
        x[i + 1] += x[i] >> 8;
        r[i] = (uint8_t)(x[i] & 255);
    }
}

static void reduce64(uint8_t r[64])
{
    int64_t x[64];
    for (int i = 0; i < 64; i++) x[i] = (int64_t)r[i];
    for (int i = 0; i < 64; i++) r[i] = 0;
    modL(r, x);
}

static int ed25519_verify(const uint8_t pub[32], const uint8_t *msg, size_t mlen, const uint8_t sig[64])
{
    gf p[4], q[4];
    uint8_t t[32], h[64];
    sha512_ctx sh;

    if (!scalar_is_canonical(sig + 32))
        return 0;
    if (unpackneg(q, pub) != 0)
        return 0;
    if (!y_is_canonical(sig))
        return 0;

    sha512_init(&sh);
    sha512_update(&sh, sig, 32);
    sha512_update(&sh, pub, 32);
    sha512_update(&sh, msg, mlen);
    sha512_final(&sh, h);
    reduce64(h);

    scalarmult_pt(p, q, h);
    scalarbase_pt(q, sig + 32);
    add_pt(p, q);
    pack_pt(t, p);

    uint8_t diff = 0;
    for (int i = 0; i < 32; i++) diff |= (uint8_t)(t[i] ^ sig[i]);
    return diff == 0;
}

/* ---- Hex & file helpers ---- */
static int hex_nibble(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int parse_hex(const char *s, uint8_t *out, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        int hi = hex_nibble((unsigned char)s[2 * i]);
        int lo = hex_nibble((unsigned char)s[2 * i + 1]);
        if (hi < 0 || lo < 0) return 0;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return s[2 * n] == 0 || s[2 * n] == '\n' || s[2 * n] == '\r' || s[2 * n] == ' ' || s[2 * n] == '\t';
}

static int load_hex_file(const char *path, uint8_t *out, size_t n)
{
    FILE *f = fopen(path, "r");
    char line[256];
    if (!f) return 0;
    while (fgets(line, (int)sizeof line, f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '#' || *p == '\n' || *p == '\r') continue;
        int ok = parse_hex(p, out, n);
        fclose(f);
        return ok;
    }
    fclose(f);
    return 0;
}

static int sha256_file_hex(const char *path, char hex_out[65])
{
    static const char hx[] = "0123456789abcdef";
    FILE *f = fopen(path, "rb");
    uint8_t buf[8192], dig[32];
    sha256_ctx ctx;
    size_t r;
    if (!f) return 0;
    sha256_init(&ctx);
    while ((r = fread(buf, 1, sizeof buf, f)) > 0)
        sha256_update(&ctx, buf, r);
    if (ferror(f)) {
        fclose(f);
        return 0;
    }
    fclose(f);
    sha256_final(&ctx, dig);
    for (int i = 0; i < 32; i++) {
        hex_out[2 * i] = hx[dig[i] >> 4];
        hex_out[2 * i + 1] = hx[dig[i] & 15];
    }
    hex_out[64] = 0;
    return 1;
}

typedef struct {
    uint8_t *data;
    size_t len, cap;
} mbuf_t;

static int mbuf_append(mbuf_t *b, const void *p, size_t n)
{
    if (b->len + n > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 4096;
        while (nc < b->len + n) nc *= 2;
        uint8_t *nd = (uint8_t *)realloc(b->data, nc);
        if (!nd) return 0;
        b->data = nd;
        b->cap = nc;
    }
    memcpy(b->data + b->len, p, n);
    b->len += n;
    return 1;
}

static int cmd_pkg(const char *pub_path, const char *pkg_dir)
{
    uint8_t pub[32], sig[64];
    int has_sig = 0;
    char path[512], line[512];
    mbuf_t msg = {0};
    FILE *f;

    if (!load_hex_file(pub_path, pub, 32)) {
        fprintf(stderr, "sgverify: cannot read public key %s\n", pub_path);
        return 1;
    }
    if (snprintf(path, sizeof path, "%s/MANIFEST", pkg_dir) >= (int)sizeof path)
        return 1;
    f = fopen(path, "r");
    if (!f) return 1;
    while (fgets(line, (int)sizeof line, f)) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        if (strncmp(line, "SIG_ED25519=", 12) == 0) {
            if (!parse_hex(line + 12, sig, 64)) {
                fclose(f);
                free(msg.data);
                fprintf(stderr, "sgverify: malformed SIG_ED25519\n");
                return 1;
            }
            has_sig = 1;
            continue;
        }
        if (!mbuf_append(&msg, line, l) || !mbuf_append(&msg, "\n", 1)) {
            fclose(f);
            free(msg.data);
            return 1;
        }
    }
    fclose(f);
    if (!has_sig) {
        free(msg.data);
        return 2; /* unsigned */
    }
    if (!mbuf_append(&msg, "---\n", 4)) {
        free(msg.data);
        return 1;
    }

    if (snprintf(path, sizeof path, "%s/FILES.md5", pkg_dir) >= (int)sizeof path) {
        free(msg.data);
        return 1;
    }
    f = fopen(path, "r");
    if (!f) {
        free(msg.data);
        return 1;
    }
    while (fgets(line, (int)sizeof line, f)) {
        char *p = line, *tok[3];
        int nt = 0;
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        while (*p && nt < 3) {
            while (*p == ' ' || *p == '\t') p++;
            if (!*p) break;
            tok[nt++] = p;
            while (*p && *p != ' ' && *p != '\t') p++;
            if (*p) *p++ = 0;
        }
        if (nt == 0) continue;
        while (*p == ' ' || *p == '\t') p++;
        if (nt != 3 || *p != 0) {
            fclose(f);
            free(msg.data);
            return 1;
        }
        char fpath[512], sha[65], entry[640];
        if (snprintf(fpath, sizeof fpath, "%s/files/%s", pkg_dir, tok[2]) >= (int)sizeof fpath ||
            !sha256_file_hex(fpath, sha)) {
            fclose(f);
            free(msg.data);
            return 1;
        }
        int en = snprintf(entry, sizeof entry, "%s %s %s\n", sha, tok[1], tok[2]);
        if (en <= 0 || en >= (int)sizeof entry || !mbuf_append(&msg, entry, (size_t)en)) {
            fclose(f);
            free(msg.data);
            return 1;
        }
    }
    fclose(f);

    int ok = ed25519_verify(pub, msg.data, msg.len, sig);
    free(msg.data);
    return ok ? 0 : 1;
}

static int cmd_file(const char *pub_path, const char *sig_path, const char *target_path)
{
    uint8_t pub[32], sig[64], buf[8192];
    mbuf_t msg = {0};
    FILE *f;
    size_t r;

    if (!load_hex_file(pub_path, pub, 32) || !load_hex_file(sig_path, sig, 64))
        return 1;
    f = fopen(target_path, "rb");
    if (!f) return 1;
    while ((r = fread(buf, 1, sizeof buf, f)) > 0) {
        if (!mbuf_append(&msg, buf, r)) {
            fclose(f);
            free(msg.data);
            return 1;
        }
    }
    fclose(f);
    int ok = ed25519_verify(pub, msg.data ? msg.data : (const uint8_t *)"", msg.len, sig);
    free(msg.data);
    return ok ? 0 : 1;
}

static int cmd_selftest(void)
{
    static const struct { const char *pub, *msg, *sig; size_t mlen; } vecs[3] = {
        {
            "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a",
            "",
            "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
            "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b",
            0
        },
        {
            "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c",
            "72",
            "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
            "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00",
            1
        },
        {
            "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025",
            "af82",
            "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac"
            "18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a",
            2
        }
    };
    for (int i = 0; i < 3; i++) {
        uint8_t pub[32], sig[64], msg[8] = {0};
        if (!parse_hex(vecs[i].pub, pub, 32) || !parse_hex(vecs[i].sig, sig, 64))
            return 1;
        if (vecs[i].mlen && !parse_hex(vecs[i].msg, msg, vecs[i].mlen))
            return 1;
        if (!ed25519_verify(pub, msg, vecs[i].mlen, sig)) {
            fprintf(stderr, "selftest vector %d FAILED\n", i + 1);
            return 1;
        }
        sig[0] ^= 1;
        if (ed25519_verify(pub, msg, vecs[i].mlen, sig)) {
            fprintf(stderr, "selftest vector %d accepted tampered sig\n", i + 1);
            return 1;
        }
    }
    printf("sgverify RFC 8032 Ed25519 self-test PASS (3/3 vectors)\n");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "selftest") == 0)
        return cmd_selftest();
    if (argc == 4 && strcmp(argv[1], "pkg") == 0)
        return cmd_pkg(argv[2], argv[3]);
    if (argc == 5 && strcmp(argv[1], "file") == 0)
        return cmd_file(argv[2], argv[3], argv[4]);
    fprintf(stderr, "usage: sgverify pkg <pubkey> <pkg_dir> | file <pubkey> <sig> <file> | selftest\n");
    return 1;
}
