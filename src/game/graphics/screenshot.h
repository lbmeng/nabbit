#pragma once

#include <stdbool.h>
#include <stddef.h>

void nabbit_screenshot_request(void);
bool nabbit_screenshot_pending(void);
bool nabbit_screenshot_take(char *path, size_t capacity);
