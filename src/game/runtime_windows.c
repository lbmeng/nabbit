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

bool plat_map_shader_code(size_t size)
{
    if (!size || size > HEAP_MAX)
        return false;
    return VirtualAlloc((void *)(uintptr_t)GUEST_BASE, GUEST_SPACE, MEM_RESERVE, PAGE_NOACCESS)
               == (void *)(uintptr_t)GUEST_BASE
           && VirtualAlloc(G2H(HEAP_BASE), size, MEM_COMMIT, PAGE_READWRITE) == G2H(HEAP_BASE);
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
    if (size < 2)
        return false;
    wchar_t path[32768];
    DWORD length = GetModuleFileNameW(NULL, path, 32768);
    return length && length < 32768 && size <= INT_MAX
           && WideCharToMultiByte(CP_UTF8, 0, path, -1, buffer, (int)size, NULL, NULL) > 0;
}

FILE *plat_fopen_utf8(const char *path, const char *mode)
{
    wchar_t wide[32768], wide_mode[16];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, 32768)
        || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, mode, -1, wide_mode, 16))
        return NULL;
    return _wfopen(wide, wide_mode);
}

bool plat_guest_readable(uint64_t address, size_t size)
{
    if (address >= GUEST_SPACE || size > GUEST_SPACE - address)
        return false;
    uintptr_t cursor = (uintptr_t)G2H((uint32_t)address), end = cursor + size;
    while (cursor < end) {
        MEMORY_BASIC_INFORMATION info;
        if (!VirtualQuery((void *)cursor, &info, sizeof info) || info.State != MEM_COMMIT
            || info.Protect & (PAGE_NOACCESS | PAGE_GUARD))
            return false;
        uintptr_t next = (uintptr_t)info.BaseAddress + info.RegionSize;
        if (next <= cursor)
            return false;
        cursor = next;
    }
    return true;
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
