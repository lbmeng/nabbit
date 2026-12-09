#pragma once

#include <stdbool.h>

#include <windows.h>
static inline bool host_utf8(const char *text)
{
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0) != 0;
}
