#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <windows.h>
typedef wchar_t HostChar;
typedef HANDLE HostFile;
#define HOST_INVALID_FILE INVALID_HANDLE_VALUE
#define HOST_WIDEN(text) L##text
#define HOST_PATH(text) HOST_WIDEN(text)

#define HOST_APP_DIR HOST_PATH("Nabbit")
#define HOST_USER_DIR_ENV HOST_PATH("NABBIT_USER_DIR")
enum { HOST_PATH_CAP = 2048, HOST_UTF8_PATH_CAP = 4 * HOST_PATH_CAP };

bool host_user_root(HostChar *path, size_t capacity);
HostFile host_lock_file(const HostChar *path);
