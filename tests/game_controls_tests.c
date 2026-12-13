#include <stdio.h>
#include <stdlib.h>

#include "graphics/controls.h"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)

static void check_button(unsigned bit, SDL_Scancode primary, int secondary)
{
    bool keys[SDL_SCANCODE_COUNT] = {0};
    int32_t sticks[4];
    uint64_t mask = UINT64_C(1) << bit;
    CHECK(nabbit_controls_default(bit, 0) == (int)primary);
    CHECK(nabbit_controls_default(bit, 1) == secondary);
    CHECK(nabbit_controls_binding(bit, 0) == (int)primary);
    CHECK(nabbit_controls_binding(bit, 1) == secondary);
    keys[primary] = true;
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == mask);
    if (!secondary)
        return;

    // Either binding alone or both together must report the same button
    SDL_MouseButtonFlags mouse = secondary < 0 ? SDL_BUTTON_MASK(-secondary) : 0;
    if (secondary > 0)
        keys[secondary] = true;
    CHECK(nabbit_controls_read(keys, mouse, true, sticks) == mask);
    keys[primary] = false;
    CHECK(nabbit_controls_read(keys, mouse, true, sticks) == mask);
}

static void check_defaults(void)
{
    check_button(0, SDL_SCANCODE_L, -SDL_BUTTON_RIGHT);
    check_button(1, SDL_SCANCODE_K, SDL_SCANCODE_SPACE);
    check_button(2, SDL_SCANCODE_I, -SDL_BUTTON_LEFT);
    check_button(3, SDL_SCANCODE_J, -SDL_BUTTON_MIDDLE);
    check_button(4, SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL);
    check_button(5, SDL_SCANCODE_LALT, SDL_SCANCODE_RALT);
    check_button(6, SDL_SCANCODE_Q, 0);
    check_button(7, SDL_SCANCODE_E, 0);
    check_button(8, SDL_SCANCODE_U, 0);
    check_button(9, SDL_SCANCODE_O, 0);
    check_button(10, SDL_SCANCODE_RETURN, SDL_SCANCODE_KP_ENTER);
    check_button(11, SDL_SCANCODE_BACKSPACE, 0);
    check_button(12, SDL_SCANCODE_LEFT, 0);
    check_button(13, SDL_SCANCODE_UP, 0);
    check_button(14, SDL_SCANCODE_RIGHT, 0);
    check_button(15, SDL_SCANCODE_DOWN, 0);

    // Right stick directions have no default keys
    for (unsigned action = 20; action < 24; ++action)
        for (unsigned slot = 0; slot < 2; ++slot)
            CHECK(nabbit_controls_binding(action, slot) == 0);
}

int main(void)
{
    nabbit_controls_init();
    bool keys[SDL_SCANCODE_COUNT] = {0};
    int32_t sticks[4] = {1, 2, 3, 4};
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == 0);
    CHECK(!sticks[0] && !sticks[1] && !sticks[2] && !sticks[3]);

    check_defaults();

    // Hold run through a jump and a change of direction
    keys[SDL_SCANCODE_J] = keys[SDL_SCANCODE_K] = keys[SDL_SCANCODE_D] = true;
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == ((UINT64_C(1) << 18) | 0x0a));
    CHECK(sticks[0] == 32767 && !sticks[1]);
    keys[SDL_SCANCODE_D] = false;
    keys[SDL_SCANCODE_A] = true;
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == ((UINT64_C(1) << 16) | 0x0a));
    CHECK(sticks[0] == -32767 && !sticks[1]);
    keys[SDL_SCANCODE_K] = false;
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == ((UINT64_C(1) << 16) | 8));
    memset(keys, 0, sizeof keys);

    // Movement and action buttons must coexist without turning WASD into face buttons
    keys[SDL_SCANCODE_D] = keys[SDL_SCANCODE_W] = keys[SDL_SCANCODE_SPACE] = true;
    CHECK(nabbit_controls_read(keys, 0, true, sticks)
          == ((UINT64_C(1) << 17) | (UINT64_C(1) << 18) | 2));
    CHECK(sticks[0] == 23169 && sticks[1] == 23169 && !sticks[2] && !sticks[3]);
    keys[SDL_SCANCODE_LSHIFT] = true;
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == 2);
    CHECK(sticks[0] == 11313 && sticks[1] == 11313);
    keys[SDL_SCANCODE_W] = false;
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == 2);
    CHECK(sticks[0] == 16000 && !sticks[1]);
    keys[SDL_SCANCODE_LSHIFT] = false;
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == ((UINT64_C(1) << 18) | 2));
    CHECK(sticks[0] == 32767);
    keys[SDL_SCANCODE_A] = true;
    keys[SDL_SCANCODE_W] = keys[SDL_SCANCODE_S] = true;
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == 2);
    CHECK(!sticks[0] && !sticks[1]);

    memset(keys, 0, sizeof keys);
    keys[SDL_SCANCODE_A] = keys[SDL_SCANCODE_S] = true;
    CHECK(nabbit_controls_read(keys, 0, true, sticks)
          == ((UINT64_C(1) << 16) | (UINT64_C(1) << 19)));
    CHECK(sticks[0] == -23169 && sticks[1] == -23169);
    keys[SDL_SCANCODE_Q] = keys[SDL_SCANCODE_E] = true;
    CHECK((nabbit_controls_read(keys, 0, true, sticks) & 0xffff) == 0xc0);
    CHECK((nabbit_controls_read(keys, SDL_BUTTON_RMASK, true, sticks) & 0xffff) == 0xc1);

    // Losing focus releases every source and stale axes, including held mouse buttons
    CHECK(nabbit_controls_read(keys, SDL_BUTTON_LMASK | SDL_BUTTON_RMASK, false, sticks) == 0);
    CHECK(!sticks[0] && !sticks[1] && !sticks[2] && !sticks[3]);
    memset(keys, 0, sizeof keys);
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == 0);

    CHECK(nabbit_controls_read(keys, SDL_BUTTON_LMASK | SDL_BUTTON_RMASK, true, sticks) == 5);
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == 0);

    keys[SDL_SCANCODE_RCTRL] = keys[SDL_SCANCODE_RALT] = keys[SDL_SCANCODE_KP_ENTER] = true;
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == 0x430);
    keys[SDL_SCANCODE_LCTRL] = keys[SDL_SCANCODE_LALT] = keys[SDL_SCANCODE_RETURN] = true;
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == 0x430);
    memset(keys, 0, sizeof keys);
    keys[SDL_SCANCODE_U] = keys[SDL_SCANCODE_O] = keys[SDL_SCANCODE_BACKSPACE] = true;
    keys[SDL_SCANCODE_LEFT] = keys[SDL_SCANCODE_UP] = true;
    keys[SDL_SCANCODE_RIGHT] = keys[SDL_SCANCODE_DOWN] = true;
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == 0xfb00);
    CHECK(!sticks[0] && !sticks[1]);

    // Unbound scancodes must not leak through the unused binding slots
    memset(keys, 0, sizeof keys);
    keys[SDL_SCANCODE_R] = keys[SDL_SCANCODE_TAB] = keys[SDL_SCANCODE_T] = true;
    keys[SDL_SCANCODE_F10] = keys[SDL_SCANCODE_F11] = keys[SDL_SCANCODE_F12] = true;
    keys[SDL_SCANCODE_PAUSE] = keys[SDL_SCANCODE_ESCAPE] = true;
    keys[SDL_SCANCODE_UNKNOWN] = keys[SDL_SCANCODE_Z] = keys[SDL_SCANCODE_X] = true;
    keys[SDL_SCANCODE_F] = keys[SDL_SCANCODE_G] = keys[SDL_SCANCODE_RSHIFT] = true;
    CHECK(nabbit_controls_read(keys, SDL_BUTTON_X1MASK | SDL_BUTTON_X2MASK, true, sticks) == 0);
    CHECK(!sticks[0] && !sticks[1] && !sticks[2] && !sticks[3]);

    // Rebinding one slot leaves the other slot and the reset target intact
    CHECK(nabbit_controls_bind(1, 0, SDL_SCANCODE_Z));
    CHECK(!nabbit_controls_bind(25, 0, SDL_SCANCODE_Z));
    CHECK(!nabbit_controls_bind(1, 0, SDL_SCANCODE_COUNT));
    CHECK(!nabbit_controls_bind(1, 2, -6));
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == 2);
    nabbit_controls_init();
    CHECK(nabbit_controls_binding(1, 0) == SDL_SCANCODE_Z);
    CHECK(nabbit_controls_binding(1, 1) == SDL_SCANCODE_SPACE);
    CHECK(nabbit_controls_default(1, 0) == SDL_SCANCODE_K);
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == 2);
    CHECK(nabbit_controls_bind(21, 0, -SDL_BUTTON_X1));
    CHECK(nabbit_controls_read(keys, SDL_BUTTON_X1MASK, true, sticks) == ((UINT64_C(1) << 21) | 2));
    CHECK(sticks[3] == 32767);
    CHECK(nabbit_controls_bind(3, 1, SDL_SCANCODE_R));
    nabbit_controls_init();
    CHECK(nabbit_controls_binding(3, 0) == SDL_SCANCODE_J);
    CHECK(nabbit_controls_binding(3, 1) == SDL_SCANCODE_R);
    memset(keys, 0, sizeof keys);
    keys[SDL_SCANCODE_R] = true;
    CHECK(nabbit_controls_read(keys, SDL_BUTTON_MMASK, true, sticks) == 8);
    CHECK(nabbit_controls_read(keys, 0, true, sticks) == 8);
    keys[SDL_SCANCODE_R] = false;
    CHECK(nabbit_controls_read(keys, SDL_BUTTON_MMASK, true, sticks) == 0);
    CHECK(nabbit_controls_reset());
    nabbit_controls_init();
    check_defaults();
    keys[SDL_SCANCODE_Z] = keys[SDL_SCANCODE_R] = true;
    CHECK(nabbit_controls_read(keys, SDL_BUTTON_X1MASK, true, sticks) == 0);
    puts("Default controls: movement, walk, chords, alternate bindings and focus checks passed");
    return 0;
}
