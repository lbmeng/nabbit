#include "host_error.h"
#include <stdio.h>

#include "window_controls.h"
#include "application_icon.h"
#include "options.h"
#include "settings.h"
#include "settings_ui.h"
#include "screenshot.h"
#include "pause.h"

static SDL_Window *target;
static bool pending;
static uint64_t geometry_changed;
static void (*release_controls)(void);

static void toggle_pause(void)
{
    if (release_controls)
        release_controls();
    nabbit_settings_ui_guard();
    bool wanted = nabbit_pause_requested();
    nabbit_pause_request(wanted ? NABBIT_PAUSE_REASON_MANUAL | NABBIT_PAUSE_REASON_BACKGROUND
                                : NABBIT_PAUSE_REASON_MANUAL,
                         !wanted);
}

static void save_geometry(void)
{
    if (!target
        || SDL_GetWindowFlags(target)
               & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_MAXIMIZED))
        return;
    int x, y, width, height;
    if (!SDL_GetWindowSize(target, &width, &height))
        return;
    if (!SDL_GetWindowPosition(target, &x, &y))
        x = y = -32768;
    if (!nabbit_option_valid(NABBIT_WINDOW_X, x) || !nabbit_option_valid(NABBIT_WINDOW_Y, y)
        || !nabbit_option_valid(NABBIT_WINDOW_WIDTH, width)
        || !nabbit_option_valid(NABBIT_WINDOW_HEIGHT, height))
        return;
    char values[4][32];
    snprintf(values[0], sizeof values[0], "%d", x);
    snprintf(values[1], sizeof values[1], "%d", y);
    snprintf(values[2], sizeof values[2], "%d", width);
    snprintf(values[3], sizeof values[3], "%d", height);
    NabbitSetting changes[] = {
        {"window.x", values[0]},
        {"window.y", values[1]},
        {"window.width", values[2]},
        {"window.height", values[3]},
    };
    if (!nabbit_settings_set_many(changes, 4))
        fprintf(stderr, "[window] cannot save geometry (host error %lu)\n", host_error_code());
}

static void restore_geometry(void)
{
    int x = nabbit_option_get(NABBIT_WINDOW_X), y = nabbit_option_get(NABBIT_WINDOW_Y);
    int width = nabbit_option_get(NABBIT_WINDOW_WIDTH),
        height = nabbit_option_get(NABBIT_WINDOW_HEIGHT);
    if (x == -32768 || y == -32768)
        return;
    bool visible = false;
    int count = 0;
    SDL_DisplayID *displays = SDL_GetDisplays(&count);
    SDL_Rect fallback = {0, 0, 1280, 720};
    for (int i = 0; displays && i < count; ++i) {
        SDL_Rect area;
        if (!SDL_GetDisplayUsableBounds(displays[i], &area))
            continue;
        if (!i)
            fallback = area;
        // Keep the title bar reachable after a monitor is removed or moved
        if (x + width > area.x + 64 && x < area.x + area.w - 64 && y >= area.y
            && y + 32 < area.y + area.h)
            visible = true;
    }
    SDL_free(displays);
    if (!visible) {
        width = SDL_min(width, fallback.w);
        height = SDL_min(height, fallback.h - 64);
        SDL_SetWindowSize(target, SDL_max(width, 320), SDL_max(height, 240));
        x = fallback.x + (fallback.w - width) / 2;
        y = fallback.y + 32;
    }
    SDL_SetWindowPosition(target, x, y);
}

void nabbit_window_controls_init(SDL_Window *window, void (*release_input)(void))
{
    target = window;
    release_controls = release_input;
    SDL_SetWindowTitle(window, "Nabbit    ·    F10  Settings");
#ifdef __linux__
    // Windows SDL already picks up the executable's icon group
    SDL_Surface *icon = SDL_LoadPNG_IO(SDL_IOFromConstMem(nabbit_icon_png, nabbit_icon_size), true);
    if (icon) {
        SDL_SetWindowIcon(window, icon);
        SDL_DestroySurface(icon);
    }
#endif
    nabbit_settings_ui_init(window);
    restore_geometry();
    pending = nabbit_option_get(NABBIT_FULLSCREEN) != 0;
}

void nabbit_window_toggle_fullscreen(void)
{
    pending = !pending;
}

void nabbit_window_controls_event(const SDL_Event *event)
{
    if ((event->type == SDL_EVENT_WINDOW_MOVED || event->type == SDL_EVENT_WINDOW_RESIZED)
        && event->window.windowID == SDL_GetWindowID(target))
        geometry_changed = SDL_GetTicksNS();
    if (event->type != SDL_EVENT_KEY_DOWN || event->key.repeat
        || event->key.windowID != SDL_GetWindowID(target))
        return;
    switch (event->key.scancode) {
    case SDL_SCANCODE_F10:
        if (release_controls)
            release_controls();
        nabbit_settings_ui_show();
        break;
    case SDL_SCANCODE_F11:
        nabbit_window_toggle_fullscreen();
        break;
    case SDL_SCANCODE_F12:
        nabbit_screenshot_request();
        break;
    case SDL_SCANCODE_PAUSE:
        toggle_pause();
        break;
    default:
        break;
    }
}

void nabbit_window_controls_update(void)
{
    nabbit_settings_ui_update((SDL_GetWindowFlags(target) & SDL_WINDOW_INPUT_FOCUS) != 0);
    if (geometry_changed && SDL_GetTicksNS() - geometry_changed >= 500000000ull) {
        save_geometry();
        geometry_changed = 0;
    }
    if (!pending)
        return;
    pending = false;
    if (release_controls)
        release_controls();
    bool fullscreen = (SDL_GetWindowFlags(target) & SDL_WINDOW_FULLSCREEN) != 0;
    if (!fullscreen)
        save_geometry();
    if (!SDL_SetWindowFullscreen(target, !fullscreen))
        fprintf(stderr, "[window] cannot switch fullscreen: %s\n", SDL_GetError());
    SDL_SyncWindow(target);
    fullscreen = (SDL_GetWindowFlags(target) & SDL_WINDOW_FULLSCREEN) != 0;
    if (!nabbit_option_set(NABBIT_FULLSCREEN, fullscreen))
        fprintf(stderr, "[window] cannot save fullscreen state (host error %lu)\n",
                host_error_code());
}

void nabbit_window_controls_quit(void)
{
    nabbit_settings_ui_quit();
    if (geometry_changed)
        save_geometry();
    geometry_changed = 0;
    target = NULL;
    release_controls = NULL;
    pending = false;
}
