// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Rokk
// Adapted from MHGURecomp f46132735ffa5d81fd682e2259d3d55672838336
// Source: runtime/host_input.c; license: third_party/mhgu/LICENSE

#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "gamepad.h"
#include "options.h"
#include "settings.h"

#define MAX_PADS 8
typedef struct {
    SDL_Gamepad *pad;
    uint64_t opened_ns, rumble_sent_ns;
    uint32_t rumble_sent;
    bool rumble_failed;
    int player;
    char setting_key[NABBIT_SETTING_KEY_CAP];
    int bindings[16];
} Pad;
static Pad pads[MAX_PADS];
static Pad *players[NABBIT_GAMEPAD_PLAYERS];
static bool positional = true;
static bool opening_batch;

static void device_key(Pad *pad)
{
    char guid[33];
    SDL_GUIDToString(SDL_GetGamepadGUIDForID(SDL_GetGamepadID(pad->pad)), guid, sizeof guid);
    const char *identity = SDL_GetGamepadSerial(pad->pad);
    if (!identity || !*identity)
        identity = SDL_GetGamepadPath(pad->pad);
    if (!identity || !*identity)
        identity = SDL_GetGamepadName(pad->pad);
    uint64_t hash = UINT64_C(14695981039346656037);
    for (const unsigned char *p = (const unsigned char *)(identity ? identity : ""); *p; ++p)
        hash = (hash ^ *p) * UINT64_C(1099511628211);
    snprintf(pad->setting_key, sizeof pad->setting_key, "input.pad.%s.%016llx", guid,
             (unsigned long long)hash);
}

static int preferred_player(const Pad *pad)
{
    char text[16];
    if (nabbit_settings_get(pad->setting_key, text, sizeof text) && text[0] >= '0' && text[0] <= '4'
        && !text[1])
        return text[0] - '1';
    return -2;
}

static bool valid_binding(long code)
{
    return (code >= -1 && code <= SDL_GAMEPAD_BUTTON_COUNT) || code == 100 || code == 101;
}

static void load_bindings(Pad *pad)
{
    for (unsigned i = 0; i < 16; ++i)
        pad->bindings[i] = -1;
    char key[NABBIT_SETTING_KEY_CAP], text[NABBIT_SETTING_VALUE_CAP], *p = text;
    snprintf(key, sizeof key, "%s.map", pad->setting_key);
    if (!nabbit_settings_get(key, text, sizeof text))
        return;
    int parsed[16];
    for (unsigned i = 0; i < 16; ++i) {
        char *end;
        errno = 0;
        long code = strtol(p, &end, 10);
        if (errno || p == end || !valid_binding(code) || *end != (i == 15 ? 0 : ',')) {
            fprintf(stderr, "[input] invalid gamepad bindings; using defaults\n");
            return;
        }
        parsed[i] = (int)code;
        p = end + 1;
    }
    memcpy(pad->bindings, parsed, sizeof parsed);
}

static bool save_bindings(Pad *pad, const int selected[16])
{
    char key[NABBIT_SETTING_KEY_CAP], text[NABBIT_SETTING_VALUE_CAP];
    snprintf(key, sizeof key, "%s.map", pad->setting_key);
    size_t used = 0;
    for (unsigned i = 0; i < 16; ++i)
        used +=
            (size_t)snprintf(text + used, sizeof text - used, "%s%d", i ? "," : "", selected[i]);
    if (!nabbit_settings_set(key, text))
        return false;
    memcpy(pad->bindings, selected, sizeof pad->bindings);
    return true;
}

static void stop_pad(Pad *pad)
{
    if (pad->pad && pad->rumble_sent)
        SDL_RumbleGamepad(pad->pad, 0, 0, 0);
    pad->rumble_sent = 0;
    pad->rumble_sent_ns = 0;
    pad->rumble_failed = false;
}

static bool pad_matches(SDL_JoystickID id)
{
    const char *selection = SDL_getenv("NABBIT_PAD");
    if (!selection || !*selection)
        return true;
    unsigned vendor = 0, product = 0;
    if (sscanf(selection, "%4x:%4x", &vendor, &product) == 2)
        return SDL_GetGamepadVendorForID(id) == vendor && SDL_GetGamepadProductForID(id) == product;
    const char *name = SDL_GetGamepadNameForID(id);
    return name && SDL_strcasestr(name, selection);
}

static void log_pad(SDL_JoystickID id, const char *event)
{
    const char *name = SDL_GetGamepadNameForID(id);
    fprintf(stderr, "[input] %s: %s (%04x:%04x)\n", event, name ? name : "?",
            SDL_GetGamepadVendorForID(id), SDL_GetGamepadProductForID(id));
}

static int find_pad(SDL_JoystickID id)
{
    for (unsigned i = 0; i < MAX_PADS; ++i)
        if (pads[i].pad && SDL_GetGamepadID(pads[i].pad) == id)
            return (int)i;
    return -1;
}

NabbitPadModel nabbit_gamepad_identify(SDL_GamepadType type, Uint16 vendor, Uint16 product,
                                       bool virtual_pad)
{
    // SDL also assigns Xbox layouts to third-party and emulated controllers
    if (virtual_pad || vendor != 0x045e)
        return NABBIT_PAD_GENERIC;
    // Microsoft pad IDs from SDL's controller_list.h, excluding adaptive controllers and IR remotes
    switch (product) {
    case 0x028e:
    case 0x028f:
    case 0x02a1:
    case 0x0719:
        if (type == SDL_GAMEPAD_TYPE_XBOX360)
            return NABBIT_PAD_XBOX360;
        break;
    case 0x02d1:
    case 0x02dd:
    case 0x02e0:
    case 0x02e3:
    case 0x02ea:
    case 0x02fd:
    case 0x02ff:
    case 0x0b00:
    case 0x0b05:
    case 0x0b12:
    case 0x0b13:
    case 0x0b20:
    case 0x0b22:
        if (type == SDL_GAMEPAD_TYPE_XBOXONE)
            return NABBIT_PAD_XBOX_ONE;
        break;
    }
    return NABBIT_PAD_GENERIC;
}

NabbitPadModel nabbit_gamepad_model(SDL_JoystickID id)
{
    int index = find_pad(id);
    if (index < 0 || !SDL_GamepadConnected(pads[index].pad))
        return NABBIT_PAD_NONE;
    SDL_Gamepad *pad = pads[index].pad;
    return nabbit_gamepad_identify(SDL_GetRealGamepadType(pad), SDL_GetGamepadVendor(pad),
                                   SDL_GetGamepadProduct(pad),
                                   SDL_IsJoystickVirtual(id) || SDL_GetGamepadSteamHandle(pad));
}

int nabbit_gamepad_binding(SDL_JoystickID id, unsigned action)
{
    int index = find_pad(id);
    return index >= 0 && action < 16 ? pads[index].bindings[action] : -1;
}

bool nabbit_gamepad_bind(SDL_JoystickID id, unsigned action, int code)
{
    int index = find_pad(id);
    if (index < 0 || action >= 16 || !valid_binding(code))
        return false;
    int next[16];
    memcpy(next, pads[index].bindings, sizeof next);
    next[action] = code;
    return save_bindings(&pads[index], next);
}

bool nabbit_gamepad_reset(SDL_JoystickID id)
{
    int index = find_pad(id);
    if (index < 0)
        return false;
    int next[16];
    for (unsigned i = 0; i < 16; ++i)
        next[i] = -1;
    return save_bindings(&pads[index], next);
}

static bool assign_pad(SDL_JoystickID id, unsigned player, bool persist)
{
    int index = find_pad(id);
    if (index < 0 || player >= NABBIT_GAMEPAD_PLAYERS)
        return false;
    Pad *pad = &pads[index], *previous = players[player];
    bool unchanged = pad == previous;
    if (unchanged)
        previous = NULL;
    int old_player = pad->player;
    if (persist) {
        bool distinguishable = true;
        for (unsigned i = 0; i < MAX_PADS; ++i)
            if (pads[i].pad && &pads[i] != pad && !strcmp(pads[i].setting_key, pad->setting_key))
                distinguishable = false;
        if (previous)
            for (unsigned i = 0; i < MAX_PADS; ++i)
                if (pads[i].pad && &pads[i] != previous
                    && !strcmp(pads[i].setting_key, previous->setting_key))
                    distinguishable = false;
        if (distinguishable) {
            char selection[2] = {(char)('1' + player), 0},
                 old_selection[2] = {(char)('1' + old_player), 0};
            NabbitSetting changes[] = {
                {pad->setting_key, selection},
                {previous ? previous->setting_key : "", old_selection},
            };
            if (!nabbit_settings_set_many(changes, previous ? 2 : 1)) {
                SDL_SetError("Cannot save controller assignment");
                return false;
            }
        } else
            fprintf(stderr,
                    "[input] indistinguishable controllers: assignment lasts until disconnect\n");
    }
    if (unchanged)
        return true;
    stop_pad(pad);
    if (previous) {
        stop_pad(previous);
        previous->player = old_player;
    }
    if (old_player >= 0)
        players[old_player] = previous;
    players[player] = pad;
    pad->player = (int)player;
    SDL_SetGamepadPlayerIndex(pad->pad, (int)player);
    if (previous)
        SDL_SetGamepadPlayerIndex(previous->pad, old_player);
    fprintf(stderr, "[input] player %u: %s\n", player + 1, SDL_GetGamepadName(pad->pad));
    return true;
}

bool nabbit_gamepad_assign(SDL_JoystickID id, unsigned player)
{
    return assign_pad(id, player, true);
}

static void join_pad(SDL_JoystickID id)
{
    for (unsigned player = 0; player < NABBIT_GAMEPAD_PLAYERS; ++player)
        if (!players[player]) {
            assign_pad(id, player, false);
            return;
        }
}

static void open_pad(SDL_JoystickID id)
{
    if (find_pad(id) >= 0)
        return;
    if (!pad_matches(id)) {
        log_pad(id, "gamepad skipped (NABBIT_PAD)");
        return;
    }
    unsigned index = 0;
    while (index < MAX_PADS && pads[index].pad)
        ++index;
    if (index == MAX_PADS) {
        log_pad(id, "gamepad skipped (too many)");
        return;
    }
    SDL_Gamepad *opened = SDL_OpenGamepad(id);
    if (!opened) {
        fprintf(stderr, "[input] gamepad %u failed to open: %s\n", (unsigned)id, SDL_GetError());
        return;
    }
    pads[index] = (Pad){.pad = opened, .opened_ns = SDL_GetTicksNS(), .player = -1};
    device_key(&pads[index]);
    load_bindings(&pads[index]);
    if (opening_batch)
        return;
    int preferred = preferred_player(&pads[index]);
    if (preferred >= 0 && !players[preferred])
        assign_pad(id, (unsigned)preferred, false);
    else if (preferred != -1)
        join_pad(id);
    if (pads[index].player < 0)
        log_pad(id, "gamepad open (waiting for a free player)");
}

static void pad_pressed(SDL_JoystickID id)
{
    int index = find_pad(id);
    // Ignore startup button reports from newly opened devices
    if (index < 0 || pads[index].player >= 0
        || SDL_GetTicksNS() - pads[index].opened_ns < 500000000ull)
        return;
    join_pad(id);
}

static void close_pad(SDL_JoystickID id)
{
    int index = find_pad(id);
    if (index < 0)
        return;
    Pad *pad = &pads[index];
    const char *name = SDL_GetGamepadName(pads[index].pad);
    fprintf(stderr, "[input] player %d gamepad removed: %s\n", pad->player + 1, name ? name : "?");
    stop_pad(pad);
    if (pad->player >= 0)
        players[pad->player] = NULL;
    SDL_CloseGamepad(pad->pad);
    *pad = (Pad){.player = -1};
}

void nabbit_gamepad_init(void)
{
    const char *mode = SDL_getenv("NABBIT_PAD_POSITIONAL");
    positional = !mode || atoi(mode) != 0;
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    opening_batch = true;
    for (int i = 0; i < count; ++i)
        open_pad(ids[i]);
    opening_batch = false;
    // Restore explicit choices before automatically filling unused players
    for (unsigned i = 0; i < MAX_PADS; ++i) {
        if (!pads[i].pad || pads[i].player >= 0)
            continue;
        int preferred = preferred_player(&pads[i]);
        if (preferred >= 0 && !players[preferred])
            assign_pad(SDL_GetGamepadID(pads[i].pad), (unsigned)preferred, false);
    }
    for (unsigned i = 0; i < MAX_PADS; ++i)
        if (pads[i].pad && pads[i].player < 0 && preferred_player(&pads[i]) != -1)
            join_pad(SDL_GetGamepadID(pads[i].pad));
    SDL_free(ids);
}

void nabbit_gamepad_event(const SDL_Event *event)
{
    switch (event->type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        open_pad(event->gdevice.which);
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        close_pad(event->gdevice.which);
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        pad_pressed(event->gbutton.which);
        break;
    }
}

uint64_t nabbit_gamepad_read(bool focused, int32_t sticks[4])
{
    return nabbit_gamepad_read_player(0, focused, sticks);
}

bool nabbit_gamepad_connected(unsigned player)
{
    return player < NABBIT_GAMEPAD_PLAYERS && players[player]
           && SDL_GamepadConnected(players[player]->pad);
}

SDL_JoystickID nabbit_gamepad_device(unsigned player)
{
    return nabbit_gamepad_connected(player) ? SDL_GetGamepadID(players[player]->pad) : 0;
}

unsigned nabbit_gamepad_devices(SDL_JoystickID *ids, unsigned capacity)
{
    unsigned count = 0;
    for (unsigned i = 0; i < MAX_PADS && count < capacity; ++i)
        if (pads[i].pad)
            ids[count++] = SDL_GetGamepadID(pads[i].pad);
    return count;
}

static const struct {
    SDL_GamepadButton sdl;
    unsigned bit;
} buttons[] = {
    {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 6}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 7},
    {SDL_GAMEPAD_BUTTON_START, 10},        {SDL_GAMEPAD_BUTTON_BACK, 11},
    {SDL_GAMEPAD_BUTTON_DPAD_UP, 13},      {SDL_GAMEPAD_BUTTON_DPAD_DOWN, 15},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT, 12},    {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, 14},
    {SDL_GAMEPAD_BUTTON_LEFT_STICK, 4},    {SDL_GAMEPAD_BUTTON_RIGHT_STICK, 5},
};
static const SDL_GamepadButton face[] = {
    SDL_GAMEPAD_BUTTON_SOUTH,
    SDL_GAMEPAD_BUTTON_EAST,
    SDL_GAMEPAD_BUTTON_WEST,
    SDL_GAMEPAD_BUTTON_NORTH,
};

static unsigned face_action(SDL_Gamepad *pad, unsigned i)
{
    static const unsigned switch_at[] = {1, 0, 3, 2};
    if (positional)
        return switch_at[i];
    switch (SDL_GetGamepadButtonLabel(pad, face[i])) {
    case SDL_GAMEPAD_BUTTON_LABEL_A:
        return 0;
    case SDL_GAMEPAD_BUTTON_LABEL_B:
        return 1;
    case SDL_GAMEPAD_BUTTON_LABEL_X:
        return 2;
    case SDL_GAMEPAD_BUTTON_LABEL_Y:
        return 3;
    default:
        return i;
    }
}

void nabbit_gamepad_inputs(SDL_JoystickID id, int inputs[16])
{
    memset(inputs, 0, 16 * sizeof *inputs);
    int index = find_pad(id);
    if (index < 0)
        return;
    Pad *p = &pads[index];
    for (unsigned i = 0; i < SDL_arraysize(buttons); ++i)
        inputs[buttons[i].bit] = buttons[i].sdl + 1;
    for (unsigned i = 0; i < SDL_arraysize(face); ++i)
        inputs[face_action(p->pad, i)] = face[i] + 1;
    inputs[8] = 100;
    inputs[9] = 101;
    for (unsigned i = 0; i < 16; ++i)
        if (p->bindings[i] >= 0)
            inputs[i] = p->bindings[i];
}

uint64_t nabbit_gamepad_read_player(unsigned player, bool focused, int32_t sticks[4])
{
    memset(sticks, 0, 4 * sizeof *sticks);
    if (!focused || !nabbit_gamepad_connected(player))
        return 0;
    SDL_Gamepad *pad = players[player]->pad;

    uint64_t held = 0;
    // NpadButton bit order, with face buttons at Switch positions by default
    for (unsigned i = 0; i < SDL_arraysize(buttons); ++i)
        if (SDL_GetGamepadButton(pad, buttons[i].sdl))
            held |= UINT64_C(1) << buttons[i].bit;
    for (unsigned i = 0; i < SDL_arraysize(face); ++i)
        if (SDL_GetGamepadButton(pad, face[i]))
            held |= UINT64_C(1) << face_action(pad, i);
    if (SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8000)
        held |= UINT64_C(1) << 8;
    if (SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000)
        held |= UINT64_C(1) << 9;
    for (unsigned action = 0; action < 16; ++action) {
        int code = players[player]->bindings[action];
        if (code < 0)
            continue;
        bool active =
            code >= 100 ? SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER + code - 100) > 8000
                        : code > 0 && SDL_GetGamepadButton(pad, code - 1);
        held &= ~(UINT64_C(1) << action);
        if (active)
            held |= UINT64_C(1) << action;
    }
    int axes[] = {
        SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX),
        -SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY),
        SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX),
        -SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY),
    };
    int deadzone = nabbit_option_get(NABBIT_DEADZONE);
    for (unsigned i = 0; i < 4; ++i) {
        int value = axes[i] > -deadzone && axes[i] < deadzone ? 0 : axes[i];
        sticks[i] = value < -32767 ? -32767 : value > 32767 ? 32767 : value;
    }
    return held;
}

void nabbit_gamepad_rumble(bool enabled, uint32_t strength, uint64_t now_ns)
{
    nabbit_gamepad_rumble_player(0, enabled, strength, now_ns);
}

void nabbit_gamepad_rumble_player(unsigned player, bool enabled, uint32_t strength, uint64_t now_ns)
{
    if (!nabbit_gamepad_connected(player))
        return;
    Pad *state = players[player];
    SDL_Gamepad *pad = state->pad;
    if (!pad || !SDL_GamepadConnected(pad)
        || !SDL_GetBooleanProperty(SDL_GetGamepadProperties(pad),
                                   SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false))
        return;
    if (!enabled)
        strength = 0;
    unsigned percent = (unsigned)nabbit_option_get(NABBIT_RUMBLE);
    strength = ((strength >> 16) * percent / 100) << 16 | ((strength & 0xffff) * percent / 100);
    bool wireless = SDL_GetGamepadConnectionState(pad) == SDL_JOYSTICK_CONNECTION_WIRELESS;
    bool change;
    if (!strength || !state->rumble_sent) {
        change = strength != state->rumble_sent;
    } else {
        int low = abs((int)(strength >> 16) - (int)(state->rumble_sent >> 16));
        int high = abs((int)(strength & 0xffff) - (int)(state->rumble_sent & 0xffff));
        change = (low >= 0x0c00 || high >= 0x0c00)
                 && now_ns - state->rumble_sent_ns >= (wireless ? 100000000ull : 50000000ull);
    }
    // Renew the last strength without sending a new wireless output report
    bool renew = strength && now_ns - state->rumble_sent_ns >= 100000000ull;
    if (!change && !renew)
        return;
    uint32_t output = change ? strength : state->rumble_sent;
    if (!SDL_RumbleGamepad(pad, (Uint16)(output >> 16), (Uint16)output, output ? 200 : 0)
        && !state->rumble_failed) {
        fprintf(stderr, "[input] rumble not sent: %s\n", SDL_GetError());
        state->rumble_failed = true;
    }
    state->rumble_sent = output;
    state->rumble_sent_ns = now_ns;
}

void nabbit_gamepad_quit(void)
{
    for (unsigned i = 0; i < MAX_PADS; ++i) {
        stop_pad(&pads[i]);
        if (pads[i].pad)
            SDL_CloseGamepad(pads[i].pad);
        pads[i] = (Pad){.player = -1};
    }
    memset(players, 0, sizeof players);
}
