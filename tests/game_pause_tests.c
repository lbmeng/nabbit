#include <stdio.h>
#include <stdlib.h>

#include "pause.h"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)
static uint64_t now = UINT64_C(1000000000), frozen;
static unsigned frames;
static bool quit;

uint64_t plat_now_ns(void)
{
    return now;
}
void plat_sleep_until_ns(uint64_t deadline)
{
    if (now < deadline)
        now = deadline;
}

static void present(void *texture)
{
    CHECK(texture == &frames && nabbit_pause_held());
    CHECK(nabbit_pause_clock_ns() == frozen);
    now += 3000000;
    CHECK(nabbit_pause_clock_ns() == frozen);
    ++frames;
    if (quit)
        nabbit_pause_shutdown();
    else if (frames == 1) {
        nabbit_pause_request(NABBIT_PAUSE_REASON_MANUAL, false);
        CHECK(nabbit_pause_requested());
    } else if (frames == 3)
        nabbit_pause_request(NABBIT_PAUSE_REASON_BACKGROUND, false);
}

int main(void)
{
    CHECK(nabbit_pause_clock_ns() == now && !nabbit_pause_held());
    nabbit_pause_request(NABBIT_PAUSE_REASON_MANUAL, true);
    nabbit_pause_request(NABBIT_PAUSE_REASON_BACKGROUND, true);
    nabbit_pause_frame(true, present, &frames);
    CHECK(nabbit_pause_requested() && !frames && !nabbit_pause_held());
    now += 1000000;
    frozen = nabbit_pause_clock_ns();
    nabbit_pause_frame(false, present, &frames);
    CHECK(frames == 3 && !nabbit_pause_requested() && !nabbit_pause_held());
    CHECK(nabbit_pause_clock_ns() == frozen);
    now += 7000000;
    CHECK(nabbit_pause_clock_ns() == frozen + 7000000);
    frozen = nabbit_pause_clock_ns();
    nabbit_pause_request(NABBIT_PAUSE_REASON_MANUAL, true);
    quit = true;
    nabbit_pause_frame(false, present, &frames);
    CHECK(frames == 4 && !nabbit_pause_requested() && !nabbit_pause_held());
    CHECK(nabbit_pause_clock_ns() == frozen);
    nabbit_pause_request(NABBIT_PAUSE_REASON_BACKGROUND, true);
    nabbit_pause_frame(false, present, &frames);
    CHECK(frames == 4 && !nabbit_pause_requested());
    puts("Pause deferral, independent reasons, frozen clock and exit verified");
    return 0;
}
