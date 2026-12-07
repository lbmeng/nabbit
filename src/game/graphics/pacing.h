#pragma once

#include <stdint.h>

typedef struct {
    uint64_t next_ns;
    uint64_t period_ns;
} PresentClock;

static inline uint64_t present_deadline(PresentClock *clock, uint64_t now_ns, int interval)
{
    if (interval <= 0) {
        *clock = (PresentClock){0};
        return now_ns;
    }
    uint64_t period = UINT64_C(1000000000) * (unsigned)interval / 60;
    uint64_t target = clock->next_ns;
    // Discard old deadlines after a long load or a presentation interval change
    if (clock->period_ns != period || (now_ns > target && now_ns - target > 3 * period))
        target = now_ns;
    clock->period_ns = period;
    clock->next_ns = target + period;
    return target > now_ns ? target : now_ns;
}
