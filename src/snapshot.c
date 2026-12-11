#define _GNU_SOURCE
#include "probe.h"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define SNAP_VERSION 1u
#define SNAP_CHUNK (1024 * 1024)

typedef struct {
    char magic[8];
    uint32_t version;
    uint32_t pid;
    uint64_t created;
    uint64_t seg_count;
    uint64_t table_off;
} SnapHeader;

typedef struct {
    uint64_t start;
    uint64_t len;
    uint64_t off;
    uint64_t map_start;
    uint64_t map_end;
} SnapDiskSeg;

static const char snap_magic[8] = { 'M', 'E', 'M', 'S', 'N', 'A', 'P', '1' };

void snap_default_path(pid_t pid, char *out, size_t out_sz) {
    const char *dir = getenv("TMPDIR");
    if (!dir || !*dir || access(dir, W_OK) != 0) {
        if (access("/data/local/tmp", W_OK) == 0)
            dir = "/data/local/tmp";
        else if (access("/tmp", W_OK) == 0)
            dir = "/tmp";
        else
            dir = ".";
    }
    snprintf(out, out_sz, "%s/untag-%d.snap", dir, (int)pid);
}

typedef struct {
    SnapDiskSeg *v;
    size_t n;
    size_t cap;
} SegVec;

static int seg_push(SegVec *sv, uintptr_t start, size_t len, off_t off, uintptr_t map_start,
                    uintptr_t map_end) {
    if (sv->n == sv->cap) {
        size_t ncap = sv->cap ? sv->cap * 2 : 64;
        SnapDiskSeg *tmp = realloc(sv->v, ncap * sizeof *tmp);
        if (!tmp) return -1;
        sv->v = tmp;
        sv->cap = ncap;
    }
    sv->v[sv->n++] = (SnapDiskSeg){
        .start = (uint64_t)start,
        .len = (uint64_t)len,
        .off = (uint64_t)off,
        .map_start = (uint64_t)map_start,
        .map_end = (uint64_t)map_end,
    };
    return 0;
}

static int flush_run(SegVec *sv, uintptr_t start, size_t len, off_t off, uintptr_t map_start,
                     uintptr_t map_end) {
    if (len == 0) return 0;
    return seg_push(sv, start, len, off, map_start, map_end);
}

int snap_save(pid_t pid, const Range *ranges, size_t count, const char *path) {
    char tmp[1024];
    int tlen = snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (tlen < 0 || (size_t)tlen >= sizeof tmp) {
        errno = ENAMETOOLONG;
        return -1;
    }

    FILE *fp = fopen(tmp, "wb");
    if (!fp) return -1;

    int err = 0;
    SnapHeader h = { 0 };
    memcpy(h.magic, snap_magic, sizeof h.magic);
    h.version = SNAP_VERSION;
    h.pid = (uint32_t)pid;
    h.created = (uint64_t)time(NULL);

    SegVec sv = { 0 };
    uint8_t *buf = NULL;

    if (fwrite(&h, sizeof h, 1, fp) != 1) {
        err = errno ? errno : EIO;
        goto fail;
    }

    buf = malloc(SNAP_CHUNK);
    if (!buf) {
        err = ENOMEM;
        goto fail;
    }

    for (size_t i = 0; i < count; i++) {
        uintptr_t a = ranges[i].start;
        uintptr_t run_start = 0;
        size_t run_len = 0;
        off_t run_off = 0;

        while (a < ranges[i].end) {
            size_t want = ranges[i].end - a;
            if (want > SNAP_CHUNK) want = SNAP_CHUNK;

            ssize_t got = mem_read(pid, a, buf, want);
            if (got < 0) {
                if (errno == ESRCH || errno == EPERM || errno == EACCES) {
                    err = errno;
                    goto fail;
                }
                if (flush_run(&sv, run_start, run_len, run_off, ranges[i].start, ranges[i].end) !=
                    0) {
                    err = ENOMEM;
                    goto fail;
                }
                run_len = 0;
                a += 4096;
                continue;
            }
            if (got == 0) {
                if (flush_run(&sv, run_start, run_len, run_off, ranges[i].start, ranges[i].end) !=
                    0) {
                    err = ENOMEM;
                    goto fail;
                }
                run_len = 0;
                a += 4096;
                continue;
            }

            size_t usable = (size_t)got & ~(size_t)3;
            if (usable == 0) {
                if (flush_run(&sv, run_start, run_len, run_off, ranges[i].start, ranges[i].end) !=
                    0) {
                    err = ENOMEM;
                    goto fail;
                }
                run_len = 0;
                a += 4096;
                continue;
            }

            if (run_len == 0) {
                run_off = ftello(fp);
                if (run_off < 0) {
                    err = errno ? errno : EIO;
                    goto fail;
                }
                run_start = a;
            }
            if (fwrite(buf, 1, usable, fp) != usable) {
                err = errno ? errno : EIO;
                goto fail;
            }
            run_len += usable;
            a += usable;

            /* Short read means a hole: close the current run and retry from the breakpoint. */
            if ((size_t)got < want) {
                if (flush_run(&sv, run_start, run_len, run_off, ranges[i].start, ranges[i].end) !=
                    0) {
                    err = ENOMEM;
                    goto fail;
                }
                run_len = 0;
            }
        }

        if (flush_run(&sv, run_start, run_len, run_off, ranges[i].start, ranges[i].end) != 0) {
            err = ENOMEM;
            goto fail;
        }
    }

    off_t table_off = ftello(fp);
    if (table_off < 0) {
        err = errno ? errno : EIO;
        goto fail;
    }
    if (sv.n && fwrite(sv.v, sizeof *sv.v, sv.n, fp) != sv.n) {
        err = errno ? errno : EIO;
        goto fail;
    }

    h.seg_count = (uint64_t)sv.n;
    h.table_off = (uint64_t)table_off;
    if (fseeko(fp, 0, SEEK_SET) != 0) {
        err = errno ? errno : EIO;
        goto fail;
    }
    if (fwrite(&h, sizeof h, 1, fp) != 1) {
        err = errno ? errno : EIO;
        goto fail;
    }
    if (fclose(fp) != 0) {
        fp = NULL;
        err = errno ? errno : EIO;
        goto fail;
    }
    fp = NULL;

    if (rename(tmp, path) != 0) {
        err = errno;
        goto fail;
    }

    free(sv.v);
    free(buf);
    return 0;

fail:
    if (fp) fclose(fp);
    free(sv.v);
    free(buf);
    unlink(tmp);
    errno = err ? err : EIO;
    return -1;
}

static int range_matches(const Range *ranges, size_t count, uint64_t map_start, uint64_t map_end) {
    for (size_t i = 0; i < count; i++) {
        if ((uint64_t)ranges[i].start == map_start && (uint64_t)ranges[i].end == map_end) return 1;
    }
    return 0;
}

long snap_diff(pid_t pid, const Range *ranges, size_t count, const char *path, int is_f32, int mode,
               size_t max_hits, Hit4 **out) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;

    SnapHeader h;
    SnapDiskSeg *segs = NULL;
    uint8_t *base = NULL;
    uint8_t *cur = NULL;
    Hit4 *hits = NULL;
    long ret = -1;

    if (fread(&h, sizeof h, 1, fp) != 1) {
        errno = EINVAL;
        goto done;
    }
    if (memcmp(h.magic, snap_magic, sizeof h.magic) != 0 || h.version != SNAP_VERSION) {
        errno = EINVAL;
        goto done;
    }
    if (h.pid != (uint32_t)pid || h.seg_count > 1000000) {
        errno = EINVAL;
        goto done;
    }

    if (h.seg_count) {
        segs = malloc((size_t)h.seg_count * sizeof *segs);
        if (!segs) goto done;
        if (fseeko(fp, (off_t)h.table_off, SEEK_SET) != 0) goto done;
        if (fread(segs, sizeof *segs, (size_t)h.seg_count, fp) != (size_t)h.seg_count) {
            errno = EINVAL;
            goto done;
        }
    }

    base = malloc(SNAP_CHUNK);
    cur = malloc(SNAP_CHUNK);
    if (!base || !cur) goto done;

    size_t cap = 4096, n = 0;
    hits = malloc(cap * sizeof *hits);
    if (!hits) goto done;

    for (size_t i = 0; i < h.seg_count; i++) {
        SnapDiskSeg *s = &segs[i];
        if (s->len < 4) continue;
        if (s->start < s->map_start || s->start > s->map_end) continue;
        if (s->len > s->map_end - s->start) continue;
        if (!range_matches(ranges, count, s->map_start, s->map_end)) continue;
        if (fseeko(fp, (off_t)s->off, SEEK_SET) != 0) continue;

        uint64_t pos = 0;
        while (pos + 4 <= s->len) {
            size_t want = (size_t)(s->len - pos);
            if (want > SNAP_CHUNK) want = SNAP_CHUNK;
            want &= ~(size_t)3;
            if (want == 0) break;

            if (fread(base, 1, want, fp) != want) break;
            ssize_t got = mem_read(pid, (uintptr_t)(s->start + pos), cur, want);
            if (got < 4) break;

            size_t m = (size_t)got;
            if (m > want) m = want;
            m &= ~(size_t)3;

            for (size_t off = 0; off + 4 <= m; off += 4) {
                uint32_t b, v;
                memcpy(&b, base + off, 4);
                memcpy(&v, cur + off, 4);
                if (!scan_change_ok(b, v, is_f32, mode)) continue;

                if (max_hits && n == max_hits) {
                    ret = PROBE_ERR_HITS;
                    goto done;
                }

                if (n == cap) {
                    size_t ncap = cap * 2;
                    Hit4 *tmp = realloc(hits, ncap * sizeof *tmp);
                    if (!tmp) goto done;
                    hits = tmp;
                    cap = ncap;
                }
                hits[n].addr = (uintptr_t)(s->start + pos + off);
                hits[n].last_raw = v;
                n++;
            }

            pos += m;
            if (m < want) break;
        }
    }

    *out = hits;
    hits = NULL;
    ret = (long)n;

done:
    free(segs);
    free(base);
    free(cur);
    free(hits);
    fclose(fp);
    return ret;
}
