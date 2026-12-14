#include "host_error.h"
#include "host_files.h"
#include <stdio.h>
#include <string.h>

#include "language.h"
#include "language_setting.h"
#include "settings.h"

static char selected[8] = "auto";

const char *const nabbit_language_labels[NABBIT_APPLICATION_LANGUAGE_COUNT + 1] = {
    "跟随系统 / System default",
    "English (US)",
    "English (UK)",
    "日本語",
    "Français (France)",
    "Deutsch",
    "Español (Latinoamérica)",
    "Español (España)",
    "Italiano",
    "Nederlands",
    "Français (Canada)",
    "Português (Portugal)",
    "Русский",
    "한국어",
    "繁體中文",
    "简体中文",
    "Português (Brasil)"};

int nabbit_language_setting_index(void)
{
    const char *code = nabbit_language_setting();
    if (!strcmp(code, "zh-CN"))
        code = "zh-Hans";
    if (!strcmp(code, "zh-TW"))
        code = "zh-Hant";
    for (int i = 0; i < NABBIT_APPLICATION_LANGUAGE_COUNT; ++i)
        if (!strcmp(code, nabbit_language_codes[nabbit_application_languages[i]]))
            return i + 1;
    return 0;
}

static bool valid(const char *code, uint32_t supported)
{
    return code
           && (!strcmp(code, "auto")
               || nabbit_language_available(nabbit_language_find(code), supported));
}

static bool load_legacy(uint32_t supported)
{
    HostChar root[HOST_PATH_CAP], path[HOST_PATH_CAP];
    if (!host_user_root(root, HOST_PATH_CAP)
        || !host_child_path(path, HOST_PATH_CAP, root, HOST_PATH("language.txt"))) {
        fprintf(stderr, "[language] cannot locate preference (host error %lu); using auto\n",
                host_error_code());
        return false;
    }
    uint64_t size;
    HostFile file = host_open_read(path, &size);
    if (file == HOST_INVALID_FILE) {
        if (!host_file_missing())
            fprintf(stderr, "[language] cannot read preference (host error %lu); using auto\n",
                    host_error_code());
        return false;
    }
    char data[64] = {0};
    bool ok = size < sizeof data - 1 && host_read_exact(file, data, (size_t)size);
    host_close_file(file);
    if (ok && memchr(data, 0, size))
        ok = false;
    char *start = data;
    if (size >= 3 && !memcmp(start, "\xef\xbb\xbf", 3))
        start += 3;
    start += strspn(start, " \t\r\n");
    size_t length = strlen(start);
    while (length && strchr(" \t\r\n", start[length - 1]))
        start[--length] = 0;
    if (ok && valid(start, supported)) {
        strcpy(selected, start);
        return true;
    }
    fprintf(stderr, "[language] invalid or unsupported legacy preference; using auto\n");
    return false;
}

void nabbit_language_setting_load(uint32_t supported)
{
    strcpy(selected, "auto");
    char value[NABBIT_SETTING_VALUE_CAP];
    if (!nabbit_settings_get("game.language", value, sizeof value)) {
        unsigned long error = host_error_code();
        if (error != HOST_MISSING) {
            fprintf(stderr, "[language] cannot read settings (host error %lu); using auto\n",
                    error);
            return;
        }
        if (!load_legacy(supported))
            return;
        if (!nabbit_settings_set_default("game.language", selected)) {
            fprintf(stderr,
                    "[language] cannot migrate preference (host error %lu); using legacy value\n",
                    host_error_code());
            return;
        }
        // Re-read a preference that another process may have set during migration
        if (!nabbit_settings_get("game.language", value, sizeof value))
            return;
    }
    if (valid(value, supported))
        strcpy(selected, value);
    else {
        strcpy(selected, "auto");
        fprintf(stderr, "[language] invalid or unsupported preference; using auto\n");
    }
}

const char *nabbit_language_setting(void)
{
    return selected;
}

bool nabbit_language_setting_save(const char *code, uint32_t supported)
{
    if (!valid(code, supported))
        return host_failure(HOST_INVALID);
    if (!nabbit_settings_set("game.language", code))
        return false;
    strcpy(selected, code);
    fprintf(stderr, "[language] saved %s for the next launch; current game=%s\n", code,
            nabbit_language_code());
    return true;
}
