/*
 * sglumen_json.h - Minimal zero-malloc JSON object reader for LUMEN META/PROF/LROV.
 * Avoids strtol/strtoull/strtod/atoi/sscanf so it stays glibc-2.28-safe.
 */
#ifndef SGLUMEN_JSON_H
#define SGLUMEN_JSON_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

static inline void sgl_js_ws(const char **pp, const char *end)
{
    const char *p = *pp;
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
        p++;
    *pp = p;
}

/* Skip any JSON value starting at *pp. Returns 0 on valid syntax, -1 on error. */
static int sgl_js_skip_val(const char **pp, const char *end, int depth)
{
    const char *p = *pp;
    if (depth > 32)
        return -1;
    sgl_js_ws(&p, end);
    if (p >= end)
        return -1;
    if (*p == '"') {
        p++;
        while (p < end) {
            if (*p == '\\') {
                p++;
                if (p >= end) return -1;
                p++;
                continue;
            }
            if (*p == '"') {
                *pp = p + 1;
                return 0;
            }
            if ((uint8_t)*p < 0x20u)
                return -1;
            p++;
        }
        return -1;
    }
    if (*p == '{') {
        p++;
        sgl_js_ws(&p, end);
        if (p < end && *p == '}') { *pp = p + 1; return 0; }
        for (;;) {
            sgl_js_ws(&p, end);
            if (p >= end || *p != '"') return -1;
            if (sgl_js_skip_val(&p, end, depth + 1) != 0) return -1;
            sgl_js_ws(&p, end);
            if (p >= end || *p != ':') return -1;
            p++;
            if (sgl_js_skip_val(&p, end, depth + 1) != 0) return -1;
            sgl_js_ws(&p, end);
            if (p >= end) return -1;
            if (*p == '}') { *pp = p + 1; return 0; }
            if (*p != ',') return -1;
            p++;
        }
    }
    if (*p == '[') {
        p++;
        sgl_js_ws(&p, end);
        if (p < end && *p == ']') { *pp = p + 1; return 0; }
        for (;;) {
            if (sgl_js_skip_val(&p, end, depth + 1) != 0) return -1;
            sgl_js_ws(&p, end);
            if (p >= end) return -1;
            if (*p == ']') { *pp = p + 1; return 0; }
            if (*p != ',') return -1;
            p++;
        }
    }
    if (*p == 't' && end - p >= 4 && memcmp(p, "true", 4) == 0) { *pp = p + 4; return 0; }
    if (*p == 'f' && end - p >= 5 && memcmp(p, "false", 5) == 0) { *pp = p + 5; return 0; }
    if (*p == 'n' && end - p >= 4 && memcmp(p, "null", 4) == 0) { *pp = p + 4; return 0; }
    /* number */
    if (*p == '-') p++;
    if (p >= end || *p < '0' || *p > '9') return -1;
    if (*p == '0') {
        p++;
    } else {
        while (p < end && *p >= '0' && *p <= '9') p++;
    }
    if (p < end && *p == '.') {
        p++;
        if (p >= end || *p < '0' || *p > '9') return -1;
        while (p < end && *p >= '0' && *p <= '9') p++;
    }
    if (p < end && (*p == 'e' || *p == 'E')) {
        p++;
        if (p < end && (*p == '+' || *p == '-')) p++;
        if (p >= end || *p < '0' || *p > '9') return -1;
        while (p < end && *p >= '0' && *p <= '9') p++;
    }
    *pp = p;
    return 0;
}

/* Validate that [json, json+len) is a single valid JSON object. */
static inline int sgl_js_validate_obj(const char *json, size_t len)
{
    const char *p = json, *end = json + len;
    sgl_js_ws(&p, end);
    if (p >= end || *p != '{')
        return -1;
    if (sgl_js_skip_val(&p, end, 0) != 0)
        return -1;
    sgl_js_ws(&p, end);
    return (p == end) ? 0 : -1;
}

/* Compare raw JSON string token (without quotes, no escapes expected in keys) with C string. */
static inline int sgl_js_key_eq(const char *s, size_t slen, const char *key)
{
    size_t klen = strlen(key);
    return slen == klen && memcmp(s, key, klen) == 0;
}

/* Callback for each top-level key/value span in a JSON object.
 * Return 0 to continue, non-zero to stop (and propagate that code). */
typedef int (*sgl_js_obj_cb)(void *ctx, const char *key, size_t klen,
                             const char *val, size_t vlen);

static int sgl_js_iter_obj(const char *json, size_t len, sgl_js_obj_cb cb, void *ctx)
{
    const char *p = json, *end = json + len;
    sgl_js_ws(&p, end);
    if (p >= end || *p != '{')
        return -1;
    p++;
    sgl_js_ws(&p, end);
    if (p < end && *p == '}')
        return 0;
    for (;;) {
        sgl_js_ws(&p, end);
        if (p >= end || *p != '"')
            return -1;
        p++;
        const char *k = p;
        while (p < end && *p != '"') {
            if (*p == '\\') p++;
            if (p >= end) return -1;
            p++;
        }
        if (p >= end) return -1;
        size_t klen = (size_t)(p - k);
        p++;
        sgl_js_ws(&p, end);
        if (p >= end || *p != ':') return -1;
        p++;
        sgl_js_ws(&p, end);
        const char *vs = p;
        if (sgl_js_skip_val(&p, end, 1) != 0)
            return -1;
        size_t vlen = (size_t)(p - vs);
        int rc = cb(ctx, k, klen, vs, vlen);
        if (rc != 0)
            return rc;
        sgl_js_ws(&p, end);
        if (p >= end) return -1;
        if (*p == '}') return 0;
        if (*p != ',') return -1;
        p++;
    }
}

/* Parse a strict JSON unsigned integer (no '-', no '.', no 'e'). Returns 0 on ok, -1 on fail. */
static inline int sgl_js_parse_u64(const char *v, size_t vlen, uint64_t *out)
{
    if (vlen == 0 || vlen > 20)
        return -1;
    uint64_t acc = 0;
    for (size_t i = 0; i < vlen; i++) {
        char c = v[i];
        if (c < '0' || c > '9')
            return -1;
        if (i == 0 && c == '0' && vlen > 1)
            return -1;
        uint64_t d = (uint64_t)(c - '0');
        if (acc > (UINT64_MAX - d) / 10u)
            return -1;
        acc = acc * 10u + d;
    }
    *out = acc;
    return 0;
}

static inline int sgl_js_parse_i64(const char *v, size_t vlen, int64_t *out)
{
    int neg = 0;
    if (vlen == 0) return -1;
    if (*v == '-') { neg = 1; v++; vlen--; }
    uint64_t u = 0;
    if (sgl_js_parse_u64(v, vlen, &u) != 0)
        return -1;
    if (neg) {
        if (u > (uint64_t)INT64_MAX + 1u) return -1;
        *out = -(int64_t)u;
    } else {
        if (u > (uint64_t)INT64_MAX) return -1;
        *out = (int64_t)u;
    }
    return 0;
}

/* Parse a JSON number (int or float, optional exponent) into double without strtod. */
static inline int sgl_js_parse_double(const char *v, size_t vlen, double *out)
{
    size_t i = 0;
    int neg = 0;
    if (vlen == 0) return -1;
    if (v[i] == '-') { neg = 1; i++; }
    if (i >= vlen || v[i] < '0' || v[i] > '9') return -1;
    double val = 0.0;
    while (i < vlen && v[i] >= '0' && v[i] <= '9') {
        val = val * 10.0 + (double)(v[i] - '0');
        i++;
    }
    if (i < vlen && v[i] == '.') {
        i++;
        if (i >= vlen || v[i] < '0' || v[i] > '9') return -1;
        double f = 0.1;
        while (i < vlen && v[i] >= '0' && v[i] <= '9') {
            val += (double)(v[i] - '0') * f;
            f *= 0.1;
            i++;
        }
    }
    if (i < vlen && (v[i] == 'e' || v[i] == 'E')) {
        i++;
        int eneg = 0, exp = 0;
        if (i < vlen && (v[i] == '+' || v[i] == '-')) {
            eneg = (v[i] == '-');
            i++;
        }
        if (i >= vlen || v[i] < '0' || v[i] > '9') return -1;
        while (i < vlen && v[i] >= '0' && v[i] <= '9') {
            if (exp < 308) exp = exp * 10 + (v[i] - '0');
            i++;
        }
        double p = 1.0;
        for (int k = 0; k < exp; k++) p *= 10.0;
        val = eneg ? (val / p) : (val * p);
    }
    if (i != vlen) return -1;
    *out = neg ? -val : val;
    return 0;
}

/* Copy a JSON string value (with basic escape decoding) into dst[0..dcap-1]. */
static inline int sgl_js_parse_str(const char *v, size_t vlen, char *dst, size_t dcap)
{
    if (vlen < 2 || v[0] != '"' || v[vlen - 1] != '"' || dcap == 0)
        return -1;
    size_t o = 0;
    for (size_t i = 1; i + 1 < vlen; i++) {
        char c = v[i];
        if (c == '\\' && i + 2 < vlen) {
            i++;
            char e = v[i];
            if (e == 'n') c = '\n';
            else if (e == 'r') c = '\r';
            else if (e == 't') c = '\t';
            else if (e == '"' || e == '\\' || e == '/') c = e;
            else c = '?';
        }
        if (o + 1 < dcap)
            dst[o++] = c;
    }
    dst[o] = '\0';
    return 0;
}

#endif /* SGLUMEN_JSON_H */
