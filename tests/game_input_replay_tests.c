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
    CHECK(input_replay_buttons(replay, 0) == 0);
    CHECK(input_replay_buttons(replay, 2) == 0x41);
    CHECK(input_replay_buttons(replay, 4) == 0x41);
    CHECK(input_replay_buttons(replay, 5) == 0);
    CHECK(input_replay_buttons(replay, 6) == 0x4000);
    CHECK(input_replay_buttons(replay, 8) == 0);
    CHECK(input_replay_buttons(replay, UINT64_MAX) == 0);
    CHECK(input_replay_buttons(replay, 3) == 0x41);
    input_replay_free(replay);
    read_text("1 0 1\n", false);
    read_text("1 1 0x10000\n", false);
    read_text("1 3 1\n3 2 2\n", false);
    read_text("0xffffffffffffffff 1 1\n", false);
    read_text("1 1 -1\n", false);
    read_text("1 1 1 garbage\n", false);
    read_text("1 1 1 2\n", false);
    puts("Input replay holds buttons for exact frame spans and rejects invalid scripts");
    return 0;
}
