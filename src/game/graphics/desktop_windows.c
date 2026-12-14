#include <windows.h>
#include <shellapi.h>
#include <stdio.h>

#include "desktop.h"
#include "host_files.h"

bool desktop_device_font(unsigned index, char *path, size_t capacity, unsigned *face)
{
    if (index != 0)
        return false;
    const char *root = SDL_getenv("WINDIR");
    int length = snprintf(path, capacity, "%s/Fonts/msyh.ttc", root ? root : "C:/Windows");
    *face = 0;
    return length >= 0 && (size_t)length < capacity;
}

unsigned long desktop_process_id(void)
{
    return GetCurrentProcessId();
}

void desktop_open_user_folder(SDL_Window *window, const char *name)
{
    char path[HOST_UTF8_PATH_CAP];
    HWND owner = SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                        SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    wchar_t wide[HOST_PATH_CAP];
    if (nabbit_user_subdirectory(name, path, sizeof path)
        && host_native_path(wide, SDL_arraysize(wide), path)) {
        if ((INT_PTR)ShellExecuteW(owner, L"open", wide, NULL, NULL, SW_SHOWNORMAL) > 32)
            return;
    }
    fprintf(stderr, "[window] cannot open user folder (Windows error %lu)\n", GetLastError());
}
