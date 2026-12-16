// Synthetic module metadata for host tests, with no game instructions or hashes
#pragma once
#include <stdint.h>

typedef struct {
    const char *name;
    uint32_t base, size, init;
    unsigned char digest[32];
    uint32_t text_off, ro_off, data_off;
} GameModule;

static const GameModule game_modules[] = {
    {"main", 0x200000u, 0x3000u, 0, {0}, 0, 0x1000u, 0x2000u},
    {"sdk", 0x2400000u, 0x3000u, 0, {0}, 0, 0x1000u, 0x2000u},
};
#define GAME_ATTACH_READABLE_EVENT 0x2400100u
#define GAME_START 0x2400000u
#define GAME_STACK_SIZE 0x100000u
#define GAME_THREAD_PRIORITY 44
#define GAME_DISPLAY_VERSION "fixture"
