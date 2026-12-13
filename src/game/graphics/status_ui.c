#include <stdatomic.h>
#include <stdio.h>

#include "status_ui.h"
#include "status_overlay.h"
#include "options.h"

static SDL_Window *game;
static atomic_uint_fast64_t frames, frame_time, previous_present;

void nabbit_status_init(SDL_Window *window)
{
    game = window;
    status_overlay_init(window);
}

void nabbit_status_presented(uint64_t now_ns)
{
    uint64_t previous = atomic_exchange(&previous_present, now_ns);
    if (previous && now_ns >= previous)
        atomic_store(&frame_time, now_ns - previous);
    atomic_fetch_add(&frames, 1);
}

void nabbit_status_update(uint32_t shader_jobs)
{
    if (!game)
        return;
    SDL_WindowFlags flags = SDL_GetWindowFlags(game);
    bool show_fps = nabbit_option_get(NABBIT_SHOW_FPS) != 0;
    if ((!show_fps && !shader_jobs) || !(flags & SDL_WINDOW_INPUT_FOCUS)
        || (flags & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED))) {
        status_overlay_show(NULL);
        return;
    }
    static uint64_t last_ns, last_count;
    static double fps;
    uint64_t now = SDL_GetTicksNS(), count = atomic_load(&frames);
    static uint64_t next_update;
    if (now < next_update)
        return;
    next_update = now + 200000000ull;
    if (!last_ns)
        last_ns = now, last_count = count;
    if (now - last_ns >= 500000000ull) {
        fps = (count - last_count) * 1e9 / (double)(now - last_ns);
        last_ns = now;
        last_count = count;
    }
    char text[STATUS_TEXT_CAP];
    if (show_fps)
        snprintf(text, sizeof text, "%.1f FPS  |  %.2f ms  |  编译：%u", fps,
                 atomic_load(&frame_time) / 1e6, shader_jobs);
    else
        snprintf(text, sizeof text, "正在准备图形：%u", shader_jobs);
    status_overlay_show(text);
}

void nabbit_status_quit(void)
{
    status_overlay_quit();
    game = NULL;
}
