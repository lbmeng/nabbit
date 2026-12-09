#include <stdio.h>

#include "window_controls.h"

static SDL_Window *target;
static bool pending;
static void (*release_controls)(void);

void nabbit_window_controls_init(SDL_Window *window, void (*release_input)(void))
{
    target = window;
    release_controls = release_input;
}

void nabbit_window_controls_event(const SDL_Event *event)
{
    if (event->type != SDL_EVENT_KEY_DOWN || event->key.repeat
        || event->key.windowID != SDL_GetWindowID(target))
        return;
    if (event->key.scancode == SDL_SCANCODE_F11)
        pending = !pending;
}

void nabbit_window_controls_update(void)
{
    if (!pending)
        return;
    pending = false;
    if (release_controls)
        release_controls();
    bool fullscreen = (SDL_GetWindowFlags(target) & SDL_WINDOW_FULLSCREEN) != 0;
    if (!SDL_SetWindowFullscreen(target, !fullscreen))
        fprintf(stderr, "[window] cannot switch fullscreen: %s\n", SDL_GetError());
    SDL_SyncWindow(target);
}

void nabbit_window_controls_quit(void)
{
    target = NULL;
    release_controls = NULL;
    pending = false;
}
