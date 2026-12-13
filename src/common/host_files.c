#include <limits.h>
#include <string.h>

#include "host_error.h"
#include "host_files.h"

bool nabbit_user_subdirectory(const char *name, char *path, size_t capacity)
{
    if (!name || !path || !capacity || capacity > INT_MAX || strlen(name) > 40)
        return host_failure(HOST_INVALID);
    for (const char *p = name; *p; ++p)
        if (!(*p >= 'a' && *p <= 'z') && *p != '_' && *p != '-')
            return host_failure(HOST_INVALID);
    return host_create_subdirectory(name, path, capacity);
}
