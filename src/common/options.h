#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    NABBIT_KEYBOARD_PLAYER,
    NABBIT_DEADZONE,
    NABBIT_RUMBLE,
    NABBIT_VOLUME,
    NABBIT_BACKGROUND_MUTE,
    NABBIT_AUDIO_CHANNELS,
    NABBIT_PAUSE_BACKGROUND,
    NABBIT_SHOW_FPS,
    NABBIT_VSYNC,
    NABBIT_MSAA,
    NABBIT_FXAA,
    NABBIT_ANISOTROPY,
    NABBIT_RESOLUTION,
    NABBIT_FULLSCREEN,
    NABBIT_WINDOW_X,
    NABBIT_WINDOW_Y,
    NABBIT_WINDOW_WIDTH,
    NABBIT_WINDOW_HEIGHT,
    NABBIT_OPTION_COUNT
} NabbitOption;

typedef struct {
    const char *key;
    int default_value, minimum, maximum;
} NabbitOptionInfo;

extern const NabbitOptionInfo nabbit_option_info[NABBIT_OPTION_COUNT];
// Load before starting the guest or renderer threads
void nabbit_options_load(void);
int nabbit_option_get(NabbitOption option);
bool nabbit_option_valid(NabbitOption option, int value);
bool nabbit_option_set(NabbitOption option, int value);
void nabbit_audio_device_get(char *name, size_t capacity);
bool nabbit_audio_device_set(const char *name);
void nabbit_options_focus(bool focused);
float nabbit_audio_gain(void);
