#pragma once

#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

#include "gamepad.h"

enum SettingsRow {
    ROW_KEY_PLAYER,
    ROW_DEADZONE,
    ROW_RUMBLE,
    ROW_DEVICE,
    ROW_PAD_PLAYER,
    ROW_KEY_ACTION,
    ROW_KEY_SLOT,
    ROW_KEY_BIND,
    ROW_KEY_RESET,
    ROW_PAD_ACTION,
    ROW_PAD_BIND,
    ROW_PAD_RESET,
    ROW_VOLUME,
    ROW_MUTE,
    ROW_CHANNELS,
    ROW_AUDIO_DEVICE,
    ROW_FPS,
    ROW_MSAA,
    ROW_ANISO,
    ROW_VSYNC,
    ROW_RESOLUTION,
    ROW_FXAA,
    ROW_PAUSE_BACKGROUND,
    ROW_PAUSE,
    ROW_FULLSCREEN,
    ROW_SCREENSHOT,
    ROW_LANGUAGE,
    ROW_SHOTS,
    ROW_LOGS,
    ROW_COUNT,
};

enum SettingsCapture { CAPTURE_NONE, CAPTURE_KEY, CAPTURE_PAD };
enum SettingsKind { CHOICE, LEVEL, TOGGLE, BINDING, ACTION };

typedef struct {
    const char *label, *help;
    enum SettingsKind kind;
    bool disabled, resettable;
    int value, maximum, step;
    char text[192];
} SettingsItem;

typedef struct {
    SettingsItem items[ROW_COUNT];
    int row;
    NabbitPadModel model;
    int inputs[16];
    enum SettingsCapture capture;
    bool failed, gamepad;
    unsigned min_players, max_players, player_mask;
} SettingsPanel;

enum SettingsAction {
    MENU_NONE,
    MENU_SELECT,
    MENU_PREVIOUS,
    MENU_NEXT,
    MENU_ACTIVATE,
    MENU_LEVEL,
    MENU_PAD_ACTION,
    MENU_CLEAR,
    MENU_RESET,
    MENU_CLOSE,
};

typedef struct {
    enum SettingsAction action;
    int row, value;
} SettingsCommand;

int nabbit_panel_category(int row, int direction);
void nabbit_panel_event(SDL_Window *window, const SDL_Event *event);
SettingsCommand nabbit_panel_update(SDL_Window *window, const SettingsPanel *panel);
void nabbit_panel_hide(void);
void nabbit_panel_quit(void);

#ifdef __cplusplus
}
#endif
