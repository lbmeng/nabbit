// Adapted from MHGURecomp's render-boundary pause and guest clock
#include <stdatomic.h>

#include "pause.h"
#include "rt.h"

static atomic_uint reasons;
static atomic_bool held, exiting;
static atomic_uint sequence;
static atomic_uint_fast64_t frozen, total;

void nabbit_pause_request(unsigned reason, bool enabled)
{
    reason &= NABBIT_PAUSE_REASON_MANUAL | NABBIT_PAUSE_REASON_BACKGROUND;
    if (enabled)
        atomic_fetch_or(&reasons, reason);
    else
        atomic_fetch_and(&reasons, ~reason);
}

void nabbit_pause_shutdown(void)
{
    atomic_store(&exiting, true);
    atomic_store(&reasons, 0);
}

bool nabbit_pause_requested(void)
{
    return !atomic_load(&exiting) && atomic_load(&reasons);
}
bool nabbit_pause_held(void)
{
    return atomic_load(&held);
}

uint64_t nabbit_pause_clock_ns(void)
{
    for (;;) {
        unsigned before = atomic_load_explicit(&sequence, memory_order_acquire);
        if (before & 1)
            continue;
        uint64_t now = plat_now_ns();
        uint64_t stop = atomic_load_explicit(&frozen, memory_order_relaxed);
        uint64_t spent = atomic_load_explicit(&total, memory_order_relaxed);
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&sequence, memory_order_relaxed) == before)
            return stop ? stop : now - spent;
    }
}

static void clock_write(uint64_t stop, uint64_t spent)
{
    atomic_fetch_add_explicit(&sequence, 1, memory_order_acq_rel);
    atomic_store_explicit(&frozen, stop, memory_order_relaxed);
    atomic_store_explicit(&total, spent, memory_order_relaxed);
    atomic_fetch_add_explicit(&sequence, 1, memory_order_release);
}

void nabbit_pause_frame(bool saving, void (*present)(void *), void *texture)
{
    if (!nabbit_pause_requested() || saving)
        return;
    uint64_t start = plat_now_ns(), spent = atomic_load(&total), next = start;
    clock_write(start - spent, spent);
    atomic_store(&held, true);
    LOG("[pause] paused at presentation boundary\n");
    while (nabbit_pause_requested()) {
        present(texture);
        next += UINT64_C(1000000000) / 60;
        uint64_t now = plat_now_ns();
        if (next < now)
            next = now;
        plat_sleep_until_ns(next);
    }
    uint64_t end = plat_now_ns();
    clock_write(0, spent + end - start);
    atomic_store(&held, false);
    LOG("[pause] resumed after %.2f seconds\n", (double)(end - start) / 1e9);
}
