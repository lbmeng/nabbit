#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "cpu.h"

#ifdef _WIN32
#include <windows.h>
static inline bool test_guest_memory(size_t size)
{
    return VirtualAlloc(G2H(0), size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) == G2H(0);
}
static inline uint64_t test_clock_ns(void)
{
    return GetTickCount64() * UINT64_C(1000000);
}
#else
#include <sys/mman.h>
#include <time.h>
static inline bool test_guest_memory(size_t size)
{
    return mmap(G2H(0), size, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0)
           == G2H(0);
}
static inline uint64_t test_clock_ns(void)
{
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return time.tv_sec * UINT64_C(1000000000) + time.tv_nsec;
}
#endif
