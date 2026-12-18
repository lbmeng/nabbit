#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host_text.h"
#include "host_files.h"
#include "active_profile.h"
#include "rt.h"
#include "save_storage.h"

enum { DIR_FLAGS = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC };
static int root = -1, working = -1;
static char pending[96];
static uint64_t generation, staging;

uint32_t save_error(void)
{
    switch (errno) {
    case ENOENT:
    case ENOTDIR:
        return FS_ERROR(1);
    case EEXIST:
        return FS_ERROR(2);
    case ENOTEMPTY:
        return FS_ERROR(8);
    case ENOSPC:
    case EDQUOT:
        return FS_ERROR(30);
    default:
        return FS_ERROR(6001);
    }
}

static bool finish(int fd, bool ok)
{
    int error = errno;
    int result = close(fd);
    if (!ok)
        errno = error;
    return ok && result == 0;
}

// Walk components relative to held directories. Never follow a link into
// another profile or let a renamed parent redirect a pending operation
static int descend(int base, char *path, bool create)
{
    int fd = openat(base, ".", DIR_FLAGS);
    char *next = path;
    while (fd >= 0 && next) {
        char *part = strsep(&next, "/");
        if (!*part || !strcmp(part, "."))
            continue;
        if (create && mkdirat(fd, part, 0700) && errno != EEXIST) {
            finish(fd, false);
            return -1;
        }
        int child = openat(fd, part, DIR_FLAGS);
        finish(fd, child >= 0);
        fd = child;
    }
    return fd;
}

bool save_path(const char *relative, SavePath path)
{
    size_t length = strlen(relative);
    if (length >= sizeof(SavePath) || !host_utf8(relative))
        return false;
    memcpy(path, relative, length + 1);
    if (length && path[length - 1] == '/')
        path[length - 1] = 0;
    return true;
}

static int parent(const SavePath path, SavePath leaf)
{
    if (!*path) {
        errno = EINVAL;
        return -1;
    }
    char copy[sizeof(SavePath)];
    strcpy(copy, path);
    char *slash = strrchr(copy, '/');
    if (!slash) {
        strcpy(leaf, path);
        return openat(working, ".", DIR_FLAGS);
    }
    *slash = 0;
    strcpy(leaf, slash + 1);
    return descend(working, copy, false);
}

bool save_transfer(SaveHandle handle, bool writing, uint64_t offset, void *buffer, uint32_t size,
                   uint32_t *transferred)
{
    *transferred = 0;
    while (*transferred < size) {
        uint8_t *data = (uint8_t *)buffer + *transferred;
        size_t left = size - *transferred;
        ssize_t n = writing ? pwrite(handle, data, left, offset + *transferred)
                            : pread(handle, data, left, offset + *transferred);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            return false;
        if (!n)
            return !writing;
        *transferred += (uint32_t)n;
    }
    return true;
}

bool save_flush(SaveHandle handle)
{
    return !fsync(handle);
}
void save_close(SaveHandle handle)
{
    close(handle);
}
bool save_resize(SaveHandle handle, uint64_t size)
{
    return !ftruncate(handle, size);
}

bool save_size(SaveHandle handle, uint64_t *size)
{
    struct stat st;
    if (fstat(handle, &st))
        return false;
    if (!S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > SAVE_LIMIT) {
        errno = EINVAL;
        return false;
    }
    *size = st.st_size;
    return true;
}

bool save_open(const SavePath path, uint32_t mode, SaveHandle *handle)
{
    SavePath leaf;
    int dir = parent(path, leaf);
    if (dir < 0)
        return false;
    int access = (mode & 3) == 3 ? O_RDWR : (mode & 2) ? O_WRONLY : O_RDONLY;
    int file = openat(dir, leaf, access | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    finish(dir, file >= 0);
    if (file < 0)
        return false;
    uint64_t size;
    if (!save_size(file, &size))
        return finish(file, false);
    *handle = file;
    return true;
}

bool save_create(const SavePath path, uint64_t size)
{
    SavePath leaf;
    int dir = parent(path, leaf);
    if (dir < 0)
        return false;
    int file = openat(dir, leaf, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (file < 0)
        return finish(dir, false);
    bool ok = finish(file, save_resize(file, size) && save_flush(file));
    if (!ok) {
        int error = errno;
        unlinkat(dir, leaf, 0);
        errno = error;
    }
    return finish(dir, ok && !fsync(dir));
}

bool save_remove(const SavePath path, bool directory)
{
    SavePath leaf;
    int dir = parent(path, leaf);
    if (dir < 0)
        return false;
    return finish(dir, !unlinkat(dir, leaf, directory ? AT_REMOVEDIR : 0) && !fsync(dir));
}

bool save_mkdir(const SavePath path)
{
    SavePath leaf;
    int dir = parent(path, leaf);
    if (dir < 0)
        return false;
    return finish(dir, !mkdirat(dir, leaf, 0700) && !fsync(dir));
}

bool save_rename(const SavePath source, const SavePath destination)
{
    SavePath old, next;
    int from = parent(source, old);
    if (from < 0)
        return false;
    int to = parent(destination, next);
    if (to < 0)
        return finish(from, false);
    bool ok = !renameat2(from, old, to, next, RENAME_NOREPLACE) && !fsync(from) && !fsync(to);
    return finish(from, finish(to, ok));
}

bool save_type(const SavePath path, uint32_t *type)
{
    if (!*path) {
        *type = 0;
        return true;
    }
    SavePath leaf;
    int dir = parent(path, leaf);
    if (dir < 0)
        return false;
    struct stat st;
    if (!finish(dir, !fstatat(dir, leaf, &st, AT_SYMLINK_NOFOLLOW)))
        return false;
    if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) {
        errno = EINVAL;
        return false;
    }
    *type = S_ISREG(st.st_mode);
    return true;
}

static bool copy_file(int source, int destination, const char *name)
{
    int in = openat(source, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (in < 0)
        return false;
    uint64_t size;
    if (!save_size(in, &size))
        return finish(in, false);
    int out = openat(destination, name, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (out < 0)
        return finish(in, false);
    uint8_t buffer[65536];
    bool ok = true;
    for (uint64_t at = 0; ok && at < size; at += sizeof buffer) {
        uint32_t n = size - at < sizeof buffer ? (uint32_t)(size - at) : sizeof buffer, count;
        ok = save_transfer(in, false, at, buffer, n, &count) && count == n
             && save_transfer(out, true, at, buffer, n, &count) && count == n;
    }
    return finish(in, finish(out, ok && save_flush(out)));
}

static bool copy_tree(int source, int destination, unsigned depth, unsigned *files)
{
    if (depth > SAVE_DEPTH_LIMIT)
        return false;
    int scan = openat(source, ".", DIR_FLAGS);
    if (scan < 0)
        return false;
    DIR *dir = fdopendir(scan);
    if (!dir)
        return finish(scan, false);
    bool ok = true;
    while (ok) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            ok = errno == 0;
            break;
        }
        const char *name = entry->d_name;
        if (!strcmp(name, ".") || !strcmp(name, ".."))
            continue;
        struct stat st;
        if (++*files > SAVE_ENTRY_LIMIT || fstatat(source, name, &st, AT_SYMLINK_NOFOLLOW)) {
            ok = false;
            break;
        }
        if (S_ISDIR(st.st_mode)) {
            if (mkdirat(destination, name, 0700)) {
                ok = false;
                break;
            }
            int from = openat(source, name, DIR_FLAGS), to = openat(destination, name, DIR_FLAGS);
            ok = from >= 0 && to >= 0 && copy_tree(from, to, depth + 1, files);
            if (from >= 0)
                close(from);
            if (to >= 0)
                close(to);
        } else
            ok = S_ISREG(st.st_mode) && copy_file(source, destination, name);
    }
    closedir(dir);
    return ok && !fsync(destination);
}

static void new_working(const char *committed)
{
    snprintf(pending, sizeof pending, "pending-%ld-%016llx-%llu", (long)getpid(),
             (unsigned long long)plat_now_ns(), (unsigned long long)staging++);
    if (mkdirat(root, pending, 0700))
        FATAL("cannot create save transaction\n");
    working = openat(root, pending, DIR_FLAGS);
    if (working < 0)
        FATAL("cannot open save transaction\n");
    if (committed) {
        int source = openat(root, committed, DIR_FLAGS);
        unsigned files = 0;
        if (source < 0 || !copy_tree(source, working, 0, &files))
            FATAL("cannot load committed save generation\n");
        close(source);
    }
}

void save_initialize(void)
{
    if (root >= 0)
        return;
    char path[PATH_MAX];
    static const char prefix[] = "/" SAVE_DIRECTORY "/" SAVE_TITLE "/";
    size_t suffix = sizeof prefix - 1 + sizeof nabbit_user_hex - 1;
    if (!host_user_root(path, sizeof path - suffix))
        FATAL("cannot resolve user directory\n");
    strcat(path, prefix);
    strcat(path, nabbit_user_hex);
    int base = open("/", DIR_FLAGS);
    if (base < 0 || (root = descend(base, path, true)) < 0)
        FATAL("cannot create save directory\n");
    close(base);
    // Use the launcher lock relative to the verified profile directory
    int lock = openat(root, SAVE_LOCK_FILE, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB))
        FATAL("save directory is already in use or unavailable\n");
    int file = openat(root, SAVE_CURRENT_FILE, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    char name[SAVE_GENERATION_CAP];
    if (file >= 0) {
        generation = save_read_generation(file, name);
        close(file);
    } else if (errno != ENOENT)
        FATAL("cannot read committed save pointer\n");
    new_working(file >= 0 ? name : NULL);
    LOG("[save] opened local transactional storage\n");
}

uint32_t save_publish(void)
{
    if (fsync(working))
        return save_error();
    char name[SAVE_GENERATION_CAP];
    for (;;) {
        snprintf(name, sizeof name, SAVE_GENERATION_FORMAT, (unsigned long long)++generation);
        if (!renameat2(root, pending, root, name, RENAME_NOREPLACE))
            break;
        if (errno != EEXIST)
            return save_error();
    }
    close(working);
    // Make the new tree durable before replacing the sole commit pointer
    if (fsync(root))
        FATAL("cannot sync save generation\n");
    if (unlinkat(root, SAVE_CURRENT_FILE ".pending", 0) && errno != ENOENT)
        FATAL("cannot remove stale save pointer\n");
    int file =
        openat(root, SAVE_CURRENT_FILE ".pending", O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    uint32_t count;
    if (file < 0
        || !finish(file, save_transfer(file, true, 0, name, SAVE_GENERATION_LENGTH, &count)
                             && count == SAVE_GENERATION_LENGTH && !fsync(file))
        || renameat(root, SAVE_CURRENT_FILE ".pending", root, SAVE_CURRENT_FILE))
        FATAL("cannot commit save transaction\n");
    if (fsync(root))
        FATAL("cannot sync save pointer\n");
    new_working(name);
    LOG("[save] committed generation %llu\n", (unsigned long long)generation);
    return 0;
}
