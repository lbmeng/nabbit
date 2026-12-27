#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#include <windows.h>
typedef wchar_t HostChar;
typedef HANDLE HostFile;
#define HOST_INVALID_FILE INVALID_HANDLE_VALUE
#define HOST_WIDEN(text) L##text
#define HOST_PATH(text) HOST_WIDEN(text)
#else
typedef char HostChar;
typedef int HostFile;
#define HOST_INVALID_FILE (-1)
#define HOST_PATH(text) text
#endif

#define HOST_APP_DIR HOST_PATH("Nabbit")
#define HOST_USER_DIR_ENV HOST_PATH("NABBIT_USER_DIR")
enum { HOST_PATH_CAP = 2048, HOST_UTF8_PATH_CAP = 4 * HOST_PATH_CAP };

#define HOST_LOG_DIR "logs"
#define HOST_LOG_FILE "nabbit.log"
#define HOST_LOG_LOCK "nabbit.lock"
enum { HOST_LOG_COUNT = 5, HOST_LOG_SUFFIX_CAP = 32 };

#define HOST_SCREENSHOT_DIR "screenshots"

bool host_user_root(HostChar *path, size_t capacity);
bool host_make_dirs(const HostChar *path);

// Waiting writers share one deadline across admission and file acquisition
enum { HOST_LOCK_TIMEOUT_SECONDS = 5, HOST_LOCK_POLL_MS = 1 };
HostFile host_lock_file(const HostChar *path, bool wait);
void host_close_file(HostFile file);

bool host_child_path(HostChar *out, size_t capacity, const HostChar *parent, const HostChar *name);
HostFile host_open_read(const HostChar *path, uint64_t *size);
bool host_file_missing(void);
bool host_read_exact(HostFile file, void *data, size_t size);
bool host_replace_file(const HostChar *path, const void *header, size_t prefix, const void *data,
                       size_t size);

bool host_native_path(HostChar *out, size_t capacity, const char *path);

// The platform implementation receives a validated leaf name
bool host_create_subdirectory(const char *name, char *path, size_t capacity);

// Resolve and create one named subdirectory under the shared user root
bool nabbit_user_subdirectory(const char *name, char *path, size_t capacity);
