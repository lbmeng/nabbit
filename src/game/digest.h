#pragma once

#include <stdbool.h>
#include <stddef.h>

enum { GAME_DIGEST_SIZE = 32 };

bool game_digest(const void *data, size_t size, unsigned char output[GAME_DIGEST_SIZE]);
