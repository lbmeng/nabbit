#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "host_error.h"
#include "host_files.h"

bool host_user_root(char *path, size_t capacity)
{
    const char *base = getenv(HOST_USER_DIR_ENV), *suffix = "";
    char cwd[PATH_MAX] = "";
    if (!base || !*base) {
        base = getenv("XDG_DATA_HOME");
        suffix = "/" HOST_APP_DIR;
        if (!base || *base != '/') {
            base = getenv("HOME");
            if (!base || *base != '/') {
                errno = ENOENT;
                return false;
            }
            suffix = "/.local/share/" HOST_APP_DIR;
        }
    } else if (*base != '/' && !getcwd(cwd, sizeof cwd))
        return false;
    int n = snprintf(path, capacity, "%s%s%s%s", cwd, *cwd ? "/" : "", base, suffix);
    if (n < 0 || (size_t)n >= capacity) {
        errno = ENAMETOOLONG;
        return false;
    }
    while (n > 1 && path[n - 1] == '/')
        path[--n] = 0;
    return true;
}

bool host_make_dirs(const char *path)
{
    char part[PATH_MAX];
    if (!*path || strlen(path) >= sizeof part) {
        errno = ENAMETOOLONG;
        return false;
    }
    strcpy(part, path);
    for (char *p = part + 1;; ++p) {
        if (*p && *p != '/')
            continue;
        char ch = *p;
        *p = 0;
        if (mkdir(part, 0700)) {
            struct stat st;
            if (errno != EEXIST || stat(part, &st))
                return false;
            if (!S_ISDIR(st.st_mode)) {
                errno = ENOTDIR;
                return false;
            }
        }
        if (!ch)
            return true;
        *p = ch;
    }
}

static bool lock_exclusive(int fd, bool wait)
{
    struct timespec deadline;
    if (wait) {
        if (clock_gettime(CLOCK_MONOTONIC, &deadline))
            return false;
        deadline.tv_sec += 5;
    }
    while (flock(fd, LOCK_EX | LOCK_NB)) {
        if (errno == EINTR)
            continue;
        if (!wait || errno != EWOULDBLOCK)
            return false;
        usleep(10000);
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now))
            return false;
        if (now.tv_sec > deadline.tv_sec
            || (now.tv_sec == deadline.tv_sec && now.tv_nsec >= deadline.tv_nsec)) {
            errno = EWOULDBLOCK;
            return false;
        }
    }
    return true;
}

int host_lock_file(const char *path, bool wait)
{
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0 || lock_exclusive(fd, wait))
        return fd;
    int error = errno;
    close(fd);
    errno = error;
    return -1;
}

static bool write_all(int fd, const void *data, size_t size)
{
    const char *p = data;
    while (size) {
        ssize_t n = write(fd, p, size);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        p += n;
        size -= n;
    }
    return true;
}

bool host_replace_file(const char *path, const void *header, size_t prefix, const void *data,
                       size_t size)
{
    char temporary[PATH_MAX];
    int n = snprintf(temporary, sizeof temporary, "%s.XXXXXX.tmp", path);
    if (n < 0 || (size_t)n >= sizeof temporary) {
        errno = ENAMETOOLONG;
        return false;
    }
    int fd = mkostemps(temporary, 4, O_CLOEXEC);
    if (fd < 0)
        return false;
    bool ok = write_all(fd, header, prefix) && write_all(fd, data, size) && !fsync(fd);
    if (close(fd))
        ok = false;
    if (ok && !rename(temporary, path))
        return true;
    int error = errno;
    unlink(temporary);
    errno = error;
    return false;
}

void host_close_file(int file)
{
    close(file);
}

bool host_child_path(char *out, size_t capacity, const char *parent, const char *name)
{
    int n = snprintf(out, capacity, "%s/%s", parent, name);
    if (n < 0 || (size_t)n >= capacity) {
        errno = ENAMETOOLONG;
        return false;
    }
    return true;
}

int host_open_read(const char *path, uint64_t *size)
{
    int file = open(path, O_RDONLY | O_CLOEXEC);
    if (file < 0)
        return -1;
    struct stat st;
    int error = 0;
    if (fstat(file, &st))
        error = errno;
    else if (!S_ISREG(st.st_mode))
        error = EINVAL;
    if (error) {
        close(file);
        errno = error;
        return -1;
    }
    *size = (uint64_t)st.st_size;
    return file;
}

bool host_file_missing(void)
{
    return errno == ENOENT;
}

bool host_read_exact(int file, void *data, size_t size)
{
    char *p = data;
    while (size) {
        ssize_t n = read(file, p, size);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            return false;
        if (!n) {
            errno = EIO;
            return false;
        }
        p += n;
        size -= n;
    }
    return true;
}

bool host_native_path(char *out, size_t capacity, const char *path)
{
    size_t length = strlen(path);
    if (length >= capacity)
        return host_failure(HOST_SMALL);
    memcpy(out, path, length + 1);
    return true;
}

bool host_create_subdirectory(const char *name, char *path, size_t capacity)
{
    char base[HOST_PATH_CAP], full[HOST_PATH_CAP];
    if (!host_user_root(base, sizeof base))
        return false;
    int n = snprintf(full, sizeof full, "%s%s%s", base, *name ? "/" : "", name);
    if (n < 0 || (size_t)n >= sizeof full || (size_t)n >= capacity)
        return host_failure(HOST_SMALL);
    if (!host_make_dirs(full))
        return false;
    memcpy(path, full, n + 1);
    return true;
}
