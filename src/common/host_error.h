#pragma once

#include <stdbool.h>

#include <windows.h>
#define HOST_MISSING ERROR_NOT_FOUND
#define HOST_INVALID ERROR_INVALID_PARAMETER
#define HOST_SMALL ERROR_INSUFFICIENT_BUFFER
#define HOST_RETRY ERROR_RETRY
#define HOST_SCHEMA ERROR_REVISION_MISMATCH
#define HOST_FORMAT ERROR_BAD_FORMAT
#define HOST_TOO_LARGE ERROR_FILE_TOO_LARGE
#define HOST_NO_MEMORY ERROR_NOT_ENOUGH_MEMORY
#define HOST_BAD_DATA ERROR_INVALID_DATA
#define HOST_FULL ERROR_TOO_MANY_NAMES
#define HOST_IO ERROR_GEN_FAILURE
static inline unsigned long host_error_code(void)
{
    return GetLastError();
}
static inline bool host_failure(unsigned long code)
{
    SetLastError(code);
    return false;
}
