#ifdef _WIN32
#include <windows.h>
#endif
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "graphics/window_controls.h"
#include "language.h"
#include "language_setting.h"
#include "options.h"
#include "settings.h"
#include "graphics/settings_ui.h"
#include "graphics/controls.h"
#include "graphics/gamepad.h"
#include "graphics/status_ui.h"
#include "graphics/screenshot.h"
#include "graphics/desktop.h"
#include "pause.h"

uint64_t plat_now_ns(void)
{
    return SDL_GetTicksNS();
}
void plat_sleep_until_ns(uint64_t deadline)
{
    (void)deadline;
    abort();
}

#define CHECK(test)                                            \
    do {                                                       \
        if (!(test)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #test); \
            exit(1);                                           \
        }                                                      \
    } while (0)
static unsigned releases;
static bool controller_pending;
static unsigned controller_canceled;
bool nabbit_applet_controller_request(unsigned *minimum, unsigned *maximum)
{
    *minimum = 2;
    *maximum = 4;
    return controller_pending;
}
void nabbit_applet_controller_cancel(void)
{
    controller_pending = false;
    ++controller_canceled;
}
static void release_input(void)
{
    ++releases;
}

static void pump_input(void)
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        nabbit_gamepad_event(&event);
        nabbit_settings_ui_event(&event);
    }
}

static SDL_Window *window;

static void key(SDL_Scancode code)
{
    SDL_Event event = {.type = SDL_EVENT_KEY_DOWN};
    event.key.scancode = code;
    event.key.windowID = SDL_GetWindowID(window);
    if (!nabbit_settings_ui_event(&event))
        nabbit_window_controls_event(&event);
    nabbit_window_controls_update();
}

static void click(float x, float y)
{
    SDL_Event event = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN};
    event.button.windowID = SDL_GetWindowID(window);
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = y;
    CHECK(nabbit_settings_ui_event(&event));
    nabbit_settings_ui_update(true);
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    CHECK(nabbit_settings_ui_event(&event));
    nabbit_settings_ui_update(true);
    nabbit_settings_ui_update(true);
}

static void button(SDL_Joystick *joystick, SDL_GamepadButton code, bool down)
{
    CHECK(SDL_SetJoystickVirtualButton(joystick, code, down));
    pump_input();
    nabbit_settings_ui_update(true);
}

static void test_pointer(SDL_Joystick *joystick, SDL_JoystickID pad_id)
{
    // Exercise real ImGui hit testing in the 960 by 640 fixture
    key(SDL_SCANCODE_F10);
    nabbit_settings_ui_update(true);
    click(100, 333); // Audio
    click(714, 213); // The middle of the volume track
    CHECK(nabbit_option_get(NABBIT_VOLUME) == 50);
    click(696, 572); // Reset selected
    CHECK(nabbit_option_get(NABBIT_VOLUME) == 100);
    click(866, 281);
    CHECK(nabbit_option_get(NABBIT_BACKGROUND_MUTE));
    click(100, 276); // Gamepad
    click(666, 258); // B in the diagram
    key(SDL_SCANCODE_DOWN);
    key(SDL_SCANCODE_RETURN);
    button(joystick, SDL_GAMEPAD_BUTTON_EAST, true);
    CHECK(nabbit_gamepad_binding(pad_id, 1) == SDL_GAMEPAD_BUTTON_EAST + 1);
    button(joystick, SDL_GAMEPAD_BUTTON_EAST, false);
    CHECK(nabbit_settings_ui_active());
    click(845, 572); // Back
    CHECK(!nabbit_settings_ui_active());
}

int main(void)
{
    nabbit_options_load();
    nabbit_controls_init();
    nabbit_language_setting_load(0x7fff);
    nabbit_language_init(0x7fff, "en-US");
    CHECK(SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"));
    CHECK(SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "NABBIT_PAD", "Nabbit settings virtual",
                                     true));
    CHECK(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD));
    SDL_VirtualJoystickDesc pad_description;
    SDL_INIT_INTERFACE(&pad_description);
    pad_description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    pad_description.name = "Nabbit settings virtual  ·  手柄接收器 ## 01";
    // A virtual device can advertise even a first-party vendor and product pair
    pad_description.vendor_id = 0x045e;
    pad_description.product_id = 0x0b12;
    pad_description.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    pad_description.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    SDL_JoystickID pad_id = SDL_AttachVirtualJoystick(&pad_description);
    CHECK(pad_id);
    SDL_Joystick *joystick = SDL_OpenJoystick(pad_id);
    CHECK(joystick);
    nabbit_gamepad_init();
    CHECK(nabbit_gamepad_model(pad_id) == NABBIT_PAD_GENERIC);
    window = SDL_CreateWindow("Nabbit settings panel test", 960, 640, SDL_WINDOW_RESIZABLE);
    CHECK(window);
    nabbit_window_controls_init(window, release_input);
    CHECK(strstr(SDL_GetWindowTitle(window), "F10"));
    nabbit_status_init(window);
    char path[8192], next[8192];
    unsigned face;
    CHECK(desktop_device_font(0, path, sizeof path, &face) && *path);
#ifdef _WIN32
    CHECK(face == 0 && !desktop_device_font(1, path, sizeof path, &face));
#else
    CHECK(face == 2);
    CHECK(desktop_device_font(1, path, sizeof path, &face) && face == 0);
#endif
    CHECK(!desktop_device_font(0, path, 1, &face));
    CHECK(!desktop_device_font(2, path, sizeof path, &face));
    CHECK(!nabbit_screenshot_pending());
    key(SDL_SCANCODE_F12);
    CHECK(nabbit_screenshot_pending() && !nabbit_screenshot_take(NULL, 0));
    CHECK(nabbit_screenshot_take(path, sizeof path) && strstr(path, "screenshots/screen-"));
    const char *shot = strrchr(path, '/') + 1;
    unsigned long pid;
    unsigned index;
    int end = 0;
    CHECK(sscanf(shot, "screen-%*8[0-9]-%*6[0-9]-%*3[0-9]-%lu-%u.png%n", &pid, &index, &end) == 2);
    CHECK(end && !shot[end] && pid == desktop_process_id() && index == 1);
    CHECK(!nabbit_screenshot_pending());
    nabbit_screenshot_request();
    CHECK(nabbit_screenshot_take(next, sizeof next) && strcmp(path, next));
    key(SDL_SCANCODE_PAUSE);
    CHECK(nabbit_pause_requested());
    key(SDL_SCANCODE_PAUSE);
    CHECK(!nabbit_pause_requested());
#ifdef _WIN32
    HWND hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                       SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    CHECK(hwnd && !GetMenu(hwnd));
    CHECK(FindResource(NULL, MAKEINTRESOURCE(1), RT_GROUP_ICON));
    CHECK(GetClassLongPtrW(hwnd, GCLP_HICON));
#endif
    key(SDL_SCANCODE_F10);
    CHECK(releases && nabbit_settings_ui_active());
    int windows;
    SDL_Window **all = SDL_GetWindows(&windows);
    CHECK(all && windows == 1 && all[0] == window);
    SDL_free(all);
    key(SDL_SCANCODE_RIGHT);
    CHECK(nabbit_option_get(NABBIT_KEYBOARD_PLAYER) == 2);
    button(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    CHECK(nabbit_option_get(NABBIT_KEYBOARD_PLAYER) == 3);
    button(joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
    for (int i = 0; i < 7; ++i)
        key(SDL_SCANCODE_DOWN);
    CHECK(nabbit_controls_binding(0, 0) == SDL_SCANCODE_L);
    CHECK(nabbit_controls_binding(0, 1) == -SDL_BUTTON_RIGHT);
    key(SDL_SCANCODE_RETURN);
    unsigned before_shortcuts = releases;
    key(SDL_SCANCODE_F10);
    key(SDL_SCANCODE_F11);
    key(SDL_SCANCODE_F12);
    key(SDL_SCANCODE_PAUSE);
    CHECK(releases == before_shortcuts);
    CHECK(nabbit_settings_ui_active() && !nabbit_screenshot_pending() && !nabbit_pause_requested());
    key(SDL_SCANCODE_Z);
    CHECK(nabbit_controls_binding(0, 0) == SDL_SCANCODE_Z);
    key(SDL_SCANCODE_DELETE);
    CHECK(!nabbit_controls_binding(0, 0));
    key(SDL_SCANCODE_HOME);
    CHECK(nabbit_controls_binding(0, 0) == SDL_SCANCODE_L);

    // Reset the secondary slot independently, then restore both slots from disk
    key(SDL_SCANCODE_UP);
    key(SDL_SCANCODE_RIGHT);
    key(SDL_SCANCODE_DOWN);
    key(SDL_SCANCODE_RETURN);
    key(SDL_SCANCODE_T);
    CHECK(nabbit_controls_binding(0, 0) == SDL_SCANCODE_L);
    CHECK(nabbit_controls_binding(0, 1) == SDL_SCANCODE_T);
    key(SDL_SCANCODE_HOME);
    nabbit_controls_init();
    CHECK(nabbit_controls_binding(0, 0) == SDL_SCANCODE_L);
    CHECK(nabbit_controls_binding(0, 1) == -SDL_BUTTON_RIGHT);
    key(SDL_SCANCODE_TAB);
    key(SDL_SCANCODE_DOWN);
    key(SDL_SCANCODE_RETURN);
    button(joystick, SDL_GAMEPAD_BUTTON_NORTH, true);
    CHECK(nabbit_gamepad_binding(pad_id, 0) == SDL_GAMEPAD_BUTTON_NORTH + 1);
    button(joystick, SDL_GAMEPAD_BUTTON_NORTH, false);
    button(joystick, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
    button(joystick, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, false);
    key(SDL_SCANCODE_LEFT);
    CHECK(nabbit_option_get(NABBIT_VOLUME) == 95);
    key(SDL_SCANCODE_TAB);
    key(SDL_SCANCODE_RETURN);
    CHECK(nabbit_option_get(NABBIT_SHOW_FPS));
    key(SDL_SCANCODE_HOME);
    CHECK(!nabbit_option_get(NABBIT_SHOW_FPS));
    key(SDL_SCANCODE_TAB);
    key(SDL_SCANCODE_TAB);
    key(SDL_SCANCODE_LEFT);
    CHECK(!strcmp(nabbit_language_setting(), "zh-Hans")); // skip unsupported pt-BR
    CHECK(!strcmp(nabbit_language_code(), "en-US"));
    nabbit_language_setting_load(0x7fff);
    nabbit_language_init(0x7fff, nabbit_language_setting());
    CHECK(!strcmp(nabbit_language_code(), "zh-Hans"));
    key(SDL_SCANCODE_RIGHT);
    CHECK(!strcmp(nabbit_language_setting(), "auto"));
    key(SDL_SCANCODE_F12);
    CHECK(nabbit_screenshot_take(path, sizeof path) && nabbit_settings_ui_active());
    key(SDL_SCANCODE_F10);
    CHECK(!nabbit_settings_ui_active());
    test_pointer(joystick, pad_id);
    controller_pending = true;
    CHECK(nabbit_settings_ui_controller_update());
    CHECK(nabbit_settings_ui_active());
    key(SDL_SCANCODE_TAB);
    key(SDL_SCANCODE_RIGHT);
    CHECK(nabbit_option_get(NABBIT_KEYBOARD_PLAYER) == 4);
    controller_pending = false;
    nabbit_settings_ui_controller_update();
    nabbit_settings_ui_update(true);
    CHECK(!nabbit_settings_ui_active() && !controller_canceled);
    controller_pending = true;
    nabbit_settings_ui_controller_update();
    key(SDL_SCANCODE_ESCAPE);
    CHECK(!controller_pending && controller_canceled == 1 && !nabbit_settings_ui_active());
    CHECK(SDL_SetWindowSize(window, 640, 480));
    SDL_SyncWindow(window);
    SDL_Event changed = {.type = SDL_EVENT_WINDOW_RESIZED};
    changed.window.windowID = SDL_GetWindowID(window);
    nabbit_window_controls_event(&changed);
    nabbit_window_controls_quit();
    nabbit_status_quit();
    char saved[32];
    CHECK(nabbit_settings_get("window.width", saved, sizeof saved) && !strcmp(saved, "640"));
    CHECK(nabbit_settings_get("window.height", saved, sizeof saved) && !strcmp(saved, "480"));
#ifdef _WIN32
    CHECK(GetMenu(hwnd) == NULL);
#endif
    SDL_DestroyWindow(window);
    nabbit_gamepad_quit();
    CHECK(SDL_DetachVirtualJoystick(pad_id));
    SDL_CloseJoystick(joystick);
    SDL_Quit();
    puts("ImGui settings, controller prompts, deferred language and geometry passed");
    return 0;
}
