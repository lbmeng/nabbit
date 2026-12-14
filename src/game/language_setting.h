#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "language.h"

// Index zero selects the system default, followed by the application language order
extern const char *const nabbit_language_labels[NABBIT_APPLICATION_LANGUAGE_COUNT + 1];
int nabbit_language_setting_index(void);
void nabbit_language_setting_load(uint32_t supported);
const char *nabbit_language_setting(void);
bool nabbit_language_setting_save(const char *code, uint32_t supported);
