#include <windows.h>
#include <limits.h>

#include "runner_host.h"
#include "runtime_host.h"
#include "rt.h"

bool plat_reserve_guest(void)
{
    return VirtualAlloc((void *)(uintptr_t)GUEST_BASE, GUEST_SPACE, MEM_RESERVE, PAGE_NOACCESS)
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
