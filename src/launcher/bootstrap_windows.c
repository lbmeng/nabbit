#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "launcher_locale.h"

enum { PATH_CAP = 32768 };

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
    (void)instance;
    (void)previous;
    (void)command;
    (void)show;
    bool chinese = launcher_uses_chinese();
    const wchar_t *title = chinese ? L"Nabbit 启动器" : L"Nabbit Launcher";
    wchar_t *root = calloc(PATH_CAP, sizeof *root);
    wchar_t *python = calloc(PATH_CAP, sizeof *python);
    wchar_t *script = calloc(PATH_CAP, sizeof *script);
    wchar_t *arguments = calloc(PATH_CAP * 2, sizeof *arguments);
    if (!root || !python || !script || !arguments)
        return 1;
    DWORD length = GetModuleFileNameW(NULL, root, PATH_CAP);
    wchar_t *separator = wcsrchr(root, L'\\');
    if (!length || length >= PATH_CAP - 96 || !separator)
        return 1;
    *separator = 0;
    swprintf(python, PATH_CAP, L"%ls\\runtime\\python\\pythonw.exe", root);
    swprintf(script, PATH_CAP, L"%ls\\source\\tools\\launcher.py", root);
    if (GetFileAttributesW(python) == INVALID_FILE_ATTRIBUTES
        || GetFileAttributesW(script) == INVALID_FILE_ATTRIBUTES) {
        const wchar_t *message =
            chinese
                ? L"启动器文件不完整。请重新解压完整的软件包再试。"
                : L"The launcher package is incomplete. Extract the complete package and try again.";
        MessageBoxW(NULL, message, title, MB_OK | MB_ICONERROR);
        return 1;
    }
    swprintf(arguments, PATH_CAP * 2, L"\"%ls\" -I -B \"%ls\"", python, script);
    STARTUPINFOW startup = {.cb = sizeof startup};
    PROCESS_INFORMATION process = {0};
    if (!CreateProcessW(python, arguments, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, root,
                        &startup, &process)) {
        wchar_t error[256];
        swprintf(error, 256,
                 chinese ? L"无法启动启动器。Windows 错误代码：%lu"
                         : L"Cannot start the launcher. Windows error: %lu",
                 GetLastError());
        MessageBoxW(NULL, error, title, MB_OK | MB_ICONERROR);
        return 1;
    }
    free(root);
    free(python);
    free(script);
    free(arguments);
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD result = 1;
    GetExitCodeProcess(process.hProcess, &result);
    CloseHandle(process.hProcess);
    return (int)result;
}
