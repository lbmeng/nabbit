#include <sys/wait.h>
#include <unistd.h>

#include "game_memory_tests.h"

void rt_fatal_trace(void)
{
    abort();
}

static void check_untracked_writes(void)
{
    uint64_t pages[2], bytes, start = GUEST_BASE + HEAP_BASE;
    CHECK(plat_written_pages(start, 8192, pages, 2, &bytes) == -1);
    ST32(HEAP_BASE + 4096, 321);
    CHECK(plat_written_pages(start, 8192, pages, 2, &bytes) == -1);
    CHECK(plat_guest_readable(HEAP_BASE, 8192));
    CHECK(LD32(HEAP_BASE) == 123 && LD32(HEAP_BASE + 4096) == 321);
}

int main(void)
{
    check_guest_mapping();
    // Each process selects its tracking mode on the first query
    pid_t child = fork();
    CHECK(child >= 0);
    if (!child) {
        CHECK(setenv("NABBIT_DISABLE_WRITE_WATCH", "1", 1) == 0);
        check_untracked_writes();
        _exit(0);
    }
    int status;
    CHECK(waitpid(child, &status, 0) == child);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);

    uint64_t pages[2], bytes;
    if (plat_written_pages(GUEST_BASE + HEAP_BASE, 8192, pages, 2, &bytes) < 0) {
        check_untracked_writes();
        puts("Linux guest memory: PAGEMAP_SCAN unavailable, untracked writes verified");
    } else {
        CHECK(bytes == 4096);
        check_written_pages();
        puts("Linux guest memory: PAGEMAP_SCAN and untracked writes verified");
    }
    return 0;
}
