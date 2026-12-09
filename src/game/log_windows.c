#include <windows.h>
#include <io.h>
#include <stdio.h>

#include "log.h"
#include "host_files.h"

static bool append(wchar_t path[HOST_PATH_CAP], const wchar_t *suffix)
{
    if (wcslen(path) + wcslen(suffix) >= HOST_PATH_CAP) {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return false;
    }
    wcscat(path, suffix);
    return true;
}

static void log_path(wchar_t out[HOST_PATH_CAP], const wchar_t *directory, unsigned age)
{
    if (age)
        swprintf(out, HOST_PATH_CAP, L"%ls\\" HOST_LOG_FILE L".%u", directory, age);
    else
        swprintf(out, HOST_PATH_CAP, L"%ls\\" HOST_LOG_FILE, directory);
}

bool nabbit_log_init(wchar_t error[NABBIT_LOG_ERROR_CAP])
{
    wchar_t directory[HOST_PATH_CAP] = {0};
    wchar_t path[HOST_PATH_CAP] = {0}, previous[HOST_PATH_CAP];
    const wchar_t *operation = L"resolve the log directory";
    HANDLE lock = INVALID_HANDLE_VALUE;
    DWORD code = ERROR_SUCCESS;
    if (!host_user_root(directory, HOST_PATH_CAP))
        goto win_error;
    if (!append(directory, L"\\" HOST_LOG_DIR))
        goto win_error;
    // Reserve room for every numbered log and the process lock
    if (wcslen(directory) + HOST_LOG_SUFFIX_CAP >= HOST_PATH_CAP) {
        code = ERROR_FILENAME_EXCED_RANGE;
        goto fail;
    }
    operation = L"create the log directory";
    if (!host_make_dirs(directory))
        goto win_error;
    operation = L"lock the log directory (another instance may be running)";
    swprintf(path, HOST_PATH_CAP, L"%ls\\" HOST_LOG_LOCK, directory);
    lock = host_lock_file(path, false);
    if (lock == INVALID_HANDLE_VALUE)
        goto win_error;
    operation = L"rotate the previous run logs";
    log_path(path, directory, HOST_LOG_COUNT - 1);
    if (!DeleteFileW(path) && GetLastError() != ERROR_FILE_NOT_FOUND)
        goto win_error;
    for (unsigned age = HOST_LOG_COUNT - 1; age; --age) {
        log_path(path, directory, age);
        log_path(previous, directory, age - 1);
        if (!MoveFileExW(previous, path, MOVEFILE_REPLACE_EXISTING)
            && GetLastError() != ERROR_FILE_NOT_FOUND)
            goto win_error;
    }
    operation = L"open the current run log";
    log_path(path, directory, 0);
    // Reopen both streams because a GUI process may start with CRT descriptor -2
    if (!_wfreopen(path, L"w", stderr) || !_wfreopen(L"NUL", L"w", stdout)
        || _dup2(_fileno(stderr), _fileno(stdout)) != 0) {
        code = ERROR_OPEN_FAILED;
        goto fail;
    }
    // Share one file position and flush each write, including crash diagnostics
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(_fileno(stderr)))
        || !SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(_fileno(stdout))))
        goto win_error;
    SYSTEMTIME now;
    GetLocalTime(&now);
    fprintf(stderr, "[log] Nabbit started %04u-%02u-%02u %02u:%02u:%02u.%03u (pid %lu)\n",
            now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds,
            GetCurrentProcessId());
    // The OS releases the lock at process exit, after all log writers are gone
    return true;

win_error:
    code = GetLastError();
fail:
    if (lock != INVALID_HANDLE_VALUE)
        CloseHandle(lock);
    swprintf(error, NABBIT_LOG_ERROR_CAP, L"Cannot %ls.\nPath: %.700ls\nWindows error: %lu",
             operation, *path ? path : directory, code);
    return false;
}
