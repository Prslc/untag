#ifndef PROBE_H
#define PROBE_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef struct {
    uintptr_t start, end;
} Range;

typedef struct {
    uintptr_t addr;
    uint32_t last_raw;
} Hit4;

typedef struct {
    uintptr_t start;
    size_t len;
    uint64_t off;
} SnapSeg;

typedef struct {
    uint64_t raw;
    int32_t i0, i1;
    float f0, f1;
    double d64;
    uintptr_t untagged;
} Slot8;

ssize_t mem_read(pid_t pid, uintptr_t addr, void *buf, size_t len);
ssize_t mem_write(pid_t pid, uintptr_t addr, const void *buf, size_t len);

int mem_anon_rw_ranges(pid_t pid, Range **out, size_t *count);

/* Find a process by exact cmdline; prefer one whose maps contain any --lib substring. */
int pkg_find(const char *package, const char *const *libs, size_t lib_count, pid_t *out_pid,
             char *out_name, size_t out_sz, size_t *out_matches, int *out_lib_matched);

/* Returned when a scan or snapshot diff would exceed the hit limit. */
#define PROBE_ERR_HITS (-2)

long scan_exact(pid_t pid, const Range *ranges, size_t count, uint32_t bits, size_t max_hits,
                Hit4 **out);
long scan_refilter(pid_t pid, uint32_t bits, Hit4 *hits, size_t count);

enum { CHANGE_UNCHANGED = 0, CHANGE_INC, CHANGE_DEC };
int scan_change_ok(uint32_t base_raw, uint32_t cur_raw, int is_f32, int mode);
long scan_change(pid_t pid, int is_f32, int mode, Hit4 *hits, size_t count);

/* Snapshot: write the readable bytes of ranges into a baseline file. */
int snap_save(pid_t pid, const Range *ranges, size_t count, const char *path);
/* Default snapshot path, choosing the first writable temp directory. */
void snap_default_path(pid_t pid, char *out, size_t out_sz);
/* Snapshot diff: first filter after s; segments with changed map bounds are skipped. */
long snap_diff(pid_t pid, const Range *ranges, size_t count, const char *path, int is_f32, int mode,
               size_t max_hits, Hit4 **out);

Slot8 slot_decode(const uint8_t bytes[8]);
uintptr_t arm64_untag(uint64_t v);
uint32_t f32_bits(float f);

#endif
