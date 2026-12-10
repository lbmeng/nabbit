#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "graphics/cache.h"

int main(int argc, char **argv)
{
    if (argc != 2)
        return 1;
    nabbit_cache_init();
    if (!strcmp(argv[1], "hold")) {
        if (!nabbit_cache_writable())
            return 2;
        puts("ready");
        fflush(stdout);
        Sleep(10000);
        return 0;
    }
    if (!strcmp(argv[1], "readonly")) {
        return nabbit_cache_writable() || nabbit_cache_write("test.bin", "blocked", 7) ? 2 : 0;
    }
    if (!strcmp(argv[1], "roundtrip")) {
        if (!nabbit_cache_writable() || !nabbit_cache_write("test.bin", "original", 8))
            return 2;
        if (nabbit_cache_write("../escape", "bad", 3) || nabbit_cache_write("/escape", "bad", 3))
            return 2;
        HANDLE blocked = CreateFileA("cache/test.bin", GENERIC_READ, FILE_SHARE_READ, NULL,
                                     OPEN_EXISTING, 0, NULL);
        if (blocked == INVALID_HANDLE_VALUE)
            return 2;
        bool replaced = nabbit_cache_write("test.bin", "replace", 7);
        CloseHandle(blocked);
        if (replaced)
            return 2;
    }
    size_t size = 777;
    void *data = nabbit_cache_read("test.bin", 7, &size);
    if (data || size != 777)
        return 2;
    data = nabbit_cache_read("test.bin", 1024, &size);
    bool ok = data && size == 8 && !memcmp(data, "original", 8);
    free(data);
    return ok ? 0 : 2;
}
