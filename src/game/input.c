#include <stdlib.h>
#include <string.h>

#include "ipc.h"

// Vibration mixing adapted from MHGURecomp runtime/services/misc.c and hle/input.c
// Copyright (c) 2026 Rokk; MIT license: third_party/mhgu/LICENSE
enum { HID_SIZE = 0x40000, NPAD_OFFSET = 0x9a00, NPAD_STRIDE = 0x5000, PAD_RING = 0x350 };
enum { NPAD_COUNT = 10 };

// Host player slots stay fixed while the game can exchange their Npad IDs
typedef struct {
    unsigned npad;
    bool attached;
    uint64_t buttons;
    int32_t sticks[4];
} PlayerInput;

static KSharedMem *shared_memory;
static uint32_t shared_handle, mapped_address, supported_styles = 0x1f;
static uint32_t style_handles[NPAD_COUNT];
static KEvent *style_events[NPAD_COUNT];
static bool active, motion_active, fusion_enabled;
static uint32_t supported_players = 1;
static PlayerInput players[NABBIT_LOCAL_PLAYERS] = {
    {.npad = 0, .attached = true}, {.npad = 1}, {.npad = 2}, {.npad = 3}};
static uint64_t samples[NABBIT_LOCAL_PLAYERS], motion_samples[NABBIT_LOCAL_PLAYERS], hold_type,
    handheld_mode;
static pthread_mutex_t input_lock = PTHREAD_MUTEX_INITIALIZER;
static float vibration[NABBIT_LOCAL_PLAYERS][2][4];
static bool vibration_permitted = true;
static uint32_t rumble[NABBIT_LOCAL_PLAYERS];

uint32_t nabbit_input_rumble(void)
{
    return nabbit_input_rumble_player(0);
}

uint32_t nabbit_input_rumble_player(unsigned player)
{
    return player < NABBIT_LOCAL_PLAYERS ? __atomic_load_n(&rumble[player], __ATOMIC_RELAXED) : 0;
}

static bool available(const PlayerInput *input)
{
    return input->attached && (supported_styles & 1) && (supported_players & (1u << input->npad));
}

uint32_t nabbit_input_available_players(void)
{
    uint32_t mask = 0;
    pthread_mutex_lock(&input_lock);
    for (unsigned i = 0; i < NABBIT_LOCAL_PLAYERS; ++i)
        if (available(&players[i]))
            mask |= 1u << players[i].npad;
    pthread_mutex_unlock(&input_lock);
    return mask;
}

static int vibration_index(uint32_t handle)
{
    // FullKey style, Npad ID and left/right device occupy separate bytes
    unsigned player = (handle >> 8) & 0xff, side = (handle >> 16) & 0xff;
    if ((handle & 0xff0000ff) != 3 || player >= NABBIT_LOCAL_PLAYERS || side > 1)
        return -1;
    return (int)(player * 2 + side);
}

static float amplitude(float value)
{
    return !(value > 0) ? 0 : value > 1 ? 1 : value;
}

static void publish_rumble(void)
{
    for (unsigned player = 0; player < NABBIT_LOCAL_PLAYERS; ++player) {
        const PlayerInput *input = &players[player];
        uint32_t strength = 0;
        if (active && available(input) && vibration_permitted) {
            float (*value)[4] = vibration[input->npad];
            float low = value[0][0] > value[1][0] ? value[0][0] : value[1][0];
            float high = value[0][2] > value[1][2] ? value[0][2] : value[1][2];
            strength = (uint32_t)(low * 65535.0f) << 16 | (uint32_t)(high * 65535.0f);
        }
        __atomic_store_n(&rumble[player], strength, __ATOMIC_RELAXED);
    }
}

static void stop_rumble(void)
{
    for (unsigned player = 0; player < NABBIT_LOCAL_PLAYERS; ++player)
        for (unsigned i = 0; i < 2; ++i)
            vibration[player][i][0] = vibration[player][i][2] = 0;
    publish_rumble();
}

static void set_vibration(uint32_t handle, const void *value)
{
    int index = vibration_index(handle);
    if (index < 0)
        return;
    float *target = vibration[index / 2][index % 2];
    memcpy(target, value, 4 * sizeof *target);
    target[0] = vibration_permitted ? amplitude(target[0]) : 0;
    target[2] = vibration_permitted ? amplitude(target[2]) : 0;
}

static void publish_pad(uint32_t ring, uint64_t sample, bool connected, uint64_t buttons,
                        const int32_t sticks[4])
{
    uint64_t tail = sample ? (sample - 1) % 17 : 0;
    uint32_t entry = ring + 0x20 + (uint32_t)tail * 0x30;
    ST64(entry, 0);
    ST64(entry + 8, sample);
    ST64(entry + 16, buttons);
    memcpy(G2H(entry + 24), sticks, 16);
    ST32(entry + 40, connected ? 3 : 0);
    ST32(entry + 44, 0);
    __atomic_store_n((uint64_t *)G2H(entry), sample, __ATOMIC_RELEASE);
    ST64(ring + 8, 17);
    __atomic_store_n((uint64_t *)G2H(ring + 16), tail, __ATOMIC_RELEASE);
    __atomic_store_n((uint64_t *)G2H(ring + 24), sample < 16 ? sample : 16, __ATOMIC_RELEASE);
}

static void publish_motion(uint32_t ring, uint64_t number)
{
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
    nabbit_input_update_player(0, true, buttons, sticks);
}

static KEvent *publish_input(const PlayerInput *input)
{
    unsigned id = input->npad;
    if (!input->attached)
        for (unsigned i = 0; i < 2; ++i)
            vibration[id][i][0] = vibration[id][i][2] = 0;
    if (!mapped_address)
        return NULL;

    uint32_t pad = mapped_address + NPAD_OFFSET + id * NPAD_STRIDE;
    bool connected = active && available(input);
    bool was_connected = LD32(pad) != 0;
    uint64_t buttons = connected ? input->buttons : 0;
    static int trace = -1;
    static uint64_t previous_buttons[NABBIT_LOCAL_PLAYERS];
    static bool previous_connected[NABBIT_LOCAL_PLAYERS];
    if (trace < 0)
        trace = getenv("NABBIT_TRACE_INPUT") != NULL;
    if (trace && (buttons != previous_buttons[id] || connected != previous_connected[id])) {
        LOG("[input] shared %08x player %u connected %u styles %#x buttons %#llx\n", mapped_address,
            id + 1, connected, supported_styles, (unsigned long long)buttons);
        previous_buttons[id] = buttons;
        previous_connected[id] = connected;
    }
    ST32(pad, connected ? 1 : 0);
    if (connected || was_connected) {
        uint64_t sample = ++samples[id];
        const int32_t zero[4] = {0};
        const int32_t *sticks = connected ? input->sticks : zero;
        publish_pad(pad + 0x28, sample, connected, buttons, sticks);
        publish_pad(pad + 0x28 + 6 * PAD_RING, sample, connected, buttons, sticks);
        if (connected && motion_active)
            publish_motion(pad + 0x1758, ++motion_samples[id]);
    }
    return connected != was_connected ? style_events[id] : NULL;
}

static void signal_style_event(KEvent *changed)
{
    if (changed) {
        pthread_mutex_lock(&g_klock);
        kernel_signal(changed);
        pthread_mutex_unlock(&g_klock);
    }
}

void nabbit_input_update_player(unsigned player, bool attached, uint64_t buttons,
                                const int32_t sticks[4])
{
    if (player >= NABBIT_LOCAL_PLAYERS)
        return;
    pthread_mutex_lock(&input_lock);
    PlayerInput *input = &players[player];
    input->attached = attached;
    input->buttons = buttons;
    if (attached)
        memcpy(input->sticks, sticks, sizeof input->sticks);
    KEvent *changed = publish_input(input);
    publish_rumble();
    pthread_mutex_unlock(&input_lock);
    signal_style_event(changed);
}

static unsigned npad_index(uint32_t id)
{
    return id < 8 ? id : id == 0x20 ? 8 : id == 0x10 ? 9 : NPAD_COUNT;
}

static void swap_npad_assignment(unsigned first, unsigned second)
{
    // Handheld, Other and players beyond the four local slots have no host input
    if (first == second || first >= NABBIT_LOCAL_PLAYERS || second >= NABBIT_LOCAL_PLAYERS)
        return;
    pthread_mutex_lock(&input_lock);
    if (getenv("NABBIT_TRACE_INPUT"))
        LOG("[input] swap Npad IDs %u and %u\n", first, second);
    for (unsigned i = 0; i < NABBIT_LOCAL_PLAYERS; ++i) {
        PlayerInput *input = &players[i];
        if (input->npad == first || input->npad == second) {
            input->npad = input->npad == first ? second : first;
            // Publish both current states before waking the guest, keeping each ring's sequence
            publish_input(input);
        }
    }
    publish_rumble();
    KEvent *a = style_events[first], *b = style_events[second];
    pthread_mutex_unlock(&input_lock);
    signal_style_event(a);
    signal_style_event(b);
}

static void mapped(KSharedMem *memory)
{
    pthread_mutex_lock(&input_lock);
    mapped_address = memory->guest_addr;
    for (unsigned player = 0; player < NABBIT_LOCAL_PLAYERS; ++player) {
        uint32_t pad = mapped_address + NPAD_OFFSET + player * NPAD_STRIDE;
        ST32(pad + 8, 0);
        ST32(pad + 12, 0x303030);
        ST32(pad + 16, 0x101010);
        ST32(pad + 0x4188, 1);
        ST64(pad + 0x4190, (UINT64_C(1) << 11) | (UINT64_C(1) << 13) | (UINT64_C(1) << 14));
        for (unsigned i = 0; i < 3; ++i)
            ST32(pad + 0x419c + i * 4, 4);
        for (unsigned i = 0; i < 2; ++i) {
            vibration[player][i][1] = 160;
            vibration[player][i][3] = 320;
        }
    }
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
        uint32_t found = 0;
        for (uint64_t i = 0; i < buffer->size; i += 4) {
            uint32_t id = LD32((uint32_t)buffer->addr + (uint32_t)i);
            if (id < NABBIT_LOCAL_PLAYERS)
                found |= 1u << id;
        }
        pthread_mutex_lock(&input_lock);
        supported_players = found;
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
        unsigned index = npad_index(IN(uint32_t, 0));
        if (index == NPAD_COUNT)
            FATAL("invalid controller event ID\n");
        if (!style_events[index]) {
            uint32_t writable;
            KEvent *event = kernel_create_event_pair(&writable, &style_handles[index]);
            pthread_mutex_lock(&input_lock);
            style_events[index] = event;
            pthread_mutex_unlock(&input_lock);
            signal_style_event(event);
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
        // Each local player uses a full-size pad rather than split Joy-Cons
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
    case 130: {
        // Two u32 Npad IDs followed by the u64 applet resource user ID
        if (req->data_size < 16) {
            resp->result = 0xf001;
            break;
        }
        uint32_t first = IN(uint32_t, 0), second = IN(uint32_t, 4);
        if (npad_index(first) == NPAD_COUNT || npad_index(second) == NPAD_COUNT)
            resp->result = 0xf001;
        else
            swap_npad_assignment(first, second);
        break;
    }
    case 200: {
        if (req->data_size < 4) {
            resp->result = 0xf001;
            break;
        }
        int index = vibration_index(IN(uint32_t, 0));
        OUT(uint32_t, 0) = index < 0 ? 0 : 1;
        OUT(uint32_t, 4) = index < 0 ? 0 : (uint32_t)(index % 2) + 1;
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
            memcpy(resp->data, vibration[index / 2][index % 2], 4 * sizeof(float));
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
