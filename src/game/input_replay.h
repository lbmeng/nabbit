#pragma once

#include <stdint.h>
#include <stdio.h>

typedef struct InputReplay InputReplay;
enum { INPUT_REPLAY_PLAYERS = 4 };

InputReplay *input_replay_read(FILE *stream, const char **error);
uint64_t input_replay_buttons(InputReplay *replay, uint64_t frame);
uint64_t input_replay_player_buttons(InputReplay *replay, unsigned player, uint64_t frame);
unsigned input_replay_players(const InputReplay *replay);
void input_replay_free(InputReplay *replay);
