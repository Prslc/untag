#ifndef PARSE_H
#define PARSE_H

#include <stdint.h>

char *next_tok(char **p);
int parse_u64(const char *s, uint64_t *out);
int parse_i32(const char *s, int32_t *out);
int parse_f32(const char *s, float *out);
int parse_f64(const char *s, double *out);
int parse_bits(const char *type, const char *val, uint32_t *bits, int *is_f32);
int looks_hex(const char *s);

#endif
