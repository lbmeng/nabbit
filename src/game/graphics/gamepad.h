#pragma once

#include <SDL3/SDL.h>
#include <stdint.h>

typedef enum {
    NABBIT_PAD_NONE,
    NABBIT_PAD_GENERIC,
    NABBIT_PAD_XBOX360,
    NABBIT_PAD_XBOX_ONE,
} NabbitPadModel;

NabbitPadModel nabbit_gamepad_identify(SDL_GamepadType type, Uint16 vendor, Uint16 product,
                                       bool virtual_pad);
NabbitPadModel nabbit_gamepad_model(SDL_JoystickID id);
// Resolve the game's 16 buttons to physical binding codes for the selected device
void nabbit_gamepad_inputs(SDL_JoystickID id, int inputs[16]);
void nabbit_gamepad_init(void);
void nabbit_gamepad_event(const SDL_Event *event);
uint64_t nabbit_gamepad_read(bool focused, int32_t sticks[4]);
void nabbit_gamepad_rumble(bool enabled, uint32_t strength, uint64_t now_ns);
void nabbit_gamepad_quit(void);

enum { NABBIT_GAMEPAD_PLAYERS = 4 };
uint64_t nabbit_gamepad_read_player(unsigned player, bool focused, int32_t sticks[4]);
void nabbit_gamepad_rumble_player(unsigned player, bool enabled, uint32_t strength,
                                  uint64_t now_ns);
bool nabbit_gamepad_connected(unsigned player);
SDL_JoystickID nabbit_gamepad_device(unsigned player);
unsigned nabbit_gamepad_devices(SDL_JoystickID *ids, unsigned capacity);
bool nabbit_gamepad_assign(SDL_JoystickID id, unsigned player);
// -1 selects the default, 0 unbinds, buttons use SDL + 1, triggers use 100/101
int nabbit_gamepad_binding(SDL_JoystickID id, unsigned action);
bool nabbit_gamepad_bind(SDL_JoystickID id, unsigned action, int code);
bool nabbit_gamepad_reset(SDL_JoystickID id);
