#include "parse.h"
#include "probe.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

char *next_tok(char **p) {
    char *s = *p;
    while (*s == ' ' || *s == '\t')
        s++;
    if (*s == '\0' || *s == '\n') {
        *p = s;
        return NULL;
    }
    char *start = s;
    while (*s && *s != ' ' && *s != '\t' && *s != '\n')
        s++;
    if (*s) *s++ = '\0';

    *p = s;
    return start;
}

int parse_u64(const char *s, uint64_t *out) {
    if (!s) return -1;
    char *end = NULL;
    errno = 0;
    unsigned long long v = strtoull(s, &end, 0);
    if (errno != 0 || end == s || *end != '\0') return -1;
    *out = (uint64_t)v;
    return 0;
}

int parse_i32(const char *s, int32_t *out) {
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 0);
    if (errno != 0 || end == s || *end != '\0') return -1;
    if (v < INT32_MIN || v > INT32_MAX) return -1;
    *out = (int32_t)v;
    return 0;
}

int parse_f32(const char *s, float *out) {
    char *end = NULL;
    errno = 0;
    float v = strtof(s, &end);
    if (errno != 0 || end == s || *end != '\0') return -1;
    *out = v;
    return 0;
}

int parse_f64(const char *s, double *out) {
    char *end = NULL;
    errno = 0;
    double v = strtod(s, &end);
    if (errno != 0 || end == s || *end != '\0') return -1;
    *out = v;
    return 0;
}

/* Hex literals may contain 'e'; do not mistake them for decimal floats. */
int looks_hex(const char *s) {
    if (*s == '+' || *s == '-') s++;
    return s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
}

int parse_bits(const char *type, const char *val, uint32_t *bits, int *is_f32) {
    if (strcmp(type, "f32") == 0) {
        float f;
        if (parse_f32(val, &f) != 0) return -1;
        *bits = f32_bits(f);
        *is_f32 = 1;
        return 0;
    }
    if (strcmp(type, "i32") != 0) return -1;

    int32_t v;
    if (parse_i32(val, &v) != 0) return -1;
    *bits = (uint32_t)v;
    *is_f32 = 0;
    return 0;
}
