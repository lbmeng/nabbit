#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "settings.h"

#define CHECK(test)                                                                        \
    do {                                                                                   \
        if (!(test)) {                                                                     \
            fprintf(stderr, "line %d: %s (error %lu)\n", __LINE__, #test, GetLastError()); \
            exit(1);                                                                       \
        }                                                                                  \
    } while (0)

int main(int argc, char **argv)
{
    CHECK(argc >= 4);
    char value[NABBIT_SETTING_VALUE_CAP] = "unchanged";
    if (!strcmp(argv[1], "get")) {
        CHECK(nabbit_settings_get(argv[2], value, sizeof value));
        CHECK(!strcmp(value, argv[3]));
    } else if (!strcmp(argv[1], "missing")) {
        CHECK(!nabbit_settings_get(argv[2], value, sizeof value));
        CHECK(GetLastError() == strtoul(argv[3], NULL, 10));
        CHECK(!strcmp(value, "unchanged"));
    } else if (!strcmp(argv[1], "small")) {
        CHECK(!nabbit_settings_get(argv[2], value, 1));
        CHECK(GetLastError() == ERROR_INSUFFICIENT_BUFFER);
        CHECK(!strcmp(value, "unchanged"));
    } else if (!strcmp(argv[1], "reject")) {
        CHECK(!nabbit_settings_set(argv[2], argv[3]));
        if (argc == 5)
            CHECK(GetLastError() == strtoul(argv[4], NULL, 10));
    } else if (!strcmp(argv[1], "locked")) {
        wchar_t path[2048];
        CHECK(GetEnvironmentVariableW(L"NABBIT_USER_DIR", path, 1900));
        wcscat(path, L"\\settings.ini");
        HANDLE file =
            CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        CHECK(file != INVALID_HANDLE_VALUE);
        CHECK(!nabbit_settings_set(argv[2], argv[3]));
        CHECK(GetLastError() == ERROR_SHARING_VIOLATION || GetLastError() == ERROR_ACCESS_DENIED);
        CloseHandle(file);
    } else if (!strcmp(argv[1], "default")) {
        CHECK(nabbit_settings_set_default(argv[2], argv[3]));
    } else if (!strcmp(argv[1], "many")) {
        for (unsigned i = 0; i < 24; ++i) {
            snprintf(value, sizeof value, "%u", i);
            CHECK(nabbit_settings_set(argv[2], value));
        }
    } else {
        CHECK(!strcmp(argv[1], "set"));
        CHECK(nabbit_settings_set(argv[2], argv[3]));
    }
    return 0;
}
