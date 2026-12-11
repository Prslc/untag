#include "session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int session_init(Session *s, pid_t pid, size_t max_hits) {
    memset(s, 0, sizeof *s);
    s->pid = pid;
    s->max_hits = max_hits;
    return session_reload_ranges(s);
}

void session_free(Session *s) {
    free(s->hits);
    free(s->ranges);
    memset(s, 0, sizeof *s);
}

int session_reload_ranges(Session *s) {
    free(s->ranges);
    s->ranges = NULL;
    s->range_count = 0;
    return mem_anon_rw_ranges(s->pid, &s->ranges, &s->range_count);
}

long session_search(Session *s, uint32_t bits, int is_f32) {
    free(s->hits);
    s->hits = NULL;
    s->hit_count = 0;
    s->snap_pending = 0;

    if (session_reload_ranges(s) != 0) {
        s->have_search = 0;
        return SESSION_ERR_MAPS;
    }

    long n = scan_exact(s->pid, s->ranges, s->range_count, bits, s->max_hits, &s->hits);
    if (n == PROBE_ERR_HITS) {
        s->have_search = 0;
        return SESSION_ERR_HITS;
    }
    if (n < 0) {
        s->have_search = 0;
        return SESSION_ERR_SCAN;
    }

    s->hit_count = (size_t)n;
    s->is_f32 = is_f32;
    s->have_search = 1;
    return n;
}

long session_refilter(Session *s, uint32_t bits) {
    if (!s->have_search) return SESSION_ERR_NO_SEARCH;
    if (!s->hits || s->hit_count == 0) {
        s->hit_count = 0;
        return 0;
    }

    s->hit_count = (size_t)scan_refilter(s->pid, bits, s->hits, s->hit_count);
    return (long)s->hit_count;
}

long session_filter(Session *s, int mode, int is_f32) {
    if (s->hit_count == 0 && s->snap_pending && s->snap_path[0]) {
        if (session_reload_ranges(s) != 0) return SESSION_ERR_MAPS;

        free(s->hits);
        s->hits = NULL;
        long n = snap_diff(s->pid, s->ranges, s->range_count, s->snap_path, is_f32, mode,
                           s->max_hits, &s->hits);
        if (n == PROBE_ERR_HITS) return SESSION_ERR_HITS;
        if (n < 0) return SESSION_ERR_SNAPSHOT;

        s->hit_count = (size_t)n;
        s->snap_pending = 0;
        if (!s->have_search) {
            s->have_search = 1;
            s->is_f32 = is_f32;
        }
    } else if (s->have_search) {
        s->hit_count = (size_t)scan_change(s->pid, is_f32, mode, s->hits, s->hit_count);
    } else {
        s->hit_count = 0;
    }

    return (long)s->hit_count;
}

int session_snapshot(Session *s, const char *path) {
    if (snap_save(s->pid, s->ranges, s->range_count, path) != 0) return -1;

    free(s->hits);
    s->hits = NULL;
    s->hit_count = 0;
    snprintf(s->snap_path, sizeof s->snap_path, "%s", path);
    s->snap_pending = 1;
    return 0;
}

void session_set_base(Session *s, uintptr_t base) {
    s->base = base;
    s->have_base = 1;
}

size_t session_write_all(Session *s, const void *buf, size_t len) {
    size_t ok = 0;
    for (size_t i = 0; i < s->hit_count; i++) {
        if (mem_write(s->pid, s->hits[i].addr, buf, len) == (ssize_t)len) ok++;
    }
    return ok;
}
