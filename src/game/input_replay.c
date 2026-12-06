#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "input_replay.h"

enum { MAX_SPANS = 4096, MAX_LINES = 65536 };
typedef struct {
    uint64_t first, end, buttons;
} InputSpan;
struct InputReplay {
    InputSpan spans[MAX_SPANS];
    size_t count, cursor;
    uint64_t last_frame;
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
    *error = NULL;
    while (fgets(line, sizeof line, stream)) {
        if (++lines > MAX_LINES || (!strchr(line, '\n') && !feof(stream))) {
            *error = "input replay line limit exceeded";
            break;
        }
        char *text = skip_space(line);
        if (!*text || *text == '#')
            continue;
        uint64_t first, duration, buttons;
        if (!number(&text, &first) || !number(&text, &duration) || !number(&text, &buttons)
            || (*skip_space(text) && *skip_space(text) != '#')) {
            *error = "expected start frame, duration and button mask";
            break;
        }
        if (!duration || duration > UINT64_MAX - first || (buttons & ~UINT64_C(0xffff))
            || (replay->count && first < replay->spans[replay->count - 1].end)) {
            *error = "input replay spans overlap or contain invalid values";
            break;
        }
        if (replay->count == MAX_SPANS) {
            *error = "too many input replay spans";
            break;
        }
        replay->spans[replay->count++] = (InputSpan){first, first + duration, buttons};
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
    if (frame < replay->last_frame)
        replay->cursor = 0;
    replay->last_frame = frame;
    while (replay->cursor < replay->count && frame >= replay->spans[replay->cursor].end)
        ++replay->cursor;
    if (replay->cursor == replay->count)
        return 0;
    InputSpan *span = &replay->spans[replay->cursor];
    return frame >= span->first ? span->buttons : 0;
}

void input_replay_free(InputReplay *replay)
{
    free(replay);
}
