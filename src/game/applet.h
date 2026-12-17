#pragma once

#include <stdbool.h>

void nabbit_applet_controller_poll(void);
bool nabbit_applet_controller_request(unsigned *minimum, unsigned *maximum);
void nabbit_applet_controller_cancel(void);
