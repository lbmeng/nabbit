#pragma once

#include <SDL3/SDL.h>

enum { STATUS_INSET = 8, STATUS_WIDTH = 360, STATUS_FONT_SIZE = 16, STATUS_TEXT_CAP = 160 };

void status_overlay_init(SDL_Window *window);
// Passing NULL hides the overlay without destroying it
void status_overlay_show(const char *text);
void status_overlay_quit(void);
