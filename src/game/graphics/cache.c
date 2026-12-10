#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cache.h"
#include "digest.h"
#include "host_files.h"

enum { CACHE_LIMIT = 256 * 1024 * 1024, PATH_CAP = 256 };
typedef struct {
    char magic[8];
    uint32_t length, reserved;
    unsigned char digest[GAME_DIGEST_SIZE];
} Header;

static HostFile cache_lock = HOST_INVALID_FILE;
static bool initialized;

void nabbit_cache_init(void)
{
    if (initialized)
        return;
    initialized = true;
    if (!host_make_dirs(HOST_PATH("cache")))
        return;
    cache_lock = host_lock_file(HOST_PATH("cache/lock"), false);
    if (nabbit_cache_writable())
        host_make_dirs(HOST_PATH("cache/spirv"));
}

bool nabbit_cache_writable(void)
{
    return cache_lock != HOST_INVALID_FILE;
}

static bool cache_path(const char *name, HostChar path[PATH_CAP])
{
    if (!name || !*name || strlen(name) > PATH_CAP - 64 || name[0] == '/' || strstr(name, ".."))
        return false;
    for (const char *p = name; *p; ++p)
        if (!(*p >= 'a' && *p <= 'z') && !(*p >= '0' && *p <= '9') && *p != '/' && *p != '_'
            && *p != '.' && *p != '-')
            return false;
    char relative[PATH_CAP];
    snprintf(relative, sizeof relative, "cache/%s", name);
    return host_native_path(path, PATH_CAP, relative);
}

void *nabbit_cache_read(const char *name, size_t limit, size_t *size)
{
    HostChar path[PATH_CAP];
    if (!size || !cache_path(name, path))
        return NULL;
    Header header;
    unsigned char *data = NULL, hash[GAME_DIGEST_SIZE];
    uint64_t length;
    HostFile file = host_open_read(path, &length);
    if (file == HOST_INVALID_FILE)
        return NULL;
    bool ok = length >= sizeof header && length <= CACHE_LIMIT + sizeof header
              && host_read_exact(file, &header, sizeof header)
              && length == sizeof header + header.length && !memcmp(header.magic, "NBTCACH1", 8)
              && !header.reserved && header.length && header.length <= limit
              && header.length <= CACHE_LIMIT;
    if (ok) {
        data = malloc(header.length);
        ok = data && host_read_exact(file, data, header.length)
             && game_digest(data, header.length, hash) && !memcmp(hash, header.digest, sizeof hash);
    }
    host_close_file(file);
    if (!ok) {
        free(data);
        return NULL;
    }
    *size = header.length;
    return data;
}

bool nabbit_cache_write(const char *name, const void *data, size_t size)
{
    HostChar path[PATH_CAP];
    Header header = {0};
    memcpy(header.magic, "NBTCACH1", 8);
    if (!nabbit_cache_writable() || !data || !size || size > CACHE_LIMIT || !cache_path(name, path)
        || !game_digest(data, size, header.digest))
        return false;
    header.length = (uint32_t)size;
    return host_replace_file(path, &header, sizeof header, data, size);
}
