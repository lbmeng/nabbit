#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { NABBIT_PAUSE_REASON_MANUAL = 1, NABBIT_PAUSE_REASON_BACKGROUND = 2 };

void nabbit_pause_request(unsigned reason, bool enabled);
void nabbit_pause_shutdown(void);
bool nabbit_pause_requested(void);
bool nabbit_pause_held(void);
uint64_t nabbit_pause_clock_ns(void);
void nabbit_pause_frame(bool saving, void (*present)(void *), void *texture);
