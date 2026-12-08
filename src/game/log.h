#pragma once

#include <stdbool.h>
#include <wchar.h>

enum { NABBIT_LOG_ERROR_CAP = 1024 };

bool nabbit_log_init(wchar_t error[NABBIT_LOG_ERROR_CAP]);
