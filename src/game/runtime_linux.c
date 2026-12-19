#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <linux/userfaultfd.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "rt.h"

const char plat_path_separator = '/';

static atomic_uchar committed[GUEST_SPACE / GUEST_PAGE_SIZE];

bool plat_reserve_guest(void)
{
    if (sysconf(_SC_PAGESIZE) != GUEST_PAGE_SIZE)
        return false;
    void *base = (void *)(uintptr_t)GUEST_BASE;
    void *window = mmap(base, GUEST_SPACE, PROT_NONE,
                        MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    // Older kernels can ignore MAP_FIXED_NOREPLACE and treat base as a hint
    if (window == base)
        return true;
    if (window != MAP_FAILED)
        munmap(window, GUEST_SPACE);
    return false;
}

void plat_commit(uint64_t address, uint64_t size)
{
    if (!size)
        return;
    if (address < GUEST_BASE || address >= GUEST_BASE + GUEST_SPACE
        || size > GUEST_BASE + GUEST_SPACE - address)
        FATAL("invalid guest commit\n");
    uint64_t first = (address - GUEST_BASE) / GUEST_PAGE_SIZE;
    uint64_t end = (address - GUEST_BASE + size + GUEST_PAGE_SIZE - 1) / GUEST_PAGE_SIZE;
    while (first < end && atomic_load_explicit(&committed[first], memory_order_acquire))
        ++first;
    if (first == end)
        return;
    void *start = (void *)(uintptr_t)(GUEST_BASE + first * GUEST_PAGE_SIZE);
    if (mprotect(start, (end - first) * GUEST_PAGE_SIZE, PROT_READ | PROT_WRITE))
        FATAL("cannot commit guest memory: %s\n", strerror(errno));
    for (uint64_t page = first; page < end; ++page)
        atomic_store_explicit(&committed[page], 1, memory_order_release);
}

bool plat_map_shader_code(size_t size)
{
    if (!size || size > HEAP_MAX)
        return false;
    if (!plat_reserve_guest())
        return false;
    plat_commit(GUEST_BASE + HEAP_BASE, size);
    return true;
}

bool plat_guest_readable(uint64_t address, size_t size)
{
    if (address >= GUEST_SPACE || size > GUEST_SPACE - address)
        return false;
    if (!size)
        return true;
    uint64_t end = (address + size + GUEST_PAGE_SIZE - 1) / GUEST_PAGE_SIZE;
    for (uint64_t page = address / GUEST_PAGE_SIZE; page < end; ++page)
        if (!atomic_load_explicit(&committed[page], memory_order_acquire))
            return false;
    return true;
}

uint64_t plat_now_ns(void)
{
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return time.tv_sec * UINT64_C(1000000000) + time.tv_nsec;
}

void plat_sleep_until_ns(uint64_t deadline)
{
    struct timespec time = {.tv_sec = deadline / 1000000000, .tv_nsec = deadline % 1000000000};
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &time, NULL) == EINTR) {
    }
}

bool plat_exe_path(char *buffer, size_t size)
{
    if (size < 2)
        return false;
    ssize_t n = readlink("/proc/self/exe", buffer, size);
    if (n <= 0 || (size_t)n >= size)
        return false;
    buffer[n] = 0;
    return true;
}

FILE *plat_fopen_utf8(const char *path, const char *mode)
{
    return fopen(path, mode);
}

// Linux 6.7+ can atomically collect and reset page writes without trapping
// application threads in a signal handler. The renderer already supports
// content hashing where the kernel, sandbox or build headers lack this API
#if defined(UFFD_FEATURE_WP_ASYNC) && defined(PAGEMAP_SCAN) && defined(SYS_userfaultfd)
static int pagemap = -1;
static pthread_once_t watch_once = PTHREAD_ONCE_INIT;

static void watch_heap(void)
{
    if (getenv("NABBIT_DISABLE_WRITE_WATCH"))
        return;
    int fd = syscall(SYS_userfaultfd, O_CLOEXEC | O_NONBLOCK | UFFD_USER_MODE_ONLY);
    if (fd < 0)
        return;
    struct uffdio_api api = {.api = UFFD_API, .features = UFFD_FEATURE_WP_ASYNC};
    struct uffdio_register reg = {.range = {GUEST_BASE + HEAP_BASE, HEAP_MAX},
                                  .mode = UFFDIO_REGISTER_MODE_WP};
    if (ioctl(fd, UFFDIO_API, &api) || !(api.features & UFFD_FEATURE_WP_ASYNC)
        || ioctl(fd, UFFDIO_REGISTER, &reg)) {
        close(fd);
        return;
    }
    pagemap = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC);
    // The userfaultfd owns the registration for the lifetime of the game
    if (pagemap < 0)
        close(fd);
}

int plat_written_pages(uint64_t address, uint64_t size, uint64_t *pages, int max,
                       uint64_t *page_size)
{
    if (!valid_write_watch_range(address, size, max))
        return -1;
    pthread_once(&watch_once, watch_heap);
    if (pagemap < 0)
        return -1;
    *page_size = GUEST_PAGE_SIZE;
    struct page_region regions[64];
    struct pm_scan_arg scan = {
        .size = sizeof scan,
        .start = address,
        .end = address + size,
        .flags = PM_SCAN_WP_MATCHING | PM_SCAN_CHECK_WPASYNC,
        .vec = (uintptr_t)regions,
        .vec_len = sizeof regions / sizeof *regions,
        .category_mask = PAGE_IS_WRITTEN,
        .return_mask = PAGE_IS_WRITTEN,
    };
    int count = 0;
    while (scan.start < scan.end) {
        int n = ioctl(pagemap, PAGEMAP_SCAN, &scan);
        if (n < 0 || scan.walk_end <= scan.start)
            return -1;
        for (int i = 0; i < n && count < max; ++i)
            for (uint64_t p = regions[i].start; p < regions[i].end && count < max;
                 p += GUEST_PAGE_SIZE)
                pages[count++] = p;
        scan.start = scan.walk_end;
    }
    return count;
}
#else
int plat_written_pages(uint64_t address, uint64_t size, uint64_t *pages, int max,
                       uint64_t *page_size)
{
    (void)address;
    (void)size;
    (void)pages;
    (void)max;
    (void)page_size;
    return -1;
}
#endif

const char *plat_write_watch_mode(void)
{
    return "PAGEMAP_SCAN";
}
uint64_t plat_write_watch_faults(void)
{
    return 0;
}
