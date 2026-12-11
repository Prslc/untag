#include "view.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

static bool ranges_of(const Range *ranges, size_t rc, uintptr_t addr, Range *out) {
    if (!ranges || !out) return false;

    for (size_t i = 0; i < rc; i++) {
        if (addr >= ranges[i].start && addr < ranges[i].end) {
            *out = ranges[i];
            return true;
        }
    }
    return false;
}

void view_dump(pid_t pid, const Range *ranges, size_t rc, uintptr_t addr) {
    Range r;
    if (!ranges_of(ranges, rc, addr, &r)) {
        fprintf(stderr, "0x%llx is not within the anonymous rw-p segment\n",
                (unsigned long long)addr);
        return;
    }

    uintptr_t start = (addr - r.start > 64) ? addr - 64 : r.start;
    start &= ~(uintptr_t)7;

    uintptr_t end = start + 128;
    if (end > r.end || end < start) end = r.end;
    if (start >= end) return;

    uint8_t buf[128];
    ssize_t got = mem_read(pid, start, buf, end - start);
    if (got <= 0) {
        fprintf(stderr, "dump 0x%llx: %s\n", (unsigned long long)start, strerror(errno));
        return;
    }

    for (ssize_t off = 0; off + 8 <= got; off += 8) {
        Slot8 s = slot_decode(buf + off);
        uintptr_t at = start + (uintptr_t)off;
        long long rel = (long long)at - (long long)addr;
        printf("%+5lld  0x%012llx  u64=%016llx untag=0x%012llx  "
               "i=[%d,%d]  f=[%.4g,%.4g]  d=%.6g\n",
               rel, (unsigned long long)at, (unsigned long long)s.raw,
               (unsigned long long)s.untagged, s.i0, s.i1, s.f0, s.f1, s.d64);
    }
}

void view_hits(const Hit4 *hits, size_t count) {
    printf("hits: %zu\n", count);
    for (size_t i = 0; i < count && i < 10; i++)
        printf("  [%zu] 0x%llx\n", i, (unsigned long long)hits[i].addr);
    if (count > 10) printf("  ... %zu more\n", count - 10);
}
