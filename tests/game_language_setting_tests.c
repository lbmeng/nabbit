#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "language_setting.h"

#define CHECK(test)                                            \
    do {                                                       \
        if (!(test)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #test); \
            exit(1);                                           \
        }                                                      \
    } while (0)

int main(int argc, char **argv)
{
    CHECK(argc == 3);
    nabbit_language_setting_load(0x7fff);
    if (!strcmp(argv[1], "load")) {
        CHECK(!strcmp(nabbit_language_setting(), argv[2]));
    } else if (!strcmp(argv[1], "save")) {
        CHECK(nabbit_language_setting_save(argv[2], 0x7fff));
        CHECK(!strcmp(nabbit_language_setting(), argv[2]));
    } else {
        char before[8];
        strcpy(before, nabbit_language_setting());
        HANDLE locked = INVALID_HANDLE_VALUE;
        if (!strcmp(argv[1], "locked")) {
            wchar_t path[2048];
            DWORD size = GetEnvironmentVariableW(L"NABBIT_USER_DIR", path, 2048);
            CHECK(size && size < 2000);
            wcscat(path, L"\\language.txt");
            locked = CreateFileW(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
            CHECK(locked != INVALID_HANDLE_VALUE);
        } else
            CHECK(!strcmp(argv[1], "invalid"));
        CHECK(!nabbit_language_setting_save(argv[2], 0x7fff));
        CHECK(!strcmp(nabbit_language_setting(), before));
        if (locked != INVALID_HANDLE_VALUE)
            CloseHandle(locked);
    }
    return 0;
}
