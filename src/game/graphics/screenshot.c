#include "host_error.h"
#include <stdatomic.h>
#include <stdio.h>

#include "desktop.h"
#include "screenshot.h"
#include "host_files.h"

static atomic_bool screenshot;
static unsigned shot_index;

void nabbit_screenshot_request(void)
{
    atomic_store(&screenshot, true);
}
bool nabbit_screenshot_pending(void)
{
    return atomic_load(&screenshot);
}

bool nabbit_screenshot_take(char *path, size_t capacity)
{
    if (!path || !capacity)
        return false;
    if (!atomic_exchange(&screenshot, false))
        return false;
    char directory[HOST_UTF8_PATH_CAP];
    if (!nabbit_user_subdirectory(HOST_SCREENSHOT_DIR, directory, sizeof directory)) {
        fprintf(stderr, "[window] cannot create screenshot directory (host error %lu)\n",
                host_error_code());
        return false;
    }
    SDL_Time now;
    SDL_DateTime local;
    if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &local, true)) {
        fprintf(stderr, "[window] cannot get screenshot time: %s\n", SDL_GetError());
        return false;
    }
    int length =
        snprintf(path, capacity, "%s/screen-%04d%02d%02d-%02d%02d%02d-%03d-%lu-%u.png", directory,
                 local.year, local.month, local.day, local.hour, local.minute, local.second,
                 SDL_NS_TO_MS(local.nanosecond), desktop_process_id(), ++shot_index);
    if (length < 0 || (size_t)length >= capacity) {
        fprintf(stderr, "[window] screenshot path is too long\n");
        return false;
    }
    return true;
}
