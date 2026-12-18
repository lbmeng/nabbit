#pragma once

#include <stdbool.h>

#ifdef _WIN32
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
#else
#include <errno.h>
#define HOST_MISSING ENODATA
#define HOST_INVALID EINVAL
#define HOST_SMALL ERANGE
#define HOST_RETRY EAGAIN
#define HOST_SCHEMA EPROTONOSUPPORT
#define HOST_FORMAT EBADMSG
#define HOST_TOO_LARGE EFBIG
#define HOST_NO_MEMORY ENOMEM
#define HOST_BAD_DATA EILSEQ
#define HOST_FULL ENOSPC
#define HOST_IO EIO
static inline unsigned long host_error_code(void)
{
    return errno;
}
static inline bool host_failure(unsigned long code)
{
    errno = (int)code;
    return false;
}
#endif
