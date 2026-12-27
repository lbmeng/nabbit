#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "host_error.h"
#include "host_files.h"

enum { LOCK_TIMEOUT_MS = HOST_LOCK_TIMEOUT_SECONDS * 1000 };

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

static HANDLE open_lock(const wchar_t *path)
{
    return CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
}

HANDLE host_lock_file(const wchar_t *path, bool wait)
{
    if (!wait)
        return open_lock(path);

    // Only one waiting writer should compete with the current owner for the next open
    uint64_t id = UINT64_C(14695981039346656037);
    for (const wchar_t *p = path; *p; ++p)
        id = (id ^ *p) * UINT64_C(1099511628211);
    wchar_t name[64];
    swprintf(name, 64, L"Local\\NabbitWriter-%016llx", (unsigned long long)id);
    HANDLE queue = CreateMutexW(NULL, FALSE, name);
    if (!queue)
        return INVALID_HANDLE_VALUE;

    ULONGLONG deadline = GetTickCount64() + LOCK_TIMEOUT_MS;
    HANDLE file = INVALID_HANDLE_VALUE;
    DWORD status = WaitForSingleObject(queue, LOCK_TIMEOUT_MS);
    DWORD error = ERROR_LOCK_VIOLATION;
    if (status == WAIT_OBJECT_0 || status == WAIT_ABANDONED) {
        // The exclusive file handle remains the lock across versions and path aliases
        while (GetTickCount64() < deadline) {
            file = open_lock(path);
            if (file != INVALID_HANDLE_VALUE)
                break;
            DWORD cause = GetLastError();
            if (cause != ERROR_SHARING_VIOLATION) {
                error = cause;
                break;
            }
            Sleep(HOST_LOCK_POLL_MS);
        }
        ReleaseMutex(queue);
    } else if (status == WAIT_FAILED) {
        error = GetLastError();
    }
    CloseHandle(queue);
    if (file == INVALID_HANDLE_VALUE)
        SetLastError(error);
    return file;
}

bool host_child_path(wchar_t *out, size_t capacity, const wchar_t *parent, const wchar_t *name)
{
    if (wcslen(parent) + wcslen(name) + 2 > capacity)
        return host_failure(ERROR_FILENAME_EXCED_RANGE);
    return swprintf(out, capacity, L"%ls\\%ls", parent, name) >= 0;
}

HANDLE host_open_read(const wchar_t *path, uint64_t *size)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return file;
    LARGE_INTEGER length;
    if (!GetFileSizeEx(file, &length)) {
        DWORD error = GetLastError();
        CloseHandle(file);
        SetLastError(error);
        return INVALID_HANDLE_VALUE;
    }
    *size = (uint64_t)length.QuadPart;
    return file;
}

bool host_file_missing(void)
{
    DWORD error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool host_read_exact(HANDLE file, void *data, size_t size)
{
    DWORD count;
    if (size > MAXDWORD)
        return host_failure(HOST_TOO_LARGE);
    if (!ReadFile(file, data, (DWORD)size, &count, NULL))
        return false;
    return count == size || host_failure(ERROR_READ_FAULT);
}

static bool write_exact(HANDLE file, const void *data, size_t size)
{
    DWORD written;
    if (size > MAXDWORD)
        return host_failure(HOST_TOO_LARGE);
    if (!WriteFile(file, data, (DWORD)size, &written, NULL))
        return false;
    return written == size || host_failure(ERROR_WRITE_FAULT);
}

bool host_replace_file(const wchar_t *path, const void *header, size_t prefix, const void *data,
                       size_t size)
{
    static LONG sequence;
    wchar_t temporary[HOST_PATH_CAP + 64];
    if (wcslen(path) >= HOST_PATH_CAP)
        return host_failure(ERROR_FILENAME_EXCED_RANGE);
    swprintf(temporary, HOST_PATH_CAP + 64, L"%ls.%lu.%llu.%lu.tmp", path, GetCurrentProcessId(),
             (unsigned long long)GetTickCount64(), (unsigned long)InterlockedIncrement(&sequence));
    HANDLE file =
        CreateFileW(temporary, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    bool ok = (!prefix || write_exact(file, header, prefix)) && write_exact(file, data, size)
              && FlushFileBuffers(file);
    DWORD error = ok ? ERROR_SUCCESS : GetLastError();
    if (!CloseHandle(file) && !error)
        error = GetLastError();
    if (!error) {
        // An open reader can block replacement even with FILE_SHARE_DELETE
        for (unsigned attempt = 0;; ++attempt) {
            if (MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                return true;
            error = GetLastError();
            if ((error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION) || attempt == 20)
                break;
            Sleep(10);
        }
    }
    DeleteFileW(temporary);
    return host_failure(error);
}

bool host_native_path(wchar_t *out, size_t capacity, const char *path)
{
    if (!capacity || capacity > INT_MAX)
        return host_failure(HOST_SMALL);
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, out, (int)capacity) > 0;
}

bool host_create_subdirectory(const char *name, char *path, size_t capacity)
{
    wchar_t wide[HOST_PATH_CAP];
    size_t suffix = *name ? strlen(name) + 1 : 0;
    if (suffix >= HOST_PATH_CAP)
        return host_failure(ERROR_FILENAME_EXCED_RANGE);
    if (!host_user_root(wide, HOST_PATH_CAP - suffix))
        return false;
    size_t used = wcslen(wide);
    if (*name)
        wide[used++] = L'\\';
    while (*name)
        wide[used++] = (unsigned char)*name++;
    wide[used] = 0;
    int required = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (!required || (size_t)required > capacity)
        return host_failure(HOST_SMALL);
    if (!host_make_dirs(wide))
        return false;
    return WideCharToMultiByte(CP_UTF8, 0, wide, -1, path, (int)capacity, NULL, NULL) != 0;
}
