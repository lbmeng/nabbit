#include <windows.h>
#include <limits.h>

#include "runner_host.h"
#include "runtime_host.h"
#include "rt.h"

const char plat_path_separator = '\\';

bool plat_reserve_guest(void)
{
    return VirtualAlloc((void *)(uintptr_t)GUEST_BASE, GUEST_SPACE, MEM_RESERVE | MEM_WRITE_WATCH,
                        PAGE_NOACCESS)
           == (void *)(uintptr_t)GUEST_BASE;
}

uint64_t plat_now_ns(void)
{
    LARGE_INTEGER counter, frequency;
    QueryPerformanceCounter(&counter);
    QueryPerformanceFrequency(&frequency);
    return (uint64_t)counter.QuadPart / frequency.QuadPart * 1000000000
           + (uint64_t)(counter.QuadPart % frequency.QuadPart) * 1000000000 / frequency.QuadPart;
}

void plat_sleep_until_ns(uint64_t deadline)
{
    for (;;) {
        uint64_t now = plat_now_ns();
        if (now >= deadline)
            return;
        uint64_t left = deadline - now;
        if (left >= 1000000)
            Sleep((DWORD)(left / 1000000));
        else
            SwitchToThread();
    }
}

void plat_commit(uint64_t address, uint64_t size)
{
    if (!size)
        return;
    if (address < GUEST_BASE || address >= GUEST_BASE + GUEST_SPACE
        || size > GUEST_BASE + GUEST_SPACE - address)
        runner_fail("invalid guest commit");
    if (!VirtualAlloc((void *)(uintptr_t)address, size, MEM_COMMIT, PAGE_READWRITE))
        runner_fail("guest commit failed");
}

bool plat_exe_path(char *buffer, size_t size)
{
    DWORD length = GetModuleFileNameA(NULL, buffer, (DWORD)size);
    return length && length < size;
}

bool plat_lock_file(const char *path)
{
    HANDLE handle = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, 0, NULL);
    return handle != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION;
}

int plat_written_pages(uint64_t address, uint64_t size, uint64_t *pages, int max,
                       uint64_t *page_size)
{
    if (!valid_write_watch_range(address, size, max))
        return -1;
    ULONG_PTR count = max;
    ULONG granularity = 0;
    UINT result = GetWriteWatch(WRITE_WATCH_FLAG_RESET, (void *)(uintptr_t)address, size,
                                (void **)pages, &count, &granularity);
    *page_size = granularity;
    return result ? -1 : (int)count;
}

const char *plat_write_watch_mode(void)
{
    return "GetWriteWatch";
}
uint64_t plat_write_watch_faults(void)
{
    return 0;
}
