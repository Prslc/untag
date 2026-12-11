#define _GNU_SOURCE
#include "probe.h"

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

static bool all_digits(const char *s) {
    if (!s || *s == '\0') return false;

    for (; *s; s++) {
        if (!isdigit((unsigned char)*s)) { return false; }
    }
    return true;
}

static int read_cmdline0(pid_t pid, char *out, size_t out_sz) {
    if (out_sz < 2) return -1;

    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/cmdline", (int)pid);

    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;

    ssize_t n = read(fd, out, out_sz - 1);
    close(fd);
    if (n <= 0) return -1;

    out[n] = '\0';
    size_t len = strlen(out);
    while (len > 0 && isspace((unsigned char)out[len - 1])) {
        out[--len] = '\0';
    }
    return len ? 0 : -1;
}

static bool maps_has_lib(pid_t pid, const char *const *libs, size_t count) {
    if (count == 0) return false;

    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/maps", (int)pid);

    FILE *fp = fopen(path, "r");
    if (!fp) return false;

    char *line = NULL;
    size_t cap = 0;
    bool hit = false;
    while (!hit && getline(&line, &cap, fp) != -1) {
        for (size_t i = 0; i < count; i++) {
            if (libs[i] && *libs[i] && strstr(line, libs[i])) {
                hit = true;
                break;
            }
        }
    }
    free(line);
    fclose(fp);
    return hit;
}

int pkg_find(const char *package, const char *const *libs, size_t lib_count, pid_t *out_pid,
             char *out_name, size_t out_sz, size_t *out_matches, int *out_lib_matched) {
    DIR *d = opendir("/proc");
    if (!d) return -1;

    pid_t first = -1;
    char first_name[256] = { 0 };
    pid_t lib_pid = -1;
    char lib_name[256] = { 0 };
    size_t matches = 0;
    struct dirent *de;

    while ((de = readdir(d))) {
        if (!all_digits(de->d_name)) continue;

        pid_t pid = (pid_t)atoi(de->d_name);
        if (pid == getpid()) continue;

        char name[256];
        if (read_cmdline0(pid, name, sizeof name) != 0) continue;
        if (strcmp(name, package) != 0) continue;

        matches++;
        if (first < 0) {
            first = pid;
            snprintf(first_name, sizeof first_name, "%s", name);
        }
        if (lib_count > 0 && lib_pid < 0 && maps_has_lib(pid, libs, lib_count)) {
            lib_pid = pid;
            snprintf(lib_name, sizeof lib_name, "%s", name);
        }
    }
    closedir(d);

    if (matches == 0) return -1;

    *out_matches = matches;
    if (lib_pid >= 0) {
        *out_pid = lib_pid;
        snprintf(out_name, out_sz, "%s", lib_name);
        *out_lib_matched = 1;
        return 0;
    }

    *out_pid = first;
    snprintf(out_name, out_sz, "%s", first_name);
    *out_lib_matched = 0;
    return 0;
}
