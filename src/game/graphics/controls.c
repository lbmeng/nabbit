#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include "controls.h"
#include "settings.h"

// NpadButton order, then stick directions and walking
// clang-format off
static const int defaults[NABBIT_KEY_ACTIONS][2] = {
    {SDL_SCANCODE_L, -SDL_BUTTON_RIGHT}, {SDL_SCANCODE_K, SDL_SCANCODE_SPACE},
    {SDL_SCANCODE_I, -SDL_BUTTON_LEFT}, {SDL_SCANCODE_J, -SDL_BUTTON_MIDDLE},
    {SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL}, {SDL_SCANCODE_LALT, SDL_SCANCODE_RALT},
    {SDL_SCANCODE_Q}, {SDL_SCANCODE_E}, {SDL_SCANCODE_U}, {SDL_SCANCODE_O},
    {SDL_SCANCODE_RETURN, SDL_SCANCODE_KP_ENTER}, {SDL_SCANCODE_BACKSPACE},
    {SDL_SCANCODE_LEFT}, {SDL_SCANCODE_UP}, {SDL_SCANCODE_RIGHT}, {SDL_SCANCODE_DOWN},
    {SDL_SCANCODE_A}, {SDL_SCANCODE_W}, {SDL_SCANCODE_D}, {SDL_SCANCODE_S},
    {0}, {0}, {0}, {0}, {SDL_SCANCODE_LSHIFT},
};
// clang-format on
static int bindings[NABBIT_KEY_ACTIONS][2];

static bool valid_code(long code)
{
    return code >= -SDL_BUTTON_X2 && code < SDL_SCANCODE_COUNT;
}

void nabbit_controls_init(void)
{
    memcpy(bindings, defaults, sizeof bindings);
    char text[NABBIT_SETTING_VALUE_CAP], *p = text;
    if (!nabbit_settings_get("input.keyboard_map", text, sizeof text))
        return;
    int parsed[NABBIT_KEY_ACTIONS][2];
    for (unsigned i = 0; i < NABBIT_KEY_ACTIONS * 2; ++i) {
        char *end;
        errno = 0;
        long code = strtol(p, &end, 10);
        if (errno || end == p || !valid_code(code)
            || *end != (i + 1 == NABBIT_KEY_ACTIONS * 2 ? 0 : ',')) {
            fprintf(stderr, "[input] invalid keyboard bindings; using defaults\n");
            return;
        }
        parsed[i / 2][i % 2] = (int)code;
        p = end + 1;
    }
    memcpy(bindings, parsed, sizeof bindings);
}

static bool save_bindings(const int selected[NABBIT_KEY_ACTIONS][2])
{
    char text[NABBIT_SETTING_VALUE_CAP];
    size_t used = 0;
    for (unsigned i = 0; i < NABBIT_KEY_ACTIONS * 2; ++i)
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%d", i ? "," : "",
                                 selected[i / 2][i % 2]);
    if (!nabbit_settings_set("input.keyboard_map", text))
        return false;
    memcpy(bindings, selected, sizeof bindings);
    return true;
}

int nabbit_controls_binding(unsigned action, unsigned slot)
{
    return action < NABBIT_KEY_ACTIONS && slot < 2 ? bindings[action][slot] : 0;
}

int nabbit_controls_default(unsigned action, unsigned slot)
{
    return action < NABBIT_KEY_ACTIONS && slot < 2 ? defaults[action][slot] : 0;
}

bool nabbit_controls_bind(unsigned action, unsigned slot, int code)
{
    if (action >= NABBIT_KEY_ACTIONS || slot >= 2 || !valid_code(code))
        return false;
    int next[NABBIT_KEY_ACTIONS][2];
    memcpy(next, bindings, sizeof next);
    next[action][slot] = code;
    return save_bindings(next);
}

bool nabbit_controls_reset(void)
{
    return save_bindings(defaults);
}

uint64_t nabbit_controls_read(const bool *state, SDL_MouseButtonFlags mouse, bool focused,
                              int32_t sticks[4])
{
    memset(sticks, 0, 4 * sizeof *sticks);
    if (!focused)
        return 0;
    bool held[NABBIT_KEY_ACTIONS] = {0};
    for (unsigned i = 0; i < NABBIT_KEY_ACTIONS; ++i)
        for (unsigned j = 0; j < 2; ++j) {
            int code = bindings[i][j];
            held[i] |= code > 0 ? state[code] : code < 0 && (mouse & SDL_BUTTON_MASK(-code));
        }
    uint64_t buttons = 0;
    for (unsigned i = 0; i < 16; ++i)
        if (held[i])
            buttons |= UINT64_C(1) << i;
    for (unsigned i = 0; i < 2; ++i) {
        unsigned base = 16 + i * 4;
        int x = held[base + 2] - held[base], y = held[base + 1] - held[base + 3];
        int scale = held[24] ? 16000 : 32767;
        if (x && y)
            scale = scale * 7071 / 10000;
        sticks[2 * i] = x * scale;
        sticks[2 * i + 1] = y * scale;
    }
    return buttons | nabbit_stick_buttons(sticks);
}
