#pragma once

#include <SDL3/SDL.h>
#include <stdint.h>

void nabbit_status_init(SDL_Window *window);
void nabbit_status_update(uint32_t shader_jobs);
void nabbit_status_quit(void);
void nabbit_status_presented(uint64_t now_ns);
