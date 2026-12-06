#include <stdlib.h>
#include <string.h>

#include "ipc.h"

enum { HID_SIZE = 0x40000, NPAD_OFFSET = 0x9a00, NPAD_STRIDE = 0x5000, PAD_RING = 0x350 };
static KSharedMem *shared_memory;
static uint32_t shared_handle, mapped_address, supported_styles = 0x1f;
static uint32_t style_handles[10];
static KEvent *style_events[10];
static bool active, player_one = true, motion_active, fusion_enabled;
static uint64_t sample, motion_sample, hold_type, handheld_mode;
static pthread_mutex_t input_lock = PTHREAD_MUTEX_INITIALIZER;

static void publish_pad(uint32_t ring, uint64_t buttons, const int32_t sticks[4])
{
    uint64_t tail = sample ? (sample - 1) % 17 : 0;
    uint32_t entry = ring + 0x20 + (uint32_t)tail * 0x30;
    ST64(entry, 0);
    ST64(entry + 8, sample);
    ST64(entry + 16, buttons);
    memcpy(G2H(entry + 24), sticks, 16);
    ST32(entry + 40, 3);
    ST32(entry + 44, 0);
    __atomic_store_n((uint64_t *)G2H(entry), sample, __ATOMIC_RELEASE);
    ST64(ring + 8, 17);
    __atomic_store_n((uint64_t *)G2H(ring + 16), tail, __ATOMIC_RELEASE);
    __atomic_store_n((uint64_t *)G2H(ring + 24), sample < 16 ? sample : 16, __ATOMIC_RELEASE);
}

static void publish_motion(uint32_t ring)
{
    uint64_t number = ++motion_sample;
    uint64_t tail = (number - 1) % 17;
    uint32_t entry = ring + 0x20 + (uint32_t)tail * 0x68;
    memset(G2H(entry), 0, 0x68);
    ST64(entry + 8, 8000000);
    ST64(entry + 16, number);
    STF(entry + 32, -1.0f);
    STF(entry + 60, 1.0f);
    STF(entry + 76, 1.0f);
    STF(entry + 92, 1.0f);
    ST32(entry + 96, 1);
    __atomic_store_n((uint64_t *)G2H(entry), number, __ATOMIC_RELEASE);
    ST64(ring + 8, 17);
    __atomic_store_n((uint64_t *)G2H(ring + 16), tail, __ATOMIC_RELEASE);
    __atomic_store_n((uint64_t *)G2H(ring + 24), number < 16 ? number : 16, __ATOMIC_RELEASE);
}

void nabbit_input_update(uint64_t buttons, const int32_t sticks[4])
{
    KEvent *changed = NULL;
    static int trace = -1;
    static uint64_t previous_buttons = UINT64_MAX;
    static bool previous_connected;
    if (trace < 0)
        trace = getenv("NABBIT_TRACE_INPUT") != NULL;
    pthread_mutex_lock(&input_lock);
    if (mapped_address) {
        uint32_t pad = mapped_address + NPAD_OFFSET;
        bool connected = active && player_one && (supported_styles & 1);
        if (trace && (buttons != previous_buttons || connected != previous_connected)) {
            LOG("[input] shared %08x connected %u styles %#x buttons %#llx\n", mapped_address,
                connected, supported_styles, (unsigned long long)buttons);
            previous_buttons = buttons;
            previous_connected = connected;
        }
        if (LD32(pad) != (uint32_t)connected)
            changed = style_events[0];
        ST32(pad, connected ? 1 : 0);
        if (connected) {
            ++sample;
            publish_pad(pad + 0x28, buttons, sticks);
            publish_pad(pad + 0x28 + 6 * PAD_RING, buttons, sticks);
            if (motion_active)
                publish_motion(pad + 0x1758);
        }
    }
    pthread_mutex_unlock(&input_lock);
    if (changed) {
        pthread_mutex_lock(&g_klock);
        kernel_signal(changed);
        pthread_mutex_unlock(&g_klock);
    }
}

static void mapped(KSharedMem *memory)
{
    pthread_mutex_lock(&input_lock);
    mapped_address = memory->guest_addr;
    uint32_t pad = mapped_address + NPAD_OFFSET;
    ST32(pad + 8, 0);
    ST32(pad + 12, 0x303030);
    ST32(pad + 16, 0x101010);
    ST32(pad + 0x4188, 1);
    ST64(pad + 0x4190, (UINT64_C(1) << 11) | (UINT64_C(1) << 13) | (UINT64_C(1) << 14));
    for (unsigned i = 0; i < 3; ++i)
        ST32(pad + 0x419c + i * 4, 4);
    pthread_mutex_unlock(&input_lock);
}

static void applet_resource(Service *service, IpcReq *req, IpcResp *resp)
{
    if (req->cmd != 0)
        FATAL("unimplemented %s command %u\n", service->name, req->cmd);
    if (!shared_memory)
        shared_memory = kernel_create_shared_memory(HID_SIZE, mapped, &shared_handle);
    resp->copy_handles[resp->ncopy++] = shared_handle;
}

static void vibration_devices(Service *service, IpcReq *req, IpcResp *resp)
{
    (void)resp;
    if (req->cmd != 0)
        FATAL("unimplemented %s command %u\n", service->name, req->cmd);
}

SERVICE("hid", hid)
{
    switch (req->cmd) {
    case 0:
        ipc_return_object(resp, service_new("hid:IAppletResource", applet_resource, NULL));
        break;
    case 11:
        // The desktop provides no touch contacts
        break;
    case 66:
    case 67:
        pthread_mutex_lock(&input_lock);
        motion_active = req->cmd == 66;
        pthread_mutex_unlock(&input_lock);
        break;
    case 68:
        pthread_mutex_lock(&input_lock);
        OUT(uint8_t, 0) = fusion_enabled;
        pthread_mutex_unlock(&input_lock);
        resp_size(resp, 1);
        break;
    case 69:
        if (!req->data_size)
            FATAL("missing sensor fusion setting\n");
        pthread_mutex_lock(&input_lock);
        fusion_enabled = req->data[0] != 0;
        pthread_mutex_unlock(&input_lock);
        break;
    case 82:
        OUT(uint8_t, 0) = 1;
        resp_size(resp, 1);
        break;
    case 100:
        if (req->data_size < 4)
            FATAL("missing supported controller styles\n");
        pthread_mutex_lock(&input_lock);
        supported_styles = IN(uint32_t, 0);
        pthread_mutex_unlock(&input_lock);
        break;
    case 101:
        OUT(uint32_t, 0) = supported_styles;
        resp_size(resp, 4);
        break;
    case 102: {
        IpcBuf *buffer = in_buf(req, 0);
        if (!buffer || buffer->size % 4 || buffer->size > 40)
            FATAL("invalid supported controller IDs\n");
        bool found = false;
        for (uint64_t i = 0; i < buffer->size; i += 4)
            if (LD32((uint32_t)buffer->addr + (uint32_t)i) == 0)
                found = true;
        pthread_mutex_lock(&input_lock);
        player_one = found;
        pthread_mutex_unlock(&input_lock);
        break;
    }
    case 103:
    case 104:
    case 109:
        pthread_mutex_lock(&input_lock);
        active = req->cmd != 104;
        pthread_mutex_unlock(&input_lock);
        break;
    case 106: {
        if (req->data_size < 4)
            FATAL("missing controller event ID\n");
        uint32_t id = IN(uint32_t, 0);
        unsigned index = id < 8 ? id : id == 0x20 ? 8 : id == 0x10 ? 9 : 10;
        if (index == 10)
            FATAL("invalid controller event ID\n");
        if (!style_events[index]) {
            uint32_t writable;
            KEvent *event = kernel_create_event_pair(&writable, &style_handles[index]);
            pthread_mutex_lock(&input_lock);
            style_events[index] = event;
            pthread_mutex_unlock(&input_lock);
            pthread_mutex_lock(&g_klock);
            kernel_signal(style_events[index]);
            pthread_mutex_unlock(&g_klock);
        }
        resp->copy_handles[resp->ncopy++] = style_handles[index];
        break;
    }
    case 120:
        if (req->data_size < 16)
            FATAL("missing controller hold type\n");
        hold_type = IN(uint64_t, 8);
        break;
    case 121:
        OUT(uint64_t, 0) = hold_type;
        resp_size(resp, 8);
        break;
    case 123:
    case 124:
    case 126:
    case 127:
        // Joy-Con assignment changes do not affect the single full-size pad
        break;
    case 128:
        if (req->data_size < 16 || IN(uint64_t, 8) > 2)
            FATAL("invalid handheld activation mode\n");
        handheld_mode = IN(uint64_t, 8);
        break;
    case 129:
        OUT(uint64_t, 0) = handheld_mode;
        resp_size(resp, 8);
        break;
    case 200:
        OUT(uint32_t, 0) = 0;
        OUT(uint32_t, 4) = 0;
        resp_size(resp, 8);
        break;
    case 201:
    case 206:
        // Keyboard input has no vibration actuator
        break;
    case 203:
        ipc_return_object(resp,
                          service_new("hid:IActiveVibrationDeviceList", vibration_devices, NULL));
        break;
    case 205:
        OUT(uint8_t, 0) = 0;
        resp_size(resp, 1);
        break;
    default:
        FATAL("unimplemented IPC service %s command %u\n", s->name, req->cmd);
    }
}
