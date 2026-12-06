#pragma once

#include <sanitizer/asan_interface.h>
#include <stdio.h>

#ifdef __clang__
#if !__has_feature(address_sanitizer)
#error "Compile the probe with -fsanitize=address"
#endif
#elif !defined(__SANITIZE_ADDRESS__)
#error "Compile the probe with -fsanitize=address"
#endif

static int check_asan_stack(void)
{
    // Inspect the redzone without reading outside the array
    char buffer[32];
    if (__asan_address_is_poisoned(buffer) || !__asan_address_is_poisoned(buffer + sizeof buffer)) {
        fputs("Missing ASan stack instrumentation\n", stderr);
        return 1;
    }
    puts("ASan stack redzone verified");
    return 0;
}
