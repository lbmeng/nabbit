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

static bool make_directory(wchar_t *path)
{
    if (CreateDirectoryW(path, NULL))
        return true;
    DWORD error = host_error_code();
    if (error == ERROR_ALREADY_EXISTS) {
        DWORD attributes = GetFileAttributesW(path);
        if (attributes == INVALID_FILE_ATTRIBUTES)
            return false;
        return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 || host_failure(ERROR_DIRECTORY);
    }
    if (error != ERROR_PATH_NOT_FOUND)
        return false;
    wchar_t *separator = wcsrchr(path, L'\\');
    if (!separator || separator <= path + 2)
        return host_failure(error);
    *separator = 0;
    bool ok = make_directory(path);
    *separator = L'\\';
    if (!ok)
        return false;
    if (CreateDirectoryW(path, NULL))
        return true;
    if (host_error_code() != ERROR_ALREADY_EXISTS)
        return false;
    DWORD attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return false;
    return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 || host_failure(ERROR_DIRECTORY);
}

bool host_make_dirs(const wchar_t *path)
{
    wchar_t copy[HOST_PATH_CAP];
    if (wcslen(path) >= HOST_PATH_CAP)
        return host_failure(ERROR_FILENAME_EXCED_RANGE);
    wcscpy(copy, path);
    return make_directory(copy);
}

void host_close_file(HANDLE file)
{
    CloseHandle(file);
}

HANDLE host_lock_file(const wchar_t *path)
{
    return CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
}
