#pragma once

#include <stdbool.h>

#ifdef _WIN32
#include <windows.h>
static inline bool host_utf8(const char *text)
{
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0) != 0;
}
#else
// Validate independently of the process locale (which may be "C")
static inline bool host_utf8(const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        unsigned lead = *p++;
        if (lead < 0x80)
            continue;
        if (lead < 0xc2 || lead > 0xf4)
            return false;
        if ((lead == 0xe0 && *p < 0xa0) || (lead == 0xed && *p >= 0xa0)
            || (lead == 0xf0 && *p < 0x90) || (lead == 0xf4 && *p >= 0x90))
            return false;
        unsigned count = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
        while (count--)
            if ((*p++ & 0xc0) != 0x80)
                return false;
    }
    return true;
}
#endif
