#pragma once

#include <string.h>

#include <windows.h>
enum { HOST_LOCALE_CAP = LOCALE_NAME_MAX_LENGTH };

static inline const char *host_ui_locale(char buffer[HOST_LOCALE_CAP])
{
    wchar_t names[1024] = {0};
    ULONG count = 0, length = sizeof names / sizeof *names;
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names, &length) || !*names)
        LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), names,
                         LOCALE_NAME_MAX_LENGTH, 0);
    if (!WideCharToMultiByte(CP_UTF8, 0, names, -1, buffer, HOST_LOCALE_CAP, NULL, NULL))
        strcpy(buffer, "en-US");
    return buffer;
}
