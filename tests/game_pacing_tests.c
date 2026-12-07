#include <stdio.h>
#include <stdlib.h>

#include "graphics/pacing.h"

#define CHECK(test)                                            \
    do {                                                       \
        if (!(test)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #test); \
            exit(1);                                           \
        }                                                      \
    } while (0)

int main(void)
{
    PresentClock clock = {0};
    uint64_t now = UINT64_C(1000000000), period = UINT64_C(1000000000) / 60;
    CHECK(present_deadline(&clock, now, 1) == now);
    for (unsigned frame = 1; frame <= 120; ++frame)
        CHECK(present_deadline(&clock, now + frame * period - 1000000, 1) == now + frame * period);
    now += 121 * period;
    // A short scheduling delay must not accumulate into the following frame
    CHECK(present_deadline(&clock, now + 1000000, 1) == now + 1000000);
    CHECK(present_deadline(&clock, now + period - 1000000, 1) == now + period);
    now += UINT64_C(10000000000);
    CHECK(present_deadline(&clock, now, 1) == now);
    CHECK(present_deadline(&clock, now + 1, 1) == now + period);
    CHECK(present_deadline(&clock, now + 2, 2) == now + 2);
    CHECK(present_deadline(&clock, now + 3, 2) == now + 2 + UINT64_C(1000000000) * 2 / 60);
    CHECK(present_deadline(&clock, now + 4, 0) == now + 4);
    CHECK(present_deadline(&clock, now + 5, 0) == now + 5);
    CHECK(present_deadline(&clock, now + 6, 1) == now + 6);
    puts("Presentation interval checks passed");
    return 0;
}
