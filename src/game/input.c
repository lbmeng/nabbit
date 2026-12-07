#include <stdlib.h>
#include <string.h>

#include "ipc.h"

// Vibration mixing adapted from MHGURecomp runtime/services/misc.c and hle/input.c
// Copyright (c) 2026 Rokk; MIT license: third_party/mhgu/LICENSE
enum { HID_SIZE = 0x40000, NPAD_OFFSET = 0x9a00, NPAD_STRIDE = 0x5000, PAD_RING = 0x350 };
static KSharedMem *shared_memory;
static uint32_t shared_handle, mapped_address, supported_styles = 0x1f;
static uint32_t style_handles[10];
static KEvent *style_events[10];
static bool active, player_one = true, motion_active, fusion_enabled;
static uint64_t sample, motion_sample, hold_type, handheld_mode;
static pthread_mutex_t input_lock = PTHREAD_MUTEX_INITIALIZER;
static float vibration[2][4] = {{0, 160, 0, 320}, {0, 160, 0, 320}};
static bool vibration_permitted = true;
static uint32_t rumble;

uint32_t nabbit_input_rumble(void)
{
    return __atomic_load_n(&rumble, __ATOMIC_RELAXED);
}

static int vibration_index(uint32_t handle)
{
    // FullKey style (3), player one (0), left or right device (0 or 1)
    return handle == 3 ? 0 : handle == 0x10003 ? 1 : -1;
}

static float amplitude(float value)
{
    return !(value > 0) ? 0 : value > 1 ? 1 : value;
}

static void publish_rumble(void)
{
    uint32_t strength = 0;
    if (active && player_one && (supported_styles & 1) && vibration_permitted) {
        float low = vibration[0][0] > vibration[1][0] ? vibration[0][0] : vibration[1][0];
        float high = vibration[0][2] > vibration[1][2] ? vibration[0][2] : vibration[1][2];
        strength = (uint32_t)(low * 65535.0f) << 16 | (uint32_t)(high * 65535.0f);
    }
    __atomic_store_n(&rumble, strength, __ATOMIC_RELAXED);
}

static void stop_rumble(void)
{
    for (unsigned i = 0; i < 2; ++i)
        vibration[i][0] = vibration[i][2] = 0;
    publish_rumble();
}

static void set_vibration(uint32_t handle, const void *value)
{
    int index = vibration_index(handle);
    if (index < 0)
        return;
    memcpy(vibration[index], value, sizeof vibration[index]);
    vibration[index][0] = vibration_permitted ? amplitude(vibration[index][0]) : 0;
    vibration[index][2] = vibration_permitted ? amplitude(vibration[index][2]) : 0;
}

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
        publish_rumble();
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
        publish_rumble();
        pthread_mutex_unlock(&input_lock);
        break;
    }
    case 103:
    case 104:
    case 109:
        pthread_mutex_lock(&input_lock);
        active = req->cmd != 104;
        if (!active)
            stop_rumble();
        else
            publish_rumble();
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
    case 200: {
        if (req->data_size < 4) {
            resp->result = 0xf001;
            break;
        }
        int index = vibration_index(IN(uint32_t, 0));
        OUT(uint32_t, 0) = index < 0 ? 0 : 1;
        OUT(uint32_t, 4) = index < 0 ? 0 : (uint32_t)index + 1;
        resp_size(resp, 8);
        break;
    }
    case 201:
        if (req->data_size < 20) {
            resp->result = 0xf001;
            break;
        }
        pthread_mutex_lock(&input_lock);
        set_vibration(IN(uint32_t, 0), req->data + 4);
        publish_rumble();
        pthread_mutex_unlock(&input_lock);
        break;
    case 202: {
        if (req->data_size < 4) {
            resp->result = 0xf001;
            break;
        }
        int index = vibration_index(IN(uint32_t, 0));
        pthread_mutex_lock(&input_lock);
        if (index >= 0)
            memcpy(resp->data, vibration[index], sizeof vibration[index]);
        pthread_mutex_unlock(&input_lock);
        resp_size(resp, 16);
        break;
    }
    case 203:
        ipc_return_object(resp,
                          service_new("hid:IActiveVibrationDeviceList", vibration_devices, NULL));
        break;
    case 204:
        if (!req->data_size) {
            resp->result = 0xf001;
            break;
        }
        pthread_mutex_lock(&input_lock);
        vibration_permitted = (req->data[0] & 1) != 0;
        if (!vibration_permitted)
            stop_rumble();
        pthread_mutex_unlock(&input_lock);
        break;
    case 205:
        pthread_mutex_lock(&input_lock);
        OUT(uint8_t, 0) = vibration_permitted;
        pthread_mutex_unlock(&input_lock);
        resp_size(resp, 1);
        break;
    case 206: {
        IpcBuf *handles = in_buf(req, 0), *values = in_buf(req, 1);
        if (!handles || !values || handles->size % 4 || handles->size > 8 * 4
            || values->size != handles->size / 4 * 16) {
            resp->result = 0xf001;
            break;
        }
        pthread_mutex_lock(&input_lock);
        for (unsigned i = 0; i < handles->size / 4; ++i)
            set_vibration(LD32((uint32_t)handles->addr + 4 * i), BUFP(values) + 16 * i);
        publish_rumble();
        pthread_mutex_unlock(&input_lock);
        break;
    }
    default:
        FATAL("unimplemented IPC service %s command %u\n", s->name, req->cmd);
    }
}
