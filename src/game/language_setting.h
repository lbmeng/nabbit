#pragma once

#include <stdbool.h>
#include <stdint.h>

void nabbit_language_setting_load(uint32_t supported);
const char *nabbit_language_setting(void);
bool nabbit_language_setting_save(const char *code, uint32_t supported);
