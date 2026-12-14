#include <windows.h>
#include <string.h>
#include <wchar.h>

#include "ipc.h"
#include "active_profile.h"
#include "save_storage.h"
#include "host_files.h"

static wchar_t root[HOST_PATH_CAP], working[HOST_PATH_CAP];
static uint64_t generation, staging;

static void join(wchar_t out[HOST_PATH_CAP], const wchar_t *parent, const wchar_t *name)
{
    if (swprintf(out, HOST_PATH_CAP, L"%ls\\%ls", parent, name) < 0)
        FATAL("save path is too long\n");
}

uint32_t save_error(void)
{
    switch (GetLastError()) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        return FS_ERROR(1);
    case ERROR_FILE_EXISTS:
    case ERROR_ALREADY_EXISTS:
        return FS_ERROR(2);
    case ERROR_DIR_NOT_EMPTY:
        return FS_ERROR(8);
    case ERROR_DISK_FULL:
        return FS_ERROR(30);
    default:
        return FS_ERROR(6001);
    }
}

static bool plain_path(const wchar_t *path)
{
    wchar_t part[HOST_PATH_CAP];
    size_t length = wcslen(path);
    if (length < 3 || length >= HOST_PATH_CAP || path[1] != L':')
        return false;
    memcpy(part, path, (length + 1) * sizeof *part);
    for (size_t i = 3; i <= length; ++i) {
        if (part[i] && part[i] != L'\\')
            continue;
        wchar_t saved = part[i];
        part[i] = 0;
        DWORD flags = GetFileAttributesW(part);
        part[i] = saved;
        if (flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_REPARSE_POINT))
            return false;
    }
    return true;
}

static void make_tree(const wchar_t *path)
{
    if (!plain_path(path))
        FATAL("save directory traverses a reparse point\n");
    wchar_t part[HOST_PATH_CAP];
    wcscpy(part, path);
    for (size_t i = 3, length = wcslen(part); i <= length; ++i) {
        if (part[i] && part[i] != L'\\')
            continue;
        wchar_t saved = part[i];
        part[i] = 0;
        if (!CreateDirectoryW(part, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
            FATAL("cannot create save directory (%lu)\n", GetLastError());
        part[i] = saved;
    }
}

bool save_path(const char *name, SavePath out)
{
    wchar_t relative[SAVE_PATH_CAP];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name, -1, relative, SAVE_PATH_CAP))
        return false;
    for (wchar_t *p = relative; *p; ++p)
        if (*p == L'/')
            *p = L'\\';
    if (*relative)
        join(out, working, relative);
    else
        wcscpy(out, working);
    return plain_path(out);
}

static bool copy_tree(const wchar_t *source, const wchar_t *destination, unsigned depth,
                      unsigned *files)
{
    if (depth > SAVE_DEPTH_LIMIT || !plain_path(source) || !plain_path(destination))
        return false;
    wchar_t pattern[HOST_PATH_CAP];
    join(pattern, source, L"*");
    WIN32_FIND_DATAW info;
    HANDLE find = FindFirstFileW(pattern, &info);
    if (find == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    bool ok = true;
    do {
        if (!wcscmp(info.cFileName, L".") || !wcscmp(info.cFileName, L".."))
            continue;
        if (++*files > SAVE_ENTRY_LIMIT || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            ok = false;
            break;
        }
        wchar_t from[HOST_PATH_CAP], to[HOST_PATH_CAP];
        join(from, source, info.cFileName);
        join(to, destination, info.cFileName);
        if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!CreateDirectoryW(to, NULL) || !copy_tree(from, to, depth + 1, files)) {
                ok = false;
                break;
            }
        } else if (info.nFileSizeHigh || info.nFileSizeLow > SAVE_LIMIT
                   || !CopyFileW(from, to, TRUE)) {
            ok = false;
            break;
        } else {
            HANDLE file = CreateFileW(to, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
            if (file == INVALID_HANDLE_VALUE) {
                ok = false;
                break;
            }
            ok = FlushFileBuffers(file);
            CloseHandle(file);
            if (!ok)
                break;
        }
    } while (FindNextFileW(find, &info));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES)
        ok = false;
    FindClose(find);
    return ok;
}

static void new_working(const wchar_t *committed)
{
    wchar_t name[96];
    swprintf(name, 96, L"pending-%lu-%016llx-%llu", GetCurrentProcessId(),
             (unsigned long long)plat_now_ns(), (unsigned long long)staging++);
    join(working, root, name);
    if (!CreateDirectoryW(working, NULL))
        FATAL("cannot create save transaction\n");
    unsigned files = 0;
    if (committed && !copy_tree(committed, working, 0, &files))
        FATAL("cannot load committed save generation\n");
}

void save_initialize(void)
{
    if (*root)
        return;
    wchar_t base[HOST_PATH_CAP];
    if (!host_user_root(base, HOST_PATH_CAP))
        FATAL("cannot resolve user directory\n");
    if (swprintf(root, HOST_PATH_CAP, L"%ls\\" SAVE_DIRECTORY L"\\" SAVE_TITLE L"\\%hs", base,
                 nabbit_user_hex)
        < 0)
        FATAL("save path is too long\n");
    make_tree(root);
    wchar_t path[HOST_PATH_CAP];
    join(path, root, HOST_PATH(SAVE_LOCK_FILE));
    HANDLE lock = host_lock_file(path, false);
    if (lock == INVALID_HANDLE_VALUE)
        FATAL("save directory is already in use or unavailable\n");
    join(path, root, HOST_PATH(SAVE_CURRENT_FILE));
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    wchar_t committed[HOST_PATH_CAP];
    bool exists = file != INVALID_HANDLE_VALUE;
    if (exists) {
        char name[SAVE_GENERATION_CAP];
        generation = save_read_generation(file, name);
        wchar_t wide[SAVE_GENERATION_CAP];
        MultiByteToWideChar(CP_UTF8, 0, name, -1, wide, SAVE_GENERATION_CAP);
        join(committed, root, wide);
        CloseHandle(file);
    } else if (GetLastError() != ERROR_FILE_NOT_FOUND)
        FATAL("cannot read committed save pointer\n");
    new_working(exists ? committed : NULL);
    LOG("[save] opened local transactional storage\n");
}

uint32_t save_publish(void)
{
    wchar_t name[SAVE_GENERATION_CAP], committed[HOST_PATH_CAP], pointer[HOST_PATH_CAP],
        temporary[HOST_PATH_CAP];
    do {
        swprintf(name, SAVE_GENERATION_CAP, HOST_PATH(SAVE_GENERATION_FORMAT),
                 (unsigned long long)++generation);
        join(committed, root, name);
    } while (GetFileAttributesW(committed) != INVALID_FILE_ATTRIBUTES);
    if (!MoveFileExW(working, committed, MOVEFILE_WRITE_THROUGH))
        return save_error();
    join(pointer, root, HOST_PATH(SAVE_CURRENT_FILE));
    join(temporary, root, HOST_PATH(SAVE_CURRENT_FILE) L".pending");
    HANDLE file = CreateFileW(temporary, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                              FILE_FLAG_WRITE_THROUGH, NULL);
    if (file == INVALID_HANDLE_VALUE)
        FATAL("cannot publish save transaction\n");
    char value[SAVE_GENERATION_CAP];
    snprintf(value, sizeof value, SAVE_GENERATION_FORMAT, (unsigned long long)generation);
    DWORD written;
    bool ok = WriteFile(file, value, SAVE_GENERATION_LENGTH, &written, NULL)
              && written == SAVE_GENERATION_LENGTH && FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok || !MoveFileExW(temporary, pointer, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        FATAL("cannot commit save transaction; previous generation retained\n");
    new_working(committed);
    LOG("[save] committed generation %llu\n", (unsigned long long)generation);
    return 0;
}

bool save_create(const SavePath path, uint64_t size)
{
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    bool ok = save_resize(file, size) && save_flush(file);
    DWORD error = GetLastError();
    CloseHandle(file);
    if (!ok)
        SetLastError(error);
    return ok;
}

bool save_remove(const SavePath path, bool directory)
{
    if (!wcscmp(path, working)) {
        SetLastError(ERROR_ACCESS_DENIED);
        return false;
    }
    return directory ? RemoveDirectoryW(path) : DeleteFileW(path);
}

bool save_mkdir(const SavePath path)
{
    return CreateDirectoryW(path, NULL);
}

bool save_rename(const SavePath source, const SavePath destination)
{
    if (!wcscmp(source, working)) {
        SetLastError(ERROR_ACCESS_DENIED);
        return false;
    }
    return MoveFileExW(source, destination, MOVEFILE_WRITE_THROUGH);
}

bool save_type(const SavePath path, uint32_t *type)
{
    DWORD attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return false;
    *type = (attributes & FILE_ATTRIBUTE_DIRECTORY) ? 0 : 1;
    return true;
}

bool save_open(const SavePath path, uint32_t mode, SaveHandle *handle)
{
    DWORD access = ((mode & 1) ? GENERIC_READ : 0) | ((mode & 2) ? GENERIC_WRITE : 0);
    *handle = CreateFileW(path, access, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                          FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    return *handle != INVALID_HANDLE_VALUE;
}

void save_close(SaveHandle handle)
{
    CloseHandle(handle);
}
bool save_flush(SaveHandle handle)
{
    return FlushFileBuffers(handle);
}

bool save_resize(SaveHandle handle, uint64_t size)
{
    LARGE_INTEGER position = {.QuadPart = (LONGLONG)size};
    return SetFilePointerEx(handle, position, NULL, FILE_BEGIN) && SetEndOfFile(handle);
}

bool save_size(SaveHandle handle, uint64_t *size)
{
    LARGE_INTEGER length;
    if (!GetFileSizeEx(handle, &length))
        return false;
    *size = length.QuadPart;
    return true;
}

bool save_transfer(SaveHandle handle, bool write, uint64_t offset, void *buffer, uint32_t size,
                   uint32_t *transferred)
{
    LARGE_INTEGER position = {.QuadPart = (LONGLONG)offset};
    DWORD count = 0;
    if (!SetFilePointerEx(handle, position, NULL, FILE_BEGIN))
        return false;
    bool ok = write ? WriteFile(handle, buffer, size, &count, NULL)
                    : ReadFile(handle, buffer, size, &count, NULL);
    *transferred = count;
    return ok;
}
