#include "settings.h"
#include "profiles.h"

#ifdef _WIN32
#define NABBIT_API __declspec(dllexport)
#else
#define NABBIT_API __attribute__((visibility("default")))
#endif

NABBIT_API bool nabbit_setting_get(const char *key, char *value, size_t capacity)
{
    return nabbit_settings_get(key, value, capacity);
}

NABBIT_API bool nabbit_setting_set(const char *key, const char *value)
{
    return nabbit_settings_set(key, value);
}

NABBIT_API bool nabbit_profiles_load(NabbitProfiles *output)
{
    return nabbit_load_profiles(output);
}
NABBIT_API bool nabbit_profile_create(const char *name)
{
    return nabbit_create_profile(name);
}
NABBIT_API bool nabbit_profile_select(const char *id)
{
    return nabbit_select_profile(id);
}
NABBIT_API bool nabbit_profile_rename(const char *id, const char *name)
{
    return nabbit_rename_profile(id, name);
}
