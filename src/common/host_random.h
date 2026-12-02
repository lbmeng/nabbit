#pragma once

#include <stdbool.h>
#include <stddef.h>

#include <windows.h>
#include <bcrypt.h>

static inline bool host_random_bytes(void *bytes, size_t size)
{
    return size <= MAXDWORD
           && BCryptGenRandom(NULL, bytes, (ULONG)size, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}
