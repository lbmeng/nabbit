#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>

static inline bool host_random_bytes(void *bytes, size_t size)
{
    return size <= MAXDWORD
           && BCryptGenRandom(NULL, (unsigned char *)bytes, (ULONG)size,
                              BCRYPT_USE_SYSTEM_PREFERRED_RNG)
                  == 0;
}
#else
#include <sys/random.h>

static inline bool host_random_bytes(void *bytes, size_t size)
{
    return getentropy(bytes, size) == 0;
}
#endif
