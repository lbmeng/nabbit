#include "host_error.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host_files.h"
#include "settings.h"
#ifndef _WIN32
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif

#define CHECK(test)                                                                           \
    do {                                                                                      \
        if (!(test)) {                                                                        \
            fprintf(stderr, "line %d: %s (error %lu)\n", __LINE__, #test, host_error_code()); \
            exit(1);                                                                          \
        }                                                                                     \
    } while (0)

int main(int argc, char **argv)
{
    CHECK(argc >= 4);
    char value[NABBIT_SETTING_VALUE_CAP] = "unchanged";
    if (!strcmp(argv[1], "directories")) {
        HostChar tiny[2];
        CHECK(!host_native_path(tiny, 0, "x"));
        CHECK(!host_native_path(tiny, 1, "x"));
        CHECK(host_native_path(tiny, 2, "x"));
        char path[8192] = "unchanged";
        CHECK(!nabbit_user_subdirectory("../escape", path, sizeof path));
        CHECK(!strcmp(path, "unchanged"));
        CHECK(!nabbit_user_subdirectory("screenshots", path, 1));
        CHECK(!strcmp(path, "unchanged"));
        CHECK(nabbit_user_subdirectory("screenshots", path, sizeof path));
#ifdef _WIN32
        CHECK(strstr(path, "\\screenshots"));
        wchar_t wide[4096];
        CHECK(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, 4096));
        CHECK(GetFileAttributesW(wide) & FILE_ATTRIBUTE_DIRECTORY);
#else
        struct stat st;
        CHECK(strstr(path, "/screenshots") && !stat(path, &st) && S_ISDIR(st.st_mode));
#endif
    } else if (!strcmp(argv[1], "get")) {
        CHECK(nabbit_settings_get(argv[2], value, sizeof value));
        CHECK(!strcmp(value, argv[3]));
    } else if (!strcmp(argv[1], "missing")) {
        CHECK(!nabbit_settings_get(argv[2], value, sizeof value));
        CHECK(host_error_code() == strtoul(argv[3], NULL, 10));
        CHECK(!strcmp(value, "unchanged"));
    } else if (!strcmp(argv[1], "small")) {
        CHECK(!nabbit_settings_get(argv[2], value, 1));
        CHECK(host_error_code() == HOST_SMALL);
        CHECK(!strcmp(value, "unchanged"));
    } else if (!strcmp(argv[1], "reject")) {
        CHECK(!nabbit_settings_set(argv[2], argv[3]));
        if (argc == 5)
            CHECK(host_error_code() == strtoul(argv[4], NULL, 10));
    } else if (!strcmp(argv[1], "locked")) {
#ifdef _WIN32
        wchar_t path[2048];
        CHECK(GetEnvironmentVariableW(L"NABBIT_USER_DIR", path, 1900));
        wcscat(path, L"\\settings.ini");
        HANDLE file =
            CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        CHECK(file != INVALID_HANDLE_VALUE);
        CHECK(!nabbit_settings_set(argv[2], argv[3]));
        CHECK(host_error_code() == ERROR_SHARING_VIOLATION
              || host_error_code() == ERROR_ACCESS_DENIED);
        CloseHandle(file);

        wcscpy(wcsrchr(path, L'.'), L".lock");
        file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
        CHECK(file != INVALID_HANDLE_VALUE);
        ULONGLONG start = GetTickCount64();
        CHECK(!nabbit_settings_set(argv[2], argv[3]));
        CHECK(host_error_code() == ERROR_LOCK_VIOLATION);
        CHECK(GetTickCount64() - start >= 5000);
        CloseHandle(file);
        CHECK(nabbit_settings_set_default(argv[2], argv[3]));
#else
        char path[4096];
        snprintf(path, sizeof path, "%s/settings.lock", getenv("NABBIT_USER_DIR"));
        int fd = host_lock_file(path, false);
        CHECK(fd >= 0);
        CHECK(host_lock_file(path, false) < 0 && errno == EWOULDBLOCK);
        struct timespec start, end;
        CHECK(!clock_gettime(CLOCK_MONOTONIC, &start));
        CHECK(!nabbit_settings_set(argv[2], argv[3]) && errno == EWOULDBLOCK);
        CHECK(!clock_gettime(CLOCK_MONOTONIC, &end));
        CHECK(end.tv_sec - start.tv_sec > 5
              || (end.tv_sec - start.tv_sec == 5 && end.tv_nsec >= start.tv_nsec));
        close(fd);
        CHECK(nabbit_settings_set_default(argv[2], argv[3]));
#endif
    } else if (!strcmp(argv[1], "default")) {
        CHECK(nabbit_settings_set_default(argv[2], argv[3]));
    } else if (!strcmp(argv[1], "batch")) {
        NabbitSetting changes[] = {{"batch.first", "1"}, {"batch.second", "2"}};
        CHECK(nabbit_settings_set_many(changes, 2));
        changes[0].value = "changed";
        changes[1].key = "invalid key";
        CHECK(!nabbit_settings_set_many(changes, 2));
        CHECK(nabbit_settings_get("batch.first", value, sizeof value) && !strcmp(value, "1"));
        changes[1].key = "batch.first";
        CHECK(!nabbit_settings_set_many(changes, 2));
        CHECK(!nabbit_settings_set_many(NULL, 0));
        changes[1].key = "batch.second";
        CHECK(nabbit_settings_set_many(changes, 2));
        CHECK(nabbit_settings_get("batch.first", value, sizeof value) && !strcmp(value, "changed"));
        CHECK(nabbit_settings_get("batch.second", value, sizeof value) && !strcmp(value, "2"));
        CHECK(!nabbit_settings_compare_exchange("batch.first", "stale", "lost"));
        CHECK(host_error_code() == HOST_RETRY);
        CHECK(!nabbit_settings_compare_exchange("batch.first", NULL, "lost"));
        CHECK(host_error_code() == HOST_RETRY);
        CHECK(nabbit_settings_get("batch.first", value, sizeof value) && !strcmp(value, "changed"));
        CHECK(nabbit_settings_compare_exchange("batch.first", "changed", "new"));
        CHECK(nabbit_settings_compare_exchange("batch.absent", NULL, "initial"));
        CHECK(nabbit_settings_get("batch.absent", value, sizeof value)
              && !strcmp(value, "initial"));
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
