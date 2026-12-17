#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "input_replay.h"

enum { MAX_SPANS = 4096, MAX_LINES = 65536 };
typedef struct {
    uint64_t first, end, buttons;
    unsigned player;
} InputSpan;
struct InputReplay {
    InputSpan spans[MAX_SPANS];
    size_t count, cursor[INPUT_REPLAY_PLAYERS];
    uint64_t last_frame[INPUT_REPLAY_PLAYERS];
    unsigned players;
};

static char *skip_space(char *text)
{
    while (isspace((unsigned char)*text))
        ++text;
    return text;
}

static bool number(char **text, uint64_t *value)
{
    char *start = skip_space(*text), *end;
    if (!isdigit((unsigned char)*start))
        return false;
    errno = 0;
    *value = strtoull(start, &end, 0);
    if (errno || end == start || (*end && !isspace((unsigned char)*end)))
        return false;
    *text = end;
    return true;
}

InputReplay *input_replay_read(FILE *stream, const char **error)
{
    InputReplay *replay = calloc(1, sizeof *replay);
    if (!replay) {
        *error = "cannot allocate input replay";
        return NULL;
    }
    char line[256];
    unsigned lines = 0;
    uint64_t end_frames[INPUT_REPLAY_PLAYERS] = {0};
    *error = NULL;
    while (fgets(line, sizeof line, stream)) {
        if (++lines > MAX_LINES || (!strchr(line, '\n') && !feof(stream))) {
            *error = "input replay line limit exceeded";
            break;
        }
        char *text = skip_space(line);
        if (!*text || *text == '#')
            continue;
        uint64_t first, duration, buttons, player = 1;
        if (!number(&text, &first) || !number(&text, &duration) || !number(&text, &buttons)) {
            *error = "expected start frame, duration and button mask";
            break;
        }
        text = skip_space(text);
        if (*text && *text != '#' && !number(&text, &player)) {
            *error = "expected optional player number from 1 to 4";
            break;
        }
        if (!player || player > INPUT_REPLAY_PLAYERS
            || (*skip_space(text) && *skip_space(text) != '#')) {
            *error = "invalid input replay player or trailing data";
            break;
        }
        --player;
        if (!duration || duration > UINT64_MAX - first || (buttons & ~UINT64_C(0xffff))
            || first < end_frames[player]) {
            *error = "input replay spans overlap or contain invalid values";
            break;
        }
        if (replay->count == MAX_SPANS) {
            *error = "too many input replay spans";
            break;
        }
        replay->spans[replay->count++] =
            (InputSpan){first, first + duration, buttons, (unsigned)player};
        end_frames[player] = first + duration;
        replay->players |= 1u << player;
    }
    if (!*error && ferror(stream))
        *error = "cannot read input replay";
    if (*error) {
        free(replay);
        return NULL;
    }
    return replay;
}

uint64_t input_replay_buttons(InputReplay *replay, uint64_t frame)
{
    return input_replay_player_buttons(replay, 0, frame);
}

uint64_t input_replay_player_buttons(InputReplay *replay, unsigned player, uint64_t frame)
{
    if (player >= INPUT_REPLAY_PLAYERS)
        return 0;
    if (frame < replay->last_frame[player])
        replay->cursor[player] = 0;
    replay->last_frame[player] = frame;
    size_t *cursor = &replay->cursor[player];
    while (*cursor < replay->count) {
        InputSpan *span = &replay->spans[*cursor];
        if (span->player == player && frame < span->end)
            break;
        ++*cursor;
    }
    if (*cursor == replay->count)
        return 0;
    InputSpan *span = &replay->spans[*cursor];
    return frame >= span->first ? span->buttons : 0;
}

unsigned input_replay_players(const InputReplay *replay)
{
    return replay->players ? replay->players : 1;
}

void input_replay_free(InputReplay *replay)
{
    free(replay);
}
