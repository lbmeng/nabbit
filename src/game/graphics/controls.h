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

enum { NABBIT_KEY_ACTIONS = 25 };
// Positive values are SDL scancodes, negative values are mouse buttons
void nabbit_controls_init(void);
int nabbit_controls_binding(unsigned action, unsigned slot);
int nabbit_controls_default(unsigned action, unsigned slot);
bool nabbit_controls_bind(unsigned action, unsigned slot, int code);
bool nabbit_controls_reset(void);
uint64_t nabbit_controls_read(const bool *state, SDL_MouseButtonFlags mouse, bool focused,
                              int32_t sticks[4]);
