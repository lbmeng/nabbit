#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "log.h"
#include "host_files.h"

static void log_path(char path[PATH_MAX], const char *directory, unsigned age)
{
    if (age)
        snprintf(path, PATH_MAX, "%s/" HOST_LOG_FILE ".%u", directory, age);
    else
        snprintf(path, PATH_MAX, "%s/" HOST_LOG_FILE, directory);
}

// A graphical launcher may leave standard descriptors closed. Keep them
// occupied so that dup2 never replaces the lifetime lock
static bool reserve_stdio(void)
{
    for (int i = 0; i <= STDERR_FILENO; ++i) {
        if (fcntl(i, F_GETFD) == -1 && open("/dev/null", O_RDWR) != i)
            return false;
    }
    return true;
}

bool nabbit_log_init(wchar_t error[NABBIT_LOG_ERROR_CAP])
{
    const char *operation = "create the log directory";
    char directory[PATH_MAX], path[PATH_MAX], previous[PATH_MAX];
    int lock = -1;
    if (!reserve_stdio()
        || !nabbit_user_subdirectory(HOST_LOG_DIR, directory,
                                     sizeof directory - HOST_LOG_SUFFIX_CAP))
        goto fail;
    operation = "lock the log directory (another instance may be running)";
    snprintf(path, sizeof path, "%s/" HOST_LOG_LOCK, directory);
    lock = host_lock_file(path, false);
    if (lock < 0)
        goto fail;
    operation = "rotate the previous run logs";
    log_path(path, directory, HOST_LOG_COUNT - 1);
    if (unlink(path) && errno != ENOENT)
        goto fail;
    for (unsigned age = HOST_LOG_COUNT - 1; age; --age) {
        log_path(path, directory, age);
        log_path(previous, directory, age - 1);
        if (rename(previous, path) && errno != ENOENT)
            goto fail;
    }
    operation = "open the current run log";
    log_path(path, directory, 0);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0)
        goto fail;
    bool ok = dup2(fd, STDERR_FILENO) >= 0 && dup2(fd, STDOUT_FILENO) >= 0;
    close(fd);
    if (!ok)
        goto fail;
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    struct timespec now;
    struct tm local;
    clock_gettime(CLOCK_REALTIME, &now);
    localtime_r(&now.tv_sec, &local);
    char stamp[64];
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &local);
    fprintf(stderr, "[log] Nabbit started %s.%03ld (pid %ld)\n", stamp, now.tv_nsec / 1000000,
            (long)getpid());
    // Keep the flock until exit, even if the game changes its working directory
    return true;
fail:
    swprintf(error, NABBIT_LOG_ERROR_CAP, L"Cannot %s (errno %d)", operation, errno);
    if (lock >= 0)
        close(lock);
    return false;
}
