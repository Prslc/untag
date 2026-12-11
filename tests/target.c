#define _GNU_SOURCE
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <unistd.h>

static void *map_page(void) {
    void *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0);
    if (p == MAP_FAILED) {
        perror("mmap");
        _exit(1);
    }
    return p;
}

int main(int argc, char **argv) {
#if defined(PR_SET_PTRACER) && defined(PR_SET_PTRACER_ANY)
    prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY, 0, 0, 0);
#endif

    volatile int32_t *gold = map_page();
    volatile float *price = map_page();
    gold[0] = 1234567;
    gold[1] = 222;
    price[0] = 1.5f;
    *(volatile double *)((char *)price + 8) = 3.25;

    if (argc > 1) {
        int fd = open(argv[1], O_RDONLY);
        if (fd >= 0) {
            void *p = mmap(NULL, 4096, PROT_READ, MAP_PRIVATE, fd, 0);
            (void)p;
            close(fd);
        }
    }

    printf("%d %p %p %p\n", (int)getpid(), (void *)gold, (void *)price,
           (void *)((char *)price + 8));
    fflush(stdout);
    for (;;)
        pause();
}
