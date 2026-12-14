#pragma once

#include <SDL3/SDL.h>

void nabbit_window_controls_init(SDL_Window *window, void (*release_input)(void));
void nabbit_window_controls_event(const SDL_Event *event);
void nabbit_window_controls_update(void);
void nabbit_window_controls_quit(void);
void nabbit_window_toggle_fullscreen(void);
