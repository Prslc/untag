#include "probe.h"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

int scan_change_ok(uint32_t base_raw, uint32_t cur_raw, int is_f32, int mode) {
    if (mode == CHANGE_UNCHANGED) return cur_raw == base_raw;

    if (is_f32) {
        float a, b;
        memcpy(&a, &base_raw, 4);
        memcpy(&b, &cur_raw, 4);
        return (mode == CHANGE_INC) ? (b > a) : (b < a);
    }

    int32_t a, b;
    memcpy(&a, &base_raw, 4);
    memcpy(&b, &cur_raw, 4);
    return (mode == CHANGE_INC) ? (b > a) : (b < a);
}

uint32_t f32_bits(float f) {
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

long scan_refilter(pid_t pid, uint32_t bits, Hit4 *hits, size_t count) {
    size_t keep = 0;
    for (size_t i = 0; i < count; i++) {
        uint32_t v;
        if (mem_read(pid, hits[i].addr, &v, 4) != 4) continue;
        if (v != bits) continue;
        hits[keep++] = hits[i];
    }
    return (long)keep;
}

/* Compare hits against Hit4.last_raw for unchanged/inc/dec; update last_raw on keep. */
long scan_change(pid_t pid, int is_f32, int mode, Hit4 *hits, size_t count) {
    size_t keep = 0;
    for (size_t i = 0; i < count; i++) {
        uint32_t v;
        if (mem_read(pid, hits[i].addr, &v, 4) != 4) continue;
        if (!scan_change_ok(hits[i].last_raw, v, is_f32, mode)) continue;

        hits[keep] = hits[i];
        hits[keep].last_raw = v;
        keep++;
    }
    return (long)keep;
}

Slot8 slot_decode(const uint8_t b[8]) {
    Slot8 s;
    memcpy(&s.raw, b, 8);
    memcpy(&s.i0, b, 4);
    memcpy(&s.i1, b + 4, 4);
    memcpy(&s.f0, b, 4);
    memcpy(&s.f1, b + 4, 4);
    memcpy(&s.d64, b, 8);
    s.untagged = arm64_untag(s.raw);
    return s;
}

uintptr_t arm64_untag(uint64_t v) { return (uintptr_t)(v & 0x00ffffffffffffffULL); }

long scan_exact(pid_t pid, const Range *ranges, size_t count, uint32_t bits, size_t max_hits,
                Hit4 **out) {
    const size_t chunk = 256 * 1024;
    uint8_t *buf = malloc(chunk);
    if (!buf) return -1;

    size_t cap = 4096, n = 0;
    Hit4 *hits = malloc(cap * sizeof *hits);
    if (!hits) {
        free(buf);
        return -1;
    }

    for (size_t i = 0; i < count; i++) {
        uintptr_t a = ranges[i].start;
        while (a < ranges[i].end) {
            size_t want = ranges[i].end - a;
            if (want > chunk) want = chunk;

            ssize_t got = mem_read(pid, a, buf, want);
            if (got < 0) {
                if (errno == ESRCH || errno == EPERM || errno == EACCES) goto fail;
                a += 4096; // skip last page
                continue;
            }
            if (got == 0) {
                a += 4096;
                continue;
            }

            for (ssize_t off = 0; off + 4 <= got; off += 4) {
                uint32_t v;
                memcpy(&v, buf + off, 4);
                if (v != bits) continue;

                if (max_hits && n == max_hits) goto too_many;

                if (n == cap) {
                    size_t ncap = cap * 2;
                    Hit4 *tmp = realloc(hits, ncap * sizeof *tmp);
                    if (!tmp) goto fail;
                    hits = tmp;
                    cap = ncap;
                }
                hits[n].addr = a + (uintptr_t)off;
                hits[n].last_raw = v;
                n++;
            }
            size_t step = (size_t)got;
            if (step < 4)
                step = 4096;
            else
                step &= ~(size_t)3;
            a += step;
        }
    }
    free(buf);
    *out = hits;
    return (long)n;

too_many:
    free(buf);
    free(hits);
    return PROBE_ERR_HITS;

fail:
    free(buf);
    free(hits);
    return -1;
}
