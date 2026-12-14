#include <windows.h>
#include <stdio.h>

#include "desktop.h"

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
