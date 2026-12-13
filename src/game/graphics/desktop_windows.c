#include <windows.h>

#include "desktop.h"

unsigned long desktop_process_id(void)
{
    return GetCurrentProcessId();
}
