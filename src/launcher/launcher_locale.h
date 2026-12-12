#pragma once

#include <stdbool.h>

#include "host_locale.h"

// The bootstrap can fail before it reaches the Python message catalogs
static inline bool launcher_uses_chinese(void)
{
    char buffer[HOST_LOCALE_CAP];
    const char *name = host_ui_locale(buffer);
    return (name[0] == 'z' || name[0] == 'Z') && (name[1] == 'h' || name[1] == 'H')
           && (!name[2] || strchr("-_.@", name[2]));
}
