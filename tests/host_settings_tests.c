#include "host_error.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host_files.h"
#include "settings.h"
#ifndef _WIN32
#include <pthread.h>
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

typedef struct {
    const HostChar *path;
    atomic_bool finished;
} Writer;

#ifdef _WIN32
static DWORD WINAPI waiting_writer(void *arg)
{
#else
static void *waiting_writer(void *arg)
{
#endif
    Writer *writer = arg;
    HostFile file = host_lock_file(writer->path, true);
    CHECK(file != HOST_INVALID_FILE);
    host_close_file(file);
    atomic_store(&writer->finished, true);
    return 0;
}

static void check_writer_handoff(const HostChar *path)
{
    Writer writer = {.path = path, .finished = false};
    HostFile owner = host_lock_file(path, true);
    CHECK(owner != HOST_INVALID_FILE);
    CHECK(host_lock_file(path, false) == HOST_INVALID_FILE);
#ifdef _WIN32
    HANDLE thread = CreateThread(NULL, 0, waiting_writer, &writer, 0, NULL);
    CHECK(thread != NULL);
#else
    pthread_t thread;
    CHECK(!pthread_create(&thread, NULL, waiting_writer, &writer));
#endif
    // Model a slow flush followed immediately by the next update
    for (unsigned i = 0; i < 150 && !atomic_load(&writer.finished); ++i) {
#ifdef _WIN32
        Sleep(40);
#else
        usleep(40000);
#endif
        host_close_file(owner);
        owner = host_lock_file(path, true);
        CHECK(owner != HOST_INVALID_FILE);
    }
    CHECK(atomic_load(&writer.finished));
    host_close_file(owner);
#ifdef _WIN32
    CHECK(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
    CloseHandle(thread);
#else
    CHECK(!pthread_join(thread, NULL));
#endif
}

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
        CHECK(host_lock_file(path, false) == INVALID_HANDLE_VALUE);
        CHECK(host_error_code() == ERROR_SHARING_VIOLATION);
        ULONGLONG start = GetTickCount64();
        CHECK(!nabbit_settings_set(argv[2], argv[3]));
        CHECK(host_error_code() == ERROR_LOCK_VIOLATION);
        CHECK(GetTickCount64() - start >= 5000);
        CloseHandle(file);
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

        // A timeout must leave the same wait file available for the next writer
        char queue[4096];
        snprintf(queue, sizeof queue, "%s/settings.lock.wait", getenv("NABBIT_USER_DIR"));
        struct stat before, after;
        CHECK(!stat(queue, &before) && S_ISREG(before.st_mode));
        int gate = host_lock_file(queue, false);
        CHECK(gate >= 0);
        // A nonblocking caller must still be able to take the free main lock
        fd = host_lock_file(path, false);
        CHECK(fd >= 0);
        close(fd);
        close(gate);
#endif
        CHECK(nabbit_settings_set_default(argv[2], argv[3]));
        check_writer_handoff(path);
#ifndef _WIN32
        CHECK(!stat(queue, &after) && before.st_dev == after.st_dev
              && before.st_ino == after.st_ino);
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
