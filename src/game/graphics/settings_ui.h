#pragma once

#include <SDL3/SDL.h>

void nabbit_settings_ui_init(SDL_Window *window);
void nabbit_settings_ui_show(void);
void nabbit_settings_ui_guard(void);
void nabbit_settings_ui_quit(void);
void nabbit_settings_ui_update(bool focused);
bool nabbit_settings_ui_controller_update(void);
bool nabbit_settings_ui_event(const SDL_Event *event);
bool nabbit_settings_ui_active(void);
