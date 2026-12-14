#include "ngm_value.h"
#include "ngm_protocol.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DEPTH 16

static int take(ngm_args *a, size_t n, const uint8_t **p) {
    if (a->err || n > a->len - a->pos) {
        a->err = NGM_ERR_SHORT;
        return -1;
    }
    *p = a->buf + a->pos;
    a->pos += n;
    return 0;
}
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* Skips one value (with its tag). */
static int skip_value(ngm_args *a, int depth) {
    const uint8_t *p = NULL;
    unsigned n, i;
    if (depth > MAX_DEPTH) return a->err = NGM_ERR_COUNT;
    if (take(a, 1, &p)) return a->err;
    switch (p[0]) {
    case NGM_VAL_NIL: case NGM_VAL_FALSE: case NGM_VAL_TRUE: return 0;
    case NGM_VAL_INT: return take(a, 4, &p) ? a->err : 0;
    case NGM_VAL_NUM: return take(a, 8, &p) ? a->err : 0;
    case NGM_VAL_STR:
        if (take(a, 2, &p)) return a->err;
        return take(a, rd16(p), &p) ? a->err : 0;
    case NGM_VAL_ARRAY: case NGM_VAL_MAP: {
        int map = p[0] == NGM_VAL_MAP;
        if (take(a, 2, &p)) return a->err;
        n = rd16(p) * (map ? 2u : 1u);
        for (i = 0; i < n; i++)
            if (skip_value(a, depth + 1)) return a->err;
        return 0;
    }
    default:
        return a->err = NGM_ERR_TYPE;
    }
}

int ngm_args_open(ngm_args *a, const uint8_t *buf, size_t len) {
    const uint8_t *p = NULL;
    ngm_args check;
    int i;
    memset(a, 0, sizeof(*a));
    a->buf = buf;
    a->len = len;
    if (len == 0) return 0;
    if (!buf) return a->err = NGM_ERR_ARG;
    if (take(a, 1, &p) || p[0] != NGM_VAL_ARRAY || take(a, 2, &p)) return a->err = NGM_ERR_TYPE;
    a->count = rd16(p);
    /* validate the whole block once, so reading cannot fail half-way */
    check = *a;
    for (i = 0; i < check.count; i++)
        if (skip_value(&check, 1)) return a->err = check.err;
    if (check.pos != len) return a->err = NGM_ERR_TRAILING;
    return a->count;
}

int ngm_args_peek(const ngm_args *a) {
    if (a->err || a->index >= a->count || a->pos >= a->len) return -1;
    return a->buf[a->pos];
}

int ngm_args_skip(ngm_args *a) {
    if (ngm_args_peek(a) < 0) return NGM_ERR_ARG;
    a->index++;
    return skip_value(a, 1);
}

int ngm_args_number(ngm_args *a, double *out) {
    const uint8_t *p = NULL;
    int t = ngm_args_peek(a);
    if (t == NGM_VAL_INT) {
        take(a, 1, &p);
        take(a, 4, &p);
        *out = (double)(int32_t)rd32(p);
        a->index++;
        return 0;
    }
    if (t == NGM_VAL_NUM) {
        uint64_t bits;
        take(a, 1, &p);
        take(a, 8, &p);
        bits = (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32;
        memcpy(out, &bits, 8);
        a->index++;
        return isfinite(*out) ? 0 : NGM_ERR_ARG;
    }
    if (t == NGM_VAL_STR) {
        char s[64], *end;
        if (ngm_args_string(a, s, sizeof(s)) != 0) return NGM_ERR_ARG;
        *out = strtod(s, &end);
        return (end != s && *end == 0 && isfinite(*out)) ? 0 : NGM_ERR_ARG;
    }
    ngm_args_skip(a);
    return NGM_ERR_ARG;
}

int ngm_args_string(ngm_args *a, char *out, size_t cap) {
    const uint8_t *p = NULL;
    int t = ngm_args_peek(a);
    if (!cap) return NGM_ERR_ARG;
    out[0] = 0;
    if (t == NGM_VAL_STR) {
        unsigned n;
        take(a, 1, &p);
        take(a, 2, &p);
        n = rd16(p);
        take(a, n, &p);
        a->index++;
        if (n >= cap || memchr(p, 0, n)) return NGM_ERR_STRING;
        memcpy(out, p, n);
        out[n] = 0;
        return 0;
    }
    if (t == NGM_VAL_INT || t == NGM_VAL_NUM) {
        double d;
        if (ngm_args_number(a, &d) != 0) return NGM_ERR_ARG;
        if (d == floor(d) && fabs(d) < 1e15) snprintf(out, cap, "%.0f", d);
        else snprintf(out, cap, "%g", d);
        return 0;
    }
    ngm_args_skip(a);
    return NGM_ERR_ARG;
}

/* ------------------------------------------------------------ writer */

static void put(ngm_args_writer *w, const void *p, size_t n) {
    if (w->err) return;
    if (n > w->cap - w->pos || w->pos + n > NGM_MAX_EVENT_ARGS) {
        w->err = NGM_ERR_SPACE;
        return;
    }
    memcpy(w->buf + w->pos, p, n);
    w->pos += n;
}
static void put8(ngm_args_writer *w, uint8_t v) { put(w, &v, 1); }
static void put16(ngm_args_writer *w, uint16_t v) { uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; put(w, b, 2); }
static void put32(ngm_args_writer *w, uint32_t v) {
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    put(w, b, 4);
}

void ngm_args_begin(ngm_args_writer *w, uint8_t *buf, size_t cap) {
    memset(w, 0, sizeof(*w));
    w->buf = buf;
    w->cap = cap;
    put8(w, NGM_VAL_ARRAY);
    put16(w, 0); /* count, filled in by ngm_args_end */
}
void ngm_args_add_nil(ngm_args_writer *w) { put8(w, NGM_VAL_NIL); w->count++; }
void ngm_args_add_bool(ngm_args_writer *w, int v) { put8(w, v ? NGM_VAL_TRUE : NGM_VAL_FALSE); w->count++; }
void ngm_args_add_number(ngm_args_writer *w, double v) {
    if (v == floor(v) && v >= -2147483648.0 && v <= 2147483647.0) {
        put8(w, NGM_VAL_INT);
        put32(w, (uint32_t)(int32_t)v);
    } else {
        uint64_t bits;
        memcpy(&bits, &v, 8);
        put8(w, NGM_VAL_NUM);
        put32(w, (uint32_t)bits);
        put32(w, (uint32_t)(bits >> 32));
    }
    w->count++;
}
void ngm_args_add_string(ngm_args_writer *w, const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n > 0xFFFF) { w->err = NGM_ERR_STRING; return; }
    put8(w, NGM_VAL_STR);
    put16(w, (uint16_t)n);
    put(w, s, n);
    w->count++;
}
int ngm_args_end(ngm_args_writer *w) {
    if (w->err) return w->err;
    if (w->count > 0xFFFF) return NGM_ERR_COUNT;
    w->buf[1] = (uint8_t)w->count;
    w->buf[2] = (uint8_t)(w->count >> 8);
    return (int)w->pos;
}
