#include "host_error.h"
#include "host_mutex.h"
#include <errno.h>
#include <limits.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "options.h"
#include "settings.h"

const NabbitOptionInfo nabbit_option_info[NABBIT_OPTION_COUNT] = {
    {"input.keyboard_player", 1, 1, 4},
    {"input.deadzone", 3000, 0, 30000},
    {"input.rumble", 100, 0, 100},
    {"audio.volume", 100, 0, 100},
    {"audio.background_mute", 0, 0, 1},
    {"audio.channels", 2, 2, 6},
    {"window.pause_background", 0, 0, 1},
    {"window.show_fps", 0, 0, 1},
    {"graphics.vsync", 1, 0, 1},
    {"graphics.msaa", 1, 1, 8},
    {"graphics.fxaa", 0, 0, 1},
    {"graphics.anisotropy", 1, 1, 16},
    {"graphics.resolution", 1080, 720, 2160},
    {"window.fullscreen", 0, 0, 1},
    {"window.x", -32768, -32768, 32767},
    {"window.y", -32768, -32768, 32767},
    {"window.width", 1280, 320, 8192},
    {"window.height", 720, 240, 8192},
};
static atomic_int values[NABBIT_OPTION_COUNT];
static HostMutex audio_lock = HOST_MUTEX_INIT;
static char audio_device[NABBIT_SETTING_VALUE_CAP];
static atomic_bool host_focused = true;

bool nabbit_option_valid(NabbitOption option, int value)
{
    if ((unsigned)option >= NABBIT_OPTION_COUNT)
        return false;
    const NabbitOptionInfo *info = &nabbit_option_info[option];
    if (value < info->minimum || value > info->maximum)
        return false;
    switch (option) {
    case NABBIT_AUDIO_CHANNELS:
        return value == 2 || value == 6;
    case NABBIT_MSAA:
        return value == 1 || value == 2 || value == 4 || value == 8;
    case NABBIT_ANISOTROPY:
        return value == 1 || value == 2 || value == 4 || value == 8 || value == 16;
    case NABBIT_RESOLUTION:
        return value == 720 || value == 900 || value == 1080 || value == 1440 || value == 2160;
    default:
        return true;
    }
}

void nabbit_options_load(void)
{
    char text[NABBIT_SETTING_VALUE_CAP];
    bool reported = false;
    for (unsigned option = 0; option < NABBIT_OPTION_COUNT; ++option) {
        const NabbitOptionInfo *info = &nabbit_option_info[option];
        int selected = info->default_value;
        if (nabbit_settings_get(info->key, text, sizeof text)) {
            char *end;
            errno = 0;
            long value = strtol(text, &end, 10);
            if (errno || !*text || *end || value < INT_MIN || value > INT_MAX
                || !nabbit_option_valid(option, (int)value))
                fprintf(stderr, "[settings] invalid %s; using %d\n", info->key, selected);
            else
                selected = (int)value;
        } else if (host_error_code() != HOST_MISSING && !reported) {
            fprintf(stderr, "[settings] cannot load options (host error %lu); using defaults\n",
                    host_error_code());
            reported = true;
        }
        atomic_store(&values[option], selected);
    }
    if (!nabbit_settings_get("audio.device", text, sizeof text))
        text[0] = 0;
    host_lock(&audio_lock);
    memcpy(audio_device, text, strlen(text) + 1);
    host_unlock(&audio_lock);
}

int nabbit_option_get(NabbitOption option)
{
    return (unsigned)option < NABBIT_OPTION_COUNT ? atomic_load(&values[option]) : 0;
}

bool nabbit_option_set(NabbitOption option, int value)
{
    if (!nabbit_option_valid(option, value))
        return host_failure(HOST_INVALID);
    char text[32];
    snprintf(text, sizeof text, "%d", value);
    if (!nabbit_settings_set(nabbit_option_info[option].key, text))
        return false;
    atomic_store(&values[option], value);
    return true;
}

void nabbit_audio_device_get(char *name, size_t capacity)
{
    if (!name || !capacity)
        return;
    host_lock(&audio_lock);
    snprintf(name, capacity, "%s", audio_device);
    host_unlock(&audio_lock);
}

bool nabbit_audio_device_set(const char *name)
{
    if (!nabbit_settings_set("audio.device", name))
        return false;
    host_lock(&audio_lock);
    memcpy(audio_device, name, strlen(name) + 1);
    host_unlock(&audio_lock);
    return true;
}

void nabbit_options_focus(bool focused)
{
    atomic_store(&host_focused, focused);
}

float nabbit_audio_gain(void)
{
    if (nabbit_option_get(NABBIT_BACKGROUND_MUTE) && !atomic_load(&host_focused))
        return 0;
    return (float)nabbit_option_get(NABBIT_VOLUME) / 100;
}
