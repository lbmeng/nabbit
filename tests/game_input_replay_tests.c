#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "input_replay.h"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)

static InputReplay *read_text(const char *text, bool valid)
{
    FILE *stream = tmpfile();
    CHECK(stream && fputs(text, stream) >= 0 && !fseek(stream, 0, SEEK_SET));
    const char *error;
    InputReplay *replay = input_replay_read(stream, &error);
    fclose(stream);
    CHECK((replay != NULL) == valid && (error == NULL) == valid);
    return replay;
}

int main(void)
{
    InputReplay *replay =
        read_text("# start duration buttons\n2 3 0x41\n6 2 0x4000 # right\n", true);
    CHECK(input_replay_players(replay) == 1);
    CHECK(input_replay_buttons(replay, 0) == 0);
    CHECK(input_replay_buttons(replay, 2) == 0x41);
    CHECK(input_replay_buttons(replay, 4) == 0x41);
    CHECK(input_replay_buttons(replay, 5) == 0);
    CHECK(input_replay_buttons(replay, 6) == 0x4000);
    CHECK(input_replay_buttons(replay, 8) == 0);
    CHECK(input_replay_buttons(replay, UINT64_MAX) == 0);
    CHECK(input_replay_buttons(replay, 3) == 0x41);
    input_replay_free(replay);
    replay = read_text("2 3 1 1\n1 6 2 2\n6 2 4 1\n0 20 8 4\n", true);
    CHECK(input_replay_players(replay) == 0xb);
    CHECK(input_replay_player_buttons(replay, 1, 1) == 2);
    CHECK(input_replay_player_buttons(replay, 0, 1) == 0);
    CHECK(input_replay_player_buttons(replay, 0, 3) == 1);
    CHECK(input_replay_player_buttons(replay, 1, 6) == 2);
    CHECK(input_replay_player_buttons(replay, 0, 6) == 4);
    CHECK(input_replay_player_buttons(replay, 1, 7) == 0);
    CHECK(input_replay_player_buttons(replay, 3, 19) == 8);
    CHECK(input_replay_player_buttons(replay, 3, 20) == 0);
    CHECK(input_replay_player_buttons(replay, 2, 3) == 0);
    CHECK(input_replay_player_buttons(replay, 4, 3) == 0);
    CHECK(input_replay_player_buttons(replay, 0, 2) == 1);
    CHECK(input_replay_player_buttons(replay, 1, 2) == 2);
    input_replay_free(replay);
    replay = read_text("0 1 0 3\n", true);
    CHECK(input_replay_players(replay) == 4);
    input_replay_free(replay);
    replay = read_text("", true);
    CHECK(input_replay_players(replay) == 1);
    input_replay_free(replay);
    read_text("1 0 1\n", false);
    read_text("1 1 0x10000\n", false);
    read_text("1 3 1\n3 2 2\n", false);
    read_text("0xffffffffffffffff 1 1\n", false);
    read_text("1 1 -1\n", false);
    read_text("1 1 1 garbage\n", false);
    read_text("1 1 1 0\n", false);
    read_text("1 1 1 5\n", false);
    read_text("1 1 1 2 extra\n", false);
    read_text("1 3 1 2\n3 2 2 2\n", false);
    puts("Input replay holds buttons for exact frame spans and rejects invalid scripts");
    return 0;
}
