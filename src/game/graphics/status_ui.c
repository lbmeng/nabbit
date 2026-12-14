#include <stdatomic.h>
#include <stdio.h>

#include "status_ui.h"
#include "status_overlay.h"
#include "options.h"
#include "settings_ui.h"
#include "pause.h"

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
    bool paused = nabbit_pause_requested() || nabbit_pause_held();
    if ((!show_fps && !shader_jobs && !paused) || !(flags & SDL_WINDOW_INPUT_FOCUS)
        || nabbit_settings_ui_active() || (flags & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED))) {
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
    if (paused)
        snprintf(text, sizeof text, "%s",
                 nabbit_pause_held() ? "已暂停  |  Pause 继续 / F10 设置"
                                     : "等待当前帧或存档完成后暂停");
    else if (show_fps)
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
