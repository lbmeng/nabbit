#pragma once

#include <SDL3/SDL.h>
#include <stdint.h>
#include <string.h>

static inline uint64_t nabbit_stick_buttons(const int32_t sticks[4])
{
    uint64_t buttons = 0;
    // Horizon exposes both sticks as direction buttons beyond half deflection
    for (unsigned i = 0; i < 2; ++i) {
        unsigned bit = 16 + 4 * i;
        if (sticks[2 * i] < -16000)
            buttons |= UINT64_C(1) << bit;
        if (sticks[2 * i + 1] > 16000)
            buttons |= UINT64_C(1) << (bit + 1);
        if (sticks[2 * i] > 16000)
            buttons |= UINT64_C(1) << (bit + 2);
        if (sticks[2 * i + 1] < -16000)
            buttons |= UINT64_C(1) << (bit + 3);
    }
    return buttons;
}

static inline uint64_t nabbit_controls_merge(uint64_t buttons, int32_t sticks[4],
                                             uint64_t pad_buttons, const int32_t pad_sticks[4])
{
    for (unsigned i = 0; i < 4; ++i) {
        int value = sticks[i] + pad_sticks[i];
        sticks[i] = value < -32767 ? -32767 : value > 32767 ? 32767 : value;
    }
    // Recompute direction bits after opposing keyboard and stick input cancels
    return ((buttons | pad_buttons) & ~UINT64_C(0xff0000)) | nabbit_stick_buttons(sticks);
}

static inline uint64_t nabbit_controls_read(const bool *state, SDL_MouseButtonFlags mouse,
                                            bool focused, int32_t sticks[4])
{
    memset(sticks, 0, 4 * sizeof *sticks);
    if (!focused)
        return 0;

    // Keyboard actions in NpadButton bit order, with I/J/K/L forming the face button diamond
    // clang-format off
    static const SDL_Scancode keys[16][2] = {
        {SDL_SCANCODE_L}, {SDL_SCANCODE_K, SDL_SCANCODE_SPACE},
        {SDL_SCANCODE_I}, {SDL_SCANCODE_J},
        {SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL},
        {SDL_SCANCODE_LALT, SDL_SCANCODE_RALT},
        {SDL_SCANCODE_Q}, {SDL_SCANCODE_E},
        {SDL_SCANCODE_U}, {SDL_SCANCODE_O},
        {SDL_SCANCODE_RETURN, SDL_SCANCODE_KP_ENTER}, {SDL_SCANCODE_BACKSPACE},
        {SDL_SCANCODE_LEFT}, {SDL_SCANCODE_UP},
        {SDL_SCANCODE_RIGHT}, {SDL_SCANCODE_DOWN}
    };
    // clang-format on
    uint64_t buttons = 0;
    for (unsigned i = 0; i < 16; ++i)
        for (unsigned j = 0; j < 2; ++j)
            if (keys[i][j] != SDL_SCANCODE_UNKNOWN && state[keys[i][j]])
                buttons |= UINT64_C(1) << i;
    if (mouse & SDL_BUTTON_RMASK)
        buttons |= UINT64_C(1) << 0;
    if (mouse & SDL_BUTTON_LMASK)
        buttons |= UINT64_C(1) << 2;
    if (mouse & SDL_BUTTON_MMASK)
        buttons |= UINT64_C(1) << 3;

    int x = state[SDL_SCANCODE_D] - state[SDL_SCANCODE_A];
    int y = state[SDL_SCANCODE_W] - state[SDL_SCANCODE_S];
    int scale = state[SDL_SCANCODE_LSHIFT] ? 16000 : 32767;
    if (x && y)
        scale = scale * 7071 / 10000;
    sticks[0] = x * scale;
    sticks[1] = y * scale;

    return buttons | nabbit_stick_buttons(sticks);
}
