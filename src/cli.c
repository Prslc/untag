#define _GNU_SOURCE
#include "parse.h"
#include "probe.h"
#include "session.h"
#include "view.h"

#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#define MAX_LIBS 16
#define DEFAULT_MAX_HITS (4u * 1024u * 1024u)

static int usage(const char *argv0) {
    fprintf(stderr, "usage: %s [--lib SUBSTR]... [--max-hits N] <pid|package>\n", argv0);
    return 1;
}

static void report_hits_limit(const Session *s) {
    fprintf(stderr, "too many hits (limit %zu); raise --max-hits or narrow the search\n",
            s->max_hits);
}

static void cmd_s(Session *s, char *rest) {
    char *arg = next_tok(&rest);
    char path[SESSION_PATH_MAX];
    if (arg)
        snprintf(path, sizeof path, "%s", arg);
    else
        snap_default_path(s->pid, path, sizeof path);

    if (session_reload_ranges(s) != 0) {
        fprintf(stderr, "maps: %s\n", strerror(errno));
        return;
    }

    printf("snapshotting %zu ranges -> %s\n", s->range_count, path);
    fflush(stdout);
    if (session_snapshot(s, path) != 0) {
        fprintf(stderr, "snapshot failed: %s\n", strerror(errno));
        return;
    }
    printf("snapshot ready: %s\n", s->snap_path);
}

static void cmd_f(Session *s, char *rest) {
    char *a = next_tok(&rest);
    char *b = next_tok(&rest);
    if (!a) {
        fprintf(stderr, "usage: f i32|f32 <v>   or   f <v> to refilter\n");
        return;
    }

    uint32_t bits;
    if (!b) {
        /* Refilter: reuse the previous search type. */
        if (!s->have_search) {
            fprintf(stderr, "run f i32|f32 <v> first\n");
            return;
        }
        char *e = NULL;
        if (s->is_f32) {
            float f = strtof(a, &e);
            if (e == a || *e != '\0') {
                fprintf(stderr, "bad f32\n");
                return;
            }
            bits = f32_bits(f);
        } else {
            long v = strtol(a, &e, 0);
            if (e == a || *e != '\0') {
                fprintf(stderr, "bad i32\n");
                return;
            }
            bits = (uint32_t)(int32_t)v;
        }
        long n = session_refilter(s, bits);
        if (n == SESSION_ERR_NO_SEARCH) {
            fprintf(stderr, "run f i32|f32 <v> first\n");
            return;
        }
        if (n < 0) {
            fprintf(stderr, "scan: %s\n", strerror(errno));
            return;
        }
    } else {
        /* New search: re-read maps, the heap changes. */
        int is_f32;
        if (parse_bits(a, b, &bits, &is_f32) != 0) {
            fprintf(stderr, "usage: f i32|f32 <v>\n");
            return;
        }
        long n = session_search(s, bits, is_f32);
        if (n == SESSION_ERR_HITS) {
            report_hits_limit(s);
            return;
        }
        if (n == SESSION_ERR_MAPS) {
            fprintf(stderr, "maps: %s\n", strerror(errno));
            return;
        }
        if (n < 0) {
            fprintf(stderr, "scan: %s\n", strerror(errno));
            return;
        }
    }
    view_hits(s->hits, s->hit_count);
}

static void cmd_filter(Session *s, const char *cmd, char *rest) {
    int mode = (cmd[0] == 'u') ? CHANGE_UNCHANGED : (cmd[0] == '+') ? CHANGE_INC : CHANGE_DEC;

    int is_f32 = s->is_f32;
    char *type_arg = next_tok(&rest);
    if (type_arg) {
        if (strcmp(type_arg, "i32") == 0)
            is_f32 = 0;
        else if (strcmp(type_arg, "f32") == 0)
            is_f32 = 1;
        else {
            fprintf(stderr, "usage: u / + / - [i32|f32]\n");
            return;
        }
        if (next_tok(&rest)) {
            fprintf(stderr, "usage: u / + / - [i32|f32]\n");
            return;
        }
        s->is_f32 = is_f32;
    }

    long n = session_filter(s, mode, is_f32);
    if (n == SESSION_ERR_HITS) {
        report_hits_limit(s);
        return;
    }
    if (n == SESSION_ERR_MAPS) {
        fprintf(stderr, "maps: %s\n", strerror(errno));
        return;
    }
    if (n == SESSION_ERR_SNAPSHOT) {
        fprintf(stderr, "snapshot diff: %s\n", strerror(errno));
        return;
    }
    if (n < 0) {
        fprintf(stderr, "filter: %s\n", strerror(errno));
        return;
    }
    view_hits(s->hits, s->hit_count);
}

static void cmd_d(Session *s, char *rest) {
    char *tok = next_tok(&rest);
    if (!tok) {
        fprintf(stderr, "usage: d <idx|0xaddr>\n");
        return;
    }

    uintptr_t addr;
    if (tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'X')) {
        uint64_t a;
        if (parse_u64(tok, &a) != 0) {
            fprintf(stderr, "bad addr\n");
            return;
        }
        addr = arm64_untag(a);
    } else {
        uint64_t idx;
        if (parse_u64(tok, &idx) != 0 || idx >= s->hit_count) {
            fprintf(stderr, "idx out of range (hits=%zu)\n", s->hit_count);
            return;
        }
        addr = s->hits[idx].addr;
    }
    view_dump(s->pid, s->ranges, s->range_count, addr);
}

static void cmd_x(Session *s, char *rest) {
    uint64_t a;
    if (parse_u64(next_tok(&rest), &a) != 0) {
        fprintf(stderr, "usage: x <addr>\n");
        return;
    }
    view_dump(s->pid, s->ranges, s->range_count, arm64_untag(a));
}

static void cmd_b(Session *s, char *rest) {
    uint64_t a;
    if (parse_u64(next_tok(&rest), &a) != 0) {
        fprintf(stderr, "usage: b <addr>\n");
        return;
    }
    session_set_base(s, arm64_untag(a));
    printf("base=0x%llx\n", (unsigned long long)s->base);
}

static void cmd_p(Session *s, char *rest) {
    char *t1 = next_tok(&rest);
    char *t2 = next_tok(&rest);
    char *t3 = next_tok(&rest);
    const char *type = NULL;
    char *dst = NULL;
    char *val = NULL;

    if (t1 && (strcmp(t1, "i32") == 0 || strcmp(t1, "f32") == 0 || strcmp(t1, "f64") == 0)) {
        type = t1;
        dst = t2;
        val = t3;
    } else {
        dst = t1;
        val = t2;
        if (t3) {
            fprintf(stderr, "unexpected argument: %s\n", t3);
            return;
        }
    }
    if (!dst || !val) {
        fprintf(stderr, "usage: p [i32|f32|f64] <addr|+off> <val>\n");
        return;
    }

    uintptr_t target;
    if (dst[0] == '+') {
        uint64_t off;
        if (!s->have_base) {
            fprintf(stderr, "run b <addr> first\n");
            return;
        }
        if (parse_u64(dst + 1, &off) != 0 || off > UINTPTR_MAX - s->base) {
            fprintf(stderr, "bad offset\n");
            return;
        }
        target = s->base + (uintptr_t)off;
    } else {
        uint64_t a;
        if (parse_u64(dst, &a) != 0) {
            fprintf(stderr, "bad addr\n");
            return;
        }
        target = (uintptr_t)a;
    }
    target = arm64_untag(target);

    if (!type) type = (!looks_hex(val) && strpbrk(val, ".eE")) ? "f64" : "i32";

    if (strcmp(type, "f32") == 0) {
        float f;
        if (parse_f32(val, &f) != 0) {
            fprintf(stderr, "bad f32\n");
            return;
        }
        ssize_t w = mem_write(s->pid, target, &f, 4);
        printf("p 0x%llx <- f32 %.6g  (%zd/4)\n", (unsigned long long)target, (double)f, w);
    } else if (strcmp(type, "f64") == 0) {
        double d;
        if (parse_f64(val, &d) != 0) {
            fprintf(stderr, "bad f64\n");
            return;
        }
        ssize_t w = mem_write(s->pid, target, &d, 8);
        printf("p 0x%llx <- f64 %.6g  (%zd/8)\n", (unsigned long long)target, d, w);
    } else {
        int32_t i;
        if (parse_i32(val, &i) != 0) {
            fprintf(stderr, "bad i32\n");
            return;
        }
        ssize_t w = mem_write(s->pid, target, &i, 4);
        printf("p 0x%llx <- i32 %d  (%zd/4)\n", (unsigned long long)target, i, w);
    }
}

static void cmd_w(Session *s, char *rest) {
    char *t1 = next_tok(&rest);
    char *t2 = next_tok(&rest);
    const char *type = NULL;
    char *val = NULL;

    if (t1 && (strcmp(t1, "i32") == 0 || strcmp(t1, "f32") == 0 || strcmp(t1, "f64") == 0)) {
        type = t1;
        val = t2;
    } else {
        val = t1;
        if (t2) {
            fprintf(stderr, "usage: w [i32|f32|f64] <v>\n");
            return;
        }
    }
    if (!val) {
        fprintf(stderr, "usage: w [i32|f32|f64] <v>\n");
        return;
    }
    if (!type) type = s->is_f32 ? "f32" : "i32";

    size_t ok = 0;
    if (strcmp(type, "f32") == 0) {
        float f;
        if (parse_f32(val, &f) != 0) {
            fprintf(stderr, "bad f32\n");
            return;
        }
        ok = session_write_all(s, &f, 4);
    } else if (strcmp(type, "f64") == 0) {
        double d;
        if (parse_f64(val, &d) != 0) {
            fprintf(stderr, "bad f64\n");
            return;
        }
        ok = session_write_all(s, &d, 8);
    } else {
        int32_t i;
        if (parse_i32(val, &i) != 0) {
            fprintf(stderr, "bad i32\n");
            return;
        }
        ok = session_write_all(s, &i, 4);
    }
    printf("wrote %zu/%zu\n", ok, s->hit_count);
}

int main(int argc, char **argv) {
    const char *libs[MAX_LIBS];
    size_t lib_count = 0;
    const char *target = NULL;
    size_t max_hits = DEFAULT_MAX_HITS;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--lib") == 0) {
            if (i + 1 >= argc || !*argv[i + 1] || lib_count == MAX_LIBS) return usage(argv[0]);
            libs[lib_count++] = argv[++i];
        } else if (strncmp(arg, "--lib=", 6) == 0) {
            if (!arg[6] || lib_count == MAX_LIBS) return usage(argv[0]);
            libs[lib_count++] = arg + 6;
        } else if (strcmp(arg, "--max-hits") == 0) {
            uint64_t v;
            if (i + 1 >= argc || argv[i + 1][0] == '-' || parse_u64(argv[++i], &v) != 0 ||
                v > (uint64_t)SIZE_MAX)
                return usage(argv[0]);
            max_hits = (size_t)v;
        } else if (strncmp(arg, "--max-hits=", 11) == 0) {
            uint64_t v;
            if (arg[11] == '-' || parse_u64(arg + 11, &v) != 0 || v > (uint64_t)SIZE_MAX)
                return usage(argv[0]);
            max_hits = (size_t)v;
        } else if (arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "unknown option: %s\n", arg);
            return usage(argv[0]);
        } else if (target) {
            fprintf(stderr, "unexpected argument: %s\n", arg);
            return usage(argv[0]);
        } else {
            target = arg;
        }
    }

    if (!target) return usage(argv[0]);

    pid_t pid;
    char *end = NULL;
    errno = 0;
    long maybe_pid = strtol(target, &end, 10);
    if (errno == 0 && end != target && *end == '\0' && maybe_pid > 0 && maybe_pid <= INT_MAX) {
        pid = (pid_t)maybe_pid;
    } else {
        char name[256];
        size_t matches = 0;
        int lib_matched = 0;
        if (pkg_find(target, libs, lib_count, &pid, name, sizeof name, &matches, &lib_matched) !=
            0) {
            fprintf(stderr, "process not found: %s\n", target);
            return 1;
        }
        if (matches > 1 && !lib_matched) {
            if (lib_count > 0)
                fprintf(stderr,
                        "warning: %zu processes match %s; none matched --lib, using pid %d\n",
                        matches, target, (int)pid);
            else
                fprintf(stderr,
                        "warning: %zu processes match %s; using pid %d (pass a pid or --lib)\n",
                        matches, target, (int)pid);
        }
        printf("package %s -> pid %d\n", name, (int)pid);
    }

    Session s;
    if (session_init(&s, pid, max_hits) != 0) {
        fprintf(stderr, "/proc/%d/maps: %s\n", (int)pid, strerror(errno));
        session_free(&s);
        return 1;
    }
    printf("pid=%d, anon rw-p ranges=%zu\n", (int)s.pid, s.range_count);

    char line[256];
    for (;;) {
        fputs("> ", stdout);
        fflush(stdout);
        if (!fgets(line, sizeof line, stdin)) break;

        char *rest = line;
        char *cmd = next_tok(&rest);
        if (!cmd) continue;

        if (strcmp(cmd, "q") == 0) {
            break;
        } else if (strcmp(cmd, "s") == 0) {
            cmd_s(&s, rest);
        } else if (strcmp(cmd, "f") == 0) {
            cmd_f(&s, rest);
        } else if (strcmp(cmd, "u") == 0 || strcmp(cmd, "+") == 0 || strcmp(cmd, "-") == 0) {
            cmd_filter(&s, cmd, rest);
        } else if (strcmp(cmd, "d") == 0) {
            cmd_d(&s, rest);
        } else if (strcmp(cmd, "x") == 0) {
            cmd_x(&s, rest);
        } else if (strcmp(cmd, "b") == 0) {
            cmd_b(&s, rest);
        } else if (strcmp(cmd, "p") == 0) {
            cmd_p(&s, rest);
        } else if (strcmp(cmd, "w") == 0) {
            cmd_w(&s, rest);
        } else {
            fprintf(stderr, "unknown command: %s\n", cmd);
        }
    }

    session_free(&s);
    return 0;
}
