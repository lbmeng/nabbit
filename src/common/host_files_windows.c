#include <limits.h>
#include <stdio.h>
#include <wchar.h>

#include "host_error.h"
#include "host_files.h"

bool host_user_root(wchar_t *path, size_t capacity)
{
    wchar_t base[HOST_PATH_CAP];
    DWORD length = GetEnvironmentVariableW(HOST_USER_DIR_ENV, base, HOST_PATH_CAP);
    if (length >= HOST_PATH_CAP)
        return host_failure(ERROR_FILENAME_EXCED_RANGE);
    if (!length) {
        static const wchar_t suffix[] = L"\\" HOST_APP_DIR;
        length = GetEnvironmentVariableW(L"LOCALAPPDATA", base, HOST_PATH_CAP);
        if (!length)
            return host_failure(ERROR_PATH_NOT_FOUND);
        if (length > HOST_PATH_CAP - sizeof suffix / sizeof *suffix)
            return host_failure(ERROR_FILENAME_EXCED_RANGE);
        wcscat(base, suffix);
    }
    length = GetFullPathNameW(base, (DWORD)capacity, path, NULL);
    if (!length)
        return false;
    if (length >= capacity)
        return host_failure(ERROR_FILENAME_EXCED_RANGE);
    for (wchar_t *p = path; *p; ++p)
        if (*p == L'/')
            *p = L'\\';
    return true;
}

HANDLE host_lock_file(const wchar_t *path)
{
    return CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
}
