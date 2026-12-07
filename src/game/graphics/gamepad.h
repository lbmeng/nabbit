#pragma once

#include <SDL3/SDL.h>
#include <stdint.h>

void nabbit_gamepad_init(void);
void nabbit_gamepad_event(const SDL_Event *event);
uint64_t nabbit_gamepad_read(bool focused, int32_t sticks[4]);
void nabbit_gamepad_rumble(bool enabled, uint32_t strength, uint64_t now_ns);
void nabbit_gamepad_quit(void);
