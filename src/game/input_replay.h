#pragma once

#include <stdint.h>
#include <stdio.h>

typedef struct InputReplay InputReplay;

InputReplay *input_replay_read(FILE *stream, const char **error);
uint64_t input_replay_buttons(InputReplay *replay, uint64_t frame);
void input_replay_free(InputReplay *replay);
