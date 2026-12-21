#include <stdio.h>
#include <stdlib.h>

#include "graphics/controls.h"
#include "graphics/gamepad.h"
#include "options.h"

#define CHECK(value)                                                                 \
    do {                                                                             \
        if (!(value)) {                                                              \
            fprintf(stderr, "line %d: %s (%s)\n", __LINE__, #value, SDL_GetError()); \
            exit(1);                                                                 \
        }                                                                            \
    } while (0)

typedef struct {
    unsigned calls;
    uint32_t strength;
} Rumble;

static bool SDLCALL rumble(void *userdata, Uint16 low, Uint16 high)
{
    Rumble *record = userdata;
    ++record->calls;
    record->strength = (uint32_t)low << 16 | high;
    return true;
}

static void pump(void)
{
    SDL_Event event;
    while (SDL_PollEvent(&event))
        nabbit_gamepad_event(&event);
}

static void clear_pad(SDL_Joystick *joystick)
{
    for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
        CHECK(SDL_SetJoystickVirtualButton(joystick, i, false));
    for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i)
        CHECK(SDL_SetJoystickVirtualAxis(joystick, i,
                                         i >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? -32768 : 0));
    pump();
}

static SDL_Joystick *attach(const char *name, Rumble *record)
{
    SDL_VirtualJoystickDesc descriptor;
    SDL_INIT_INTERFACE(&descriptor);
    descriptor.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    descriptor.vendor_id = 0xf00d;
    descriptor.product_id = 0x0001;
    descriptor.naxes = SDL_GAMEPAD_AXIS_COUNT;
    descriptor.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    descriptor.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    descriptor.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    descriptor.name = name;
    descriptor.userdata = record;
    if (record)
        descriptor.Rumble = rumble;
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&descriptor);
    CHECK(id);
    SDL_Joystick *joystick = SDL_OpenJoystick(id);
    CHECK(joystick);
    clear_pad(joystick);
    return joystick;
}

static void detach(SDL_Joystick *joystick)
{
    SDL_JoystickID id = SDL_GetJoystickID(joystick);
    CHECK(SDL_DetachVirtualJoystick(id));
    SDL_CloseJoystick(joystick);
    pump();
}

static uint64_t read_pad(int32_t sticks[4])
{
    int32_t gamepad[4];
    memset(sticks, 0, 4 * sizeof *sticks);
    uint64_t buttons = nabbit_gamepad_read(true, gamepad);
    return nabbit_controls_merge(0, sticks, buttons, gamepad);
}

static void check_rumble(Rumble *record)
{
    uint64_t start = UINT64_C(1000000000);
    unsigned calls = record->calls;
    nabbit_gamepad_rumble(true, 0x40002000, start);
    CHECK(record->calls == calls + 1 && record->strength == 0x40002000);
    nabbit_gamepad_rumble(true, 0x60005000, start + 49000000);
    CHECK(record->calls == calls + 1);
    nabbit_gamepad_rumble(true, 0x60005000, start + 50000000);
    CHECK(record->calls == calls + 2 && record->strength == 0x60005000);
    nabbit_gamepad_rumble(true, 0x60015001, start + 100000000);
    CHECK(record->calls == calls + 2);
    // Renewal keeps the last strength; SDL extends its timeout without a report
    nabbit_gamepad_rumble(true, 0x60015001, start + 150000000);
    CHECK(record->calls == calls + 2 && record->strength == 0x60005000);
    nabbit_gamepad_rumble(true, 0x70007000, start + 151000000);
    CHECK(record->calls == calls + 2);
    // Focus loss or replay disables output immediately, without waiting 50 ms
    nabbit_gamepad_rumble(false, 0x70007000, start + 152000000);
    CHECK(record->calls == calls + 3 && record->strength == 0);
    nabbit_gamepad_rumble(false, 0x70007000, start + 153000000);
    CHECK(record->calls == calls + 3);
    nabbit_gamepad_rumble(true, 0x40002000, start + 154000000);
    CHECK(record->calls == calls + 4 && record->strength == 0x40002000);
    nabbit_gamepad_rumble(true, 0, start + 155000000);
    CHECK(record->calls == calls + 5 && record->strength == 0);
}

int main(void)
{
    CHECK(nabbit_gamepad_identify(SDL_GAMEPAD_TYPE_XBOX360, 0x045e, 0x028e, false)
          == NABBIT_PAD_XBOX360);
    CHECK(nabbit_gamepad_identify(SDL_GAMEPAD_TYPE_XBOXONE, 0x045e, 0x02ea, false)
          == NABBIT_PAD_XBOX_ONE);
    CHECK(nabbit_gamepad_identify(SDL_GAMEPAD_TYPE_XBOXONE, 0x045e, 0x0b13, false)
          == NABBIT_PAD_XBOX_ONE);
    CHECK(nabbit_gamepad_identify(SDL_GAMEPAD_TYPE_XBOXONE, 0x045e, 0x0b13, true)
          == NABBIT_PAD_GENERIC);
    CHECK(nabbit_gamepad_identify(SDL_GAMEPAD_TYPE_XBOXONE, 0xf00d, 0x02ea, false)
          == NABBIT_PAD_GENERIC);
    CHECK(nabbit_gamepad_identify(SDL_GAMEPAD_TYPE_XBOX360, 0x045e, 0x0b13, false)
          == NABBIT_PAD_GENERIC);
    CHECK(nabbit_gamepad_identify(SDL_GAMEPAD_TYPE_XBOXONE, 0x045e, 0x0b0a, false)
          == NABBIT_PAD_GENERIC);
    CHECK(nabbit_gamepad_identify(SDL_GAMEPAD_TYPE_UNKNOWN, 0x045e, 0x028e, false)
          == NABBIT_PAD_GENERIC);
    nabbit_options_load();
    nabbit_controls_init();
    CHECK(SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"));
    CHECK(SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "NABBIT_PAD", "Nabbit virtual", true));
    CHECK(SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "NABBIT_PAD_POSITIONAL", "1", true));
    CHECK(SDL_Init(SDL_INIT_GAMEPAD));
    // A controller already connected must work without another ADDED event
    Rumble first_rumble = {0}, second_rumble = {0};
    SDL_Joystick *first = attach("Nabbit virtual Xbox one", &first_rumble);
    nabbit_gamepad_quit();
    nabbit_gamepad_init();
    pump();
    int32_t sticks[4];
    CHECK(read_pad(sticks) == 0);
    CHECK(nabbit_gamepad_model(0) == NABBIT_PAD_NONE);
    CHECK(nabbit_gamepad_model(SDL_GetJoystickID(first)) == NABBIT_PAD_GENERIC);

    int inputs[16];
    nabbit_gamepad_inputs(SDL_GetJoystickID(first), inputs);
    CHECK(inputs[8] == 100 && inputs[9] == 101);
    static const struct {
        SDL_GamepadButton button;
        uint64_t mask;
    } mapping[] = {
        {SDL_GAMEPAD_BUTTON_SOUTH, 0x2},          {SDL_GAMEPAD_BUTTON_EAST, 0x1},
        {SDL_GAMEPAD_BUTTON_WEST, 0x8},           {SDL_GAMEPAD_BUTTON_NORTH, 0x4},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 0x40}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 0x80},
        {SDL_GAMEPAD_BUTTON_START, 0x400},        {SDL_GAMEPAD_BUTTON_BACK, 0x800},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, 0x1000},   {SDL_GAMEPAD_BUTTON_DPAD_UP, 0x2000},
        {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, 0x4000},  {SDL_GAMEPAD_BUTTON_DPAD_DOWN, 0x8000},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK, 0x10},    {SDL_GAMEPAD_BUTTON_RIGHT_STICK, 0x20},
    };
    for (unsigned i = 0; i < sizeof mapping / sizeof *mapping; ++i) {
        CHECK(SDL_SetJoystickVirtualButton(first, mapping[i].button, true));
        pump();
        CHECK(read_pad(sticks) == mapping[i].mask);
        clear_pad(first);
        CHECK(read_pad(sticks) == 0);
    }
    // Xbox triggers are reported by SDL in the nonnegative half-range
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 7000 * 2 - 32768));
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 9000 * 2 - 32768));
    pump();
    CHECK(read_pad(sticks) == 0x200);
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767));
    pump();
    CHECK(read_pad(sticks) == 0x300);
    clear_pad(first);

    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFTX, 2999));
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFTY, -2999));
    pump();
    CHECK(read_pad(sticks) == 0 && !sticks[0] && !sticks[1]);
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFTX, 3000));
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFTY, -16000));
    pump();
    CHECK(read_pad(sticks) == 0 && sticks[0] == 3000 && sticks[1] == 16000);
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFTX, -32768));
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFTY, -32768));
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_RIGHTX, 32767));
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_RIGHTY, 32767));
    CHECK(SDL_SetJoystickVirtualButton(first, SDL_GAMEPAD_BUTTON_SOUTH, true));
    pump();
    CHECK(read_pad(sticks) == 0xc30002);
    CHECK(sticks[0] == -32767 && sticks[1] == 32767 && sticks[2] == 32767 && sticks[3] == -32767);
    CHECK(nabbit_gamepad_read(false, sticks) == 0);
    CHECK(!sticks[0] && !sticks[1] && !sticks[2] && !sticks[3]);

    // Merge opposed sources before deriving direction bits, retaining action chords
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFTX, -23169));
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFTY, -23169));
    pump();
    bool keys[SDL_SCANCODE_COUNT] = {0};
    keys[SDL_SCANCODE_D] = keys[SDL_SCANCODE_S] = keys[SDL_SCANCODE_Q] = true;
    uint64_t buttons = nabbit_controls_read(keys, SDL_BUTTON_RMASK, true, sticks);
    int32_t axes[4];
    uint64_t pad_buttons = nabbit_gamepad_read(true, axes);
    CHECK(nabbit_controls_merge(buttons, sticks, pad_buttons, axes) == 0xc00043);
    CHECK(!sticks[0] && !sticks[1]);
    // L and J send A and Y alongside the same controller state without a mouse
    keys[SDL_SCANCODE_L] = keys[SDL_SCANCODE_J] = true;
    buttons = nabbit_controls_read(keys, 0, true, sticks);
    CHECK(nabbit_controls_merge(buttons, sticks, pad_buttons, axes) == 0xc0004b);
    CHECK(!sticks[0] && !sticks[1]);
    clear_pad(first);

    check_rumble(&first_rumble);
    CHECK(nabbit_option_set(NABBIT_DEADZONE, 10000));
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFTX, 9000));
    pump();
    CHECK(read_pad(sticks) == 0 && sticks[0] == 0);
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFTX, 12000));
    pump();
    CHECK(read_pad(sticks) == 0 && sticks[0] == 12000);
    CHECK(nabbit_option_set(NABBIT_DEADZONE, 3000));
    clear_pad(first);
    CHECK(nabbit_option_set(NABBIT_RUMBLE, 50));
    nabbit_gamepad_rumble(true, 0x40002000, UINT64_C(2000000000));
    CHECK(first_rumble.strength == 0x20001000);
    CHECK(nabbit_option_set(NABBIT_RUMBLE, 0));
    nabbit_gamepad_rumble(true, UINT32_MAX, UINT64_C(2000000001));
    CHECK(first_rumble.strength == 0);
    CHECK(nabbit_option_set(NABBIT_RUMBLE, 100));
    SDL_JoystickID first_id = SDL_GetJoystickID(first);
    CHECK(nabbit_gamepad_bind(first_id, 0, SDL_GAMEPAD_BUTTON_SOUTH + 1));
    CHECK(nabbit_gamepad_bind(first_id, 1, 0));
    CHECK(!nabbit_gamepad_bind(first_id, 16, 0));
    CHECK(!nabbit_gamepad_bind(first_id, 0, 99));
    CHECK(SDL_SetJoystickVirtualButton(first, SDL_GAMEPAD_BUTTON_SOUTH, true));
    pump();
    CHECK(read_pad(sticks) == 1);
    nabbit_gamepad_quit();
    nabbit_gamepad_init();
    CHECK(nabbit_gamepad_binding(first_id, 0) == SDL_GAMEPAD_BUTTON_SOUTH + 1);
    CHECK(read_pad(sticks) == 1);
    CHECK(nabbit_gamepad_bind(first_id, 0, 100));
    CHECK(read_pad(sticks) == 0);
    CHECK(SDL_SetJoystickVirtualAxis(first, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767));
    pump();
    CHECK(read_pad(sticks) == 0x101);
    CHECK(nabbit_gamepad_reset(first_id));
    CHECK(read_pad(sticks) == 0x102);
    clear_pad(first);
    // Hotplug assigns a stable player without stealing another player's input
    SDL_Joystick *second = attach("Nabbit virtual Xbox two", &second_rumble);
    CHECK(SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_EAST, true));
    pump();
    CHECK(read_pad(sticks) == 0);
    clear_pad(second);
    SDL_Delay(510);
    nabbit_gamepad_rumble(true, 0x40002000, SDL_GetTicksNS());
    CHECK(first_rumble.strength == 0x40002000);
    CHECK(SDL_SetJoystickVirtualButton(second, SDL_GAMEPAD_BUTTON_EAST, true));
    pump();
    CHECK(read_pad(sticks) == 0);
    CHECK(nabbit_gamepad_read_player(1, true, sticks) == 1);
    CHECK(first_rumble.strength == 0x40002000 && second_rumble.strength == 0);
    nabbit_gamepad_rumble_player(1, true, 0x80006000, SDL_GetTicksNS());
    CHECK(second_rumble.strength == 0x80006000 && first_rumble.strength == 0x40002000);
    CHECK(SDL_SetJoystickVirtualButton(first, SDL_GAMEPAD_BUTTON_NORTH, true));
    pump();
    CHECK(read_pad(sticks) == 4);
    CHECK(nabbit_gamepad_read_player(1, true, sticks) == 1);
    Rumble third_rumble = {0}, fourth_rumble = {0};
    SDL_Joystick *third = attach("Nabbit virtual Xbox three", &third_rumble);
    SDL_Joystick *fourth = attach("Nabbit virtual Xbox four", &fourth_rumble);
    SDL_Joystick *spare = attach("Nabbit virtual standby", NULL);
    CHECK(SDL_SetJoystickVirtualButton(third, SDL_GAMEPAD_BUTTON_SOUTH, true));
    CHECK(SDL_SetJoystickVirtualButton(fourth, SDL_GAMEPAD_BUTTON_WEST, true));
    CHECK(SDL_SetJoystickVirtualButton(spare, SDL_GAMEPAD_BUTTON_START, true));
    pump();
    CHECK(read_pad(sticks) == 4 && nabbit_gamepad_read_player(1, true, sticks) == 1);
    CHECK(nabbit_gamepad_read_player(2, true, sticks) == 2);
    CHECK(nabbit_gamepad_read_player(3, true, sticks) == 8);
    CHECK(nabbit_gamepad_read_player(4, true, sticks) == 0);
    for (unsigned player = 0; player < 4; ++player)
        CHECK(nabbit_gamepad_connected(player));
    SDL_JoystickID devices[8];
    CHECK(nabbit_gamepad_devices(devices, 8) == 5);
    nabbit_gamepad_rumble_player(2, true, 0x20003000, SDL_GetTicksNS());
    nabbit_gamepad_rumble_player(3, true, 0x70004000, SDL_GetTicksNS());
    CHECK(third_rumble.strength == 0x20003000 && fourth_rumble.strength == 0x70004000);
    CHECK(nabbit_gamepad_assign(SDL_GetJoystickID(second), 0));
    CHECK(nabbit_gamepad_device(0) == SDL_GetJoystickID(second));
    CHECK(nabbit_gamepad_device(1) == SDL_GetJoystickID(first));
    CHECK(first_rumble.strength == 0 && second_rumble.strength == 0);
    CHECK(read_pad(sticks) == 1);
    CHECK(nabbit_gamepad_read_player(1, true, sticks) == 4);
    CHECK(!nabbit_gamepad_assign(SDL_GetJoystickID(second), 4));
    CHECK(!nabbit_gamepad_assign(0, 1));
    SDL_JoystickID removed = SDL_GetJoystickID(second);
    detach(second);
    CHECK(nabbit_gamepad_model(removed) == NABBIT_PAD_NONE);
    CHECK(read_pad(sticks) == 0 && !nabbit_gamepad_connected(0));
    CHECK(nabbit_gamepad_read_player(1, true, sticks) == 4);
    CHECK(nabbit_gamepad_device(2) == SDL_GetJoystickID(third));
    SDL_Delay(510);
    clear_pad(spare);
    CHECK(SDL_SetJoystickVirtualButton(spare, SDL_GAMEPAD_BUTTON_START, true));
    pump();
    CHECK(nabbit_gamepad_device(0) == SDL_GetJoystickID(spare));
    CHECK(read_pad(sticks) == 0x400);
    CHECK(nabbit_gamepad_read_player(1, false, sticks) == 0);
    nabbit_gamepad_quit();
    CHECK(first_rumble.strength == 0 && third_rumble.strength == 0 && fourth_rumble.strength == 0);
    nabbit_gamepad_init();
    CHECK(nabbit_gamepad_device(1) == SDL_GetJoystickID(first));
    CHECK(nabbit_gamepad_assign(SDL_GetJoystickID(first), 0));
    nabbit_gamepad_quit();
    nabbit_gamepad_init();
    CHECK(nabbit_gamepad_device(0) == SDL_GetJoystickID(first));
    detach(first);
    detach(third);
    detach(fourth);
    detach(spare);
    CHECK(read_pad(sticks) == 0 && !sticks[0] && !sticks[1] && !sticks[2] && !sticks[3]);
    nabbit_gamepad_rumble(true, UINT32_MAX, SDL_GetTicksNS());

    // Filtering and label mode use the same selection rules as upstream
    nabbit_gamepad_quit();
    CHECK(SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "NABBIT_PAD", "No matching controller",
                                     true));
    first = attach("Nabbit virtual Xbox one", NULL);
    nabbit_gamepad_init();
    CHECK(SDL_SetJoystickVirtualButton(first, SDL_GAMEPAD_BUTTON_SOUTH, true));
    pump();
    CHECK(read_pad(sticks) == 0);
    CHECK(SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "NABBIT_PAD", "f00d:0001", true));
    CHECK(SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "NABBIT_PAD_POSITIONAL", "0", true));
    nabbit_gamepad_init();
    pump();
    CHECK((read_pad(sticks) & 0xf) == 1);
    nabbit_gamepad_inputs(SDL_GetJoystickID(first), inputs);
    CHECK(inputs[0] == SDL_GAMEPAD_BUTTON_SOUTH + 1);
    CHECK(nabbit_gamepad_bind(SDL_GetJoystickID(first), 0, 101));
    CHECK(nabbit_gamepad_bind(SDL_GetJoystickID(first), 1, 0));
    nabbit_gamepad_inputs(SDL_GetJoystickID(first), inputs);
    CHECK(inputs[0] == 101 && !inputs[1]);
    nabbit_gamepad_rumble(true, UINT32_MAX, SDL_GetTicksNS());
    detach(first);
    CHECK(read_pad(sticks) == 0);
    nabbit_gamepad_quit();
    SDL_Quit();
    puts(
        "SDL gamepad: mappings, focus, four players, reassignment, hotplug and independent rumble passed");
    return 0;
}
