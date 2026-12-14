#pragma once

#include <stdbool.h>
#include <stddef.h>

#define NABBIT_SETTINGS_FILE "settings.ini"
enum { NABBIT_SETTINGS_FILE_CAP = 65536 };
enum { NABBIT_SETTING_KEY_CAP = 64, NABBIT_SETTING_VALUE_CAP = 1024 };

// Values are UTF-8 strings without control characters or surrounding whitespace
// Failures report a Windows error and leave the caller's output unchanged
// Missing keys report ERROR_NOT_FOUND; unsupported schemas cannot be modified
bool nabbit_settings_get(const char *key, char *value, size_t capacity);
bool nabbit_settings_set(const char *key, const char *value);
typedef struct {
    const char *key, *value;
} NabbitSetting;
bool nabbit_settings_set_many(const NabbitSetting *changes, size_t count);
// Atomically replace an observed value; NULL expects a missing key
// A concurrent change reports ERROR_RETRY without modifying the document
bool nabbit_settings_compare_exchange(const char *key, const char *expected, const char *value);

// Initialize a missing key without replacing another process's selection
bool nabbit_settings_set_default(const char *key, const char *value);
