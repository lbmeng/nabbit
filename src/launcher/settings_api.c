#include "settings.h"

__declspec(dllexport) bool nabbit_setting_get(const char *key, char *value, size_t capacity)
{
    return nabbit_settings_get(key, value, capacity);
}

__declspec(dllexport) bool nabbit_setting_set(const char *key, const char *value)
{
    return nabbit_settings_set(key, value);
}
