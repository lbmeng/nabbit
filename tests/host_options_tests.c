#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "options.h"
#include "settings.h"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)

int main(int argc, char **argv)
{
    nabbit_options_load();
    if (argc > 1 && !strcmp(argv[1], "future")) {
        CHECK(nabbit_option_get(NABBIT_VOLUME) == 100);
        CHECK(!nabbit_option_set(NABBIT_VOLUME, 10) && GetLastError() == ERROR_REVISION_MISMATCH);
        CHECK(nabbit_option_get(NABBIT_VOLUME) == 100);
        CHECK(!nabbit_audio_device_set("unavailable"));
        return 0;
    }
    for (unsigned i = 0; i < NABBIT_OPTION_COUNT; ++i)
        CHECK(nabbit_option_get(i) == nabbit_option_info[i].default_value);
    CHECK(nabbit_settings_set("future.retained", "keep"));
    CHECK(nabbit_option_set(NABBIT_VOLUME, 25));
    CHECK(!nabbit_option_set(NABBIT_VOLUME, 101) && nabbit_option_get(NABBIT_VOLUME) == 25);
    CHECK(!nabbit_option_set(NABBIT_MSAA, 3));
    CHECK(!nabbit_option_set(NABBIT_AUDIO_CHANNELS, 4));
    CHECK(!nabbit_option_set(NABBIT_RESOLUTION, 1000));
    CHECK(!nabbit_option_set(NABBIT_OPTION_COUNT, 0));
    CHECK(nabbit_option_set(NABBIT_MSAA, 4));
    CHECK(nabbit_audio_device_set("测试扬声器"));
    nabbit_options_load();
    CHECK(nabbit_option_get(NABBIT_VOLUME) == 25 && nabbit_option_get(NABBIT_MSAA) == 4);
    char device[128];
    nabbit_audio_device_get(device, sizeof device);
    CHECK(!strcmp(device, "测试扬声器"));
    CHECK(nabbit_settings_get("future.retained", device, sizeof device) && !strcmp(device, "keep"));
    CHECK(nabbit_settings_set("audio.volume", "999999999999999999999999"));
    CHECK(nabbit_settings_set("graphics.msaa", "3"));
    CHECK(nabbit_settings_set("graphics.vsync", "1junk"));
    nabbit_options_load();
    CHECK(nabbit_option_get(NABBIT_VOLUME) == 100 && nabbit_option_get(NABBIT_MSAA) == 1);
    CHECK(nabbit_option_get(NABBIT_VSYNC) == 1);
    CHECK(nabbit_settings_get("graphics.msaa", device, sizeof device) && !strcmp(device, "3"));
    puts("Game options: defaults, validation, persistence and failed-write isolation passed");
    return 0;
}
