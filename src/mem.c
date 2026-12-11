#define _GNU_SOURCE

#include "probe.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/uio.h>
#include <unistd.h>

#ifdef UNTAG_FORCE_PROC_MEM
#define FALLBACK_DEFAULT 1
#else
#define FALLBACK_DEFAULT 0
#endif

static pid_t cache_pid = -1;
static int read_fd = -1;
static int write_fd = -1;
static int read_fallback = FALLBACK_DEFAULT;
static int write_fallback = FALLBACK_DEFAULT;

static void reset_cache(pid_t pid) {
    if (cache_pid == pid) return;

    if (read_fd >= 0) close(read_fd);
    if (write_fd >= 0) close(write_fd);
    read_fd = -1;
    write_fd = -1;
    read_fallback = FALLBACK_DEFAULT;
    write_fallback = FALLBACK_DEFAULT;
    cache_pid = pid;
}

static int open_proc_mem(pid_t pid, int for_write) {
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/mem", (int)pid);

    int fd = open(path, for_write ? O_RDWR : O_RDONLY);
    if (fd < 0 && for_write) fd = open(path, O_WRONLY);
    return fd;
}

/* process_vm_* may be missing or blocked; these are worth retrying via /proc/pid/mem. */
static int vm_fallback_errno(int err) {
    return err == ENOSYS || err == EINVAL || err == EPERM || err == EACCES || err == EOPNOTSUPP;
}

ssize_t mem_read(pid_t pid, uintptr_t addr, void *buf, size_t len) {
    reset_cache(pid);

    if (!read_fallback) {
        struct iovec local = { .iov_base = buf, .iov_len = len };
        struct iovec remote = { .iov_base = (void *)addr, .iov_len = len };
        ssize_t n = process_vm_readv(pid, &local, 1, &remote, 1, 0);
        if (n >= 0) return n;
        if (!vm_fallback_errno(errno)) return -1;
    }

    if (read_fd < 0) {
        read_fd = open_proc_mem(pid, 0);
        if (read_fd < 0) return -1;
        read_fallback = 1;
    }
    return pread(read_fd, buf, len, (off_t)addr);
}

ssize_t mem_write(pid_t pid, uintptr_t addr, const void *buf, size_t len) {
    reset_cache(pid);

    if (!write_fallback) {
        struct iovec local = { .iov_base = (void *)buf, .iov_len = len };
        struct iovec remote = { .iov_base = (void *)addr, .iov_len = len };
        ssize_t n = process_vm_writev(pid, &local, 1, &remote, 1, 0);
        if (n >= 0) return n;
        if (!vm_fallback_errno(errno)) return -1;
    }

    if (write_fd < 0) {
        write_fd = open_proc_mem(pid, 1);
        if (write_fd < 0) return -1;
        write_fallback = 1;
    }
    return pwrite(write_fd, buf, len, (off_t)addr);
}

static int parse_anon_rw(const char *line, Range *out) {
    unsigned long long s, e;
    char perms[8];
    int path_pos = 0;

    /* addr perms offset dev inode pathname */
    if (sscanf(line, "%llx-%llx %7s %*s %*s %*s %n", &s, &e, perms, &path_pos) < 3) return 0;
    if (strcmp(perms, "rw-p") != 0) return 0;

    const char *p = line + path_pos;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == '\0' || *p == '\n' || strncmp(p, "[anon:", 6) == 0) {
        out->start = (uintptr_t)s;
        out->end = (uintptr_t)e;
        return 1;
    }
    return 0;
}

int mem_anon_rw_ranges(pid_t pid, Range **out, size_t *count) {
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/maps", (int)pid);

    FILE *fp = fopen(path, "r");
    if (!fp) return -1;

    size_t cap = 64, n = 0;
    Range *v = malloc(cap * sizeof *v);
    if (!v) {
        fclose(fp);
        return -1;
    }

    char line[512];
    while (fgets(line, sizeof line, fp)) {
        Range r;
        if (!parse_anon_rw(line, &r)) continue;
        if (n == cap) {
            Range *tmp = realloc(v, cap * 2 * sizeof *v);
            if (!tmp) {
                free(v);
                fclose(fp);
                errno = ENOMEM;
                return -1;
            }
            v = tmp;
            cap *= 2;
        }
        v[n++] = r;
    }
    fclose(fp);
    *out = v;
    *count = n;
    return 0;
}
