#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { NABBIT_LANGUAGE_COUNT = 18, NABBIT_APPLICATION_LANGUAGE_COUNT = 16 };
extern const char nabbit_language_codes[NABBIT_LANGUAGE_COUNT][8];
extern const int nabbit_application_languages[NABBIT_APPLICATION_LANGUAGE_COUNT];

int nabbit_language_find(const char *code);
bool nabbit_language_available(int language, uint32_t supported);
int nabbit_language_resolve(const char *locale, uint32_t supported);
// Initialize before guest threads start; menu changes apply on the next launch
void nabbit_language_init(uint32_t supported, const char *preference);
const char *nabbit_language_code(void);
uint32_t nabbit_language_mask(void);
