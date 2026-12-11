#ifndef SESSION_H
#define SESSION_H

#include "probe.h"

#define SESSION_PATH_MAX 512

typedef struct {
    pid_t pid;
    Range *ranges;
    size_t range_count;
    Hit4 *hits;
    size_t hit_count;
    int have_search;
    int is_f32;
    uintptr_t base;
    int have_base;
    char snap_path[SESSION_PATH_MAX];
    int snap_pending;
    size_t max_hits;
} Session;

enum {
    SESSION_ERR_MAPS = -2,
    SESSION_ERR_SCAN = -3,
    SESSION_ERR_SNAPSHOT = -4,
    SESSION_ERR_NO_SEARCH = -5,
    SESSION_ERR_HITS = -6,
};

int session_init(Session *s, pid_t pid, size_t max_hits);
void session_free(Session *s);
int session_reload_ranges(Session *s);
long session_search(Session *s, uint32_t bits, int is_f32);
long session_refilter(Session *s, uint32_t bits);
long session_filter(Session *s, int mode, int is_f32);
int session_snapshot(Session *s, const char *path);
void session_set_base(Session *s, uintptr_t base);
size_t session_write_all(Session *s, const void *buf, size_t len);

#endif
