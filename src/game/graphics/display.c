#include <string.h>

#include "hle.h"
#include "kernel.h"

static uint32_t display, layer, native_window, vsync_read;
static KEvent *vsync_event;
static pthread_once_t vsync_once = PTHREAD_ONCE_INIT;
static uint32_t graphics_allocator[4], devtools_allocator[4];

static void *vsync_clock(void *argument)
{
    (void)argument;
    const uint64_t period = UINT64_C(1000000000) / 60;
    uint64_t next = plat_now_ns();
    for (;;) {
        next += period;
        plat_sleep_until_ns(next);
        uint64_t now = plat_now_ns();
        if (now > next + 3 * period)
            next = now;
        pthread_mutex_lock(&g_klock);
        kernel_signal(vsync_event);
        pthread_mutex_unlock(&g_klock);
    }
    return NULL;
}

static void start_vsync(void)
{
    uint32_t writable;
    vsync_event = kernel_create_event_pair(&writable, &vsync_read);
    pthread_t thread;
    if (pthread_create(&thread, NULL, vsync_clock, NULL))
        FATAL("cannot start display clock\n");
    pthread_detach(thread);
}

HLE_SDK("_ZN2nv18InitializeGraphicsEPvj", _ZN2nv18InitializeGraphicsEPvj)
{
    if (!ARG(1) || !kernel_mapped(ARG(0), ARG(1)))
        FATAL("invalid graphics work buffer\n");
    LOG("[nvn] host graphics runtime selected\n");
}
HLE_SDK("_ZN2nv20SetGraphicsAllocatorEPFPvjjS0_EPFvS0_S0_EPFS0_S0_jS0_ES0_",
        _ZN2nv20SetGraphicsAllocatorEPFPvjjS0_EPFvS0_S0_EPFS0_S0_jS0_ES0_)
{
    memcpy(graphics_allocator, c->r, sizeof graphics_allocator);
}
HLE_SDK("_ZN2nv28SetGraphicsDevtoolsAllocatorEPFPvjjS0_EPFvS0_S0_EPFS0_S0_jS0_ES0_",
        _ZN2nv28SetGraphicsDevtoolsAllocatorEPFPvjjS0_EPFvS0_S0_EPFS0_S0_jS0_ES0_)
{
    memcpy(devtools_allocator, c->r, sizeof devtools_allocator);
}
HLE_SDK("_ZN2nn2vi10InitializeEv", _ZN2nn2vi10InitializeEv)
{
    (void)c;
    if (!display)
        display = hle_alloc(0x100);
}
HLE_SDK("_ZN2nn2vi18OpenDefaultDisplayEPPNS0_7DisplayE",
        _ZN2nn2vi18OpenDefaultDisplayEPPNS0_7DisplayE)
{
    if (!display)
        FATAL("display service has not been initialized\n");
    ST32(ARG(0), display);
    RET(0);
}
HLE_SDK("_ZN2nn2vi11CreateLayerEPPNS0_5LayerEPNS0_7DisplayE",
        _ZN2nn2vi11CreateLayerEPPNS0_5LayerEPNS0_7DisplayE)
{
    if (ARG(1) != display || layer)
        FATAL("unsupported display layer request\n");
    layer = hle_alloc(0x100);
    ST32(ARG(0), layer);
    RET(0);
}
HLE_SDK("_ZN2nn2vi15GetNativeWindowEPPvPNS0_5LayerE", _ZN2nn2vi15GetNativeWindowEPPvPNS0_5LayerE)
{
    if (ARG(1) != layer)
        FATAL("invalid display layer\n");
    if (!native_window)
        native_window = hle_alloc(0x100);
    ST32(ARG(0), native_window);
    RET(0);
}
HLE_SDK("_ZN2nn2vi19SetLayerScalingModeEPNS0_5LayerENS0_11ScalingModeE",
        _ZN2nn2vi19SetLayerScalingModeEPNS0_5LayerENS0_11ScalingModeE)
{
    if (ARG(0) != layer || ARG(1) > 2)
        FATAL("unsupported layer scaling request\n");
    RET(0);
}
HLE_SDK("_ZN2nn2vi20GetDisplayVsyncEventEPNS_2os15SystemEventTypeEPNS0_7DisplayE",
        _ZN2nn2vi20GetDisplayVsyncEventEPNS_2os15SystemEventTypeEPNS0_7DisplayE)
{
    if (ARG(1) != display)
        FATAL("invalid vsync display\n");
    pthread_once(&vsync_once, start_vsync);
    ARG(1) = vsync_read;
    ARG(2) = 0;
    ARG(3) = 1;
    guest_call(c, GAME_ATTACH_READABLE_EVENT);
    RET(0);
}
