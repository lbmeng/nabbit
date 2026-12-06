#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#include "services/audio.c"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)

pthread_mutex_t g_klock = PTHREAD_MUTEX_INITIALIZER;
void rt_fatal_trace(void)
{
    abort();
}
float nabbit_applet_audio_gain(void)
{
    return 1.0f;
}
uint64_t plat_now_ns(void)
{
    return GetTickCount64() * UINT64_C(1000000);
}
void plat_sleep_until_ns(uint64_t deadline)
{
    (void)deadline;
    abort();
}
void kernel_signal(KEvent *event)
{
    (void)event;
    abort();
}
KEvent *kernel_create_event_pair(uint32_t *write, uint32_t *read)
{
    (void)write;
    (void)read;
    abort();
}
Service *service_new(const char *name, ServiceHandler handler, void *state)
{
    (void)name;
    (void)handler;
    (void)state;
    abort();
}
void ipc_return_object(IpcResp *response, Service *object)
{
    (void)response;
    (void)object;
    abort();
}

static void check_buffers(void)
{
    uint32_t p[13] = {48000, 240, 20, 1, 96, 1, 14, 0, 0, 0, 0, 0, 0x34564552};
    CHECK(nabbit_audio_parameters(p, sizeof p));
    CHECK(!nabbit_audio_parameters(p, sizeof p - 1));
    p[4] = 0xffffffff;
    CHECK(!nabbit_audio_parameters(p, sizeof p));
    uint32_t h[16] = {0x34564552, 0x10, 0x80, 0x170, 0x70, 0, 0x930, 0x140, 0x10};
    h[15] = 0x40;
    for (unsigned i = 1; i < 9; ++i)
        h[15] += h[i];
    CHECK(nabbit_audio_update(h, h[15], 0x1000, h[0], 1, 0, 1, 1));
    CHECK(!nabbit_audio_update(h, 0x3f, 0x1000, h[0], 1, 0, 1, 1));
    CHECK(!nabbit_audio_update(h, h[15] - 1, 0x1000, h[0], 1, 0, 1, 1));
    CHECK(!nabbit_audio_update(h, h[15], 0x40, h[0], 1, 0, 1, 1));
    h[2] = 0xffffffe0;
    CHECK(!nabbit_audio_update(h, UINT32_MAX, 0x1000, h[0], 1, 0, 1, 1));
}

static void check_decode(void)
{
    int16_t pcm[] = {1000, -1000, 2000, -2000, 3000, -3000, 4000, -4000};
    memcpy(G2H(0x1000), pcm, sizeof pcm);
    Voice voice = {.fmt = 2, .chans = 2};
    voice.wb[0] = (WaveBuf){.addr = 0x1000, .size = sizeof pcm, .end = 4};
    ChanState state = {.valid = {1}};
    int16_t out[20] = {0};
    CHECK(decode_voice(&voice, 1, &state, out, 4) == 4);
    for (unsigned i = 0; i < 4; ++i)
        CHECK(out[i] == pcm[2 * i + 1]);
    CHECK(state.played == 4 && state.consumed == 1 && state.wb_index == 1);
    CHECK(decode_voice(&voice, 1, &state, out, 4) == 0);

    uint8_t block[] = {0, 0x12, 0x34, 0x56, 0x70, 0xfe, 0xdc, 0xba};
    int16_t expected[] = {1, 2, 3, 4, 5, 6, 7, 0, -1, -2, -3, -4, -5, -6};
    int16_t coefficients[16] = {0};
    state = (ChanState){0};
    adpcm_block(block, sizeof block, 0, 14, coefficients, &state, out);
    CHECK(!memcmp(out, expected, sizeof expected));
    CHECK(state.h0 == -6 && state.h1 == -5);
    state = (ChanState){0};
    adpcm_block(block, 2, 0, 4, coefficients, &state, out);
    CHECK(out[0] == 1 && out[1] == 2 && out[2] == 0 && out[3] == 0);
}

int main(void)
{
    CHECK(VirtualAlloc((void *)(uintptr_t)GUEST_BASE, 0x10000, MEM_RESERVE | MEM_COMMIT,
                       PAGE_READWRITE)
          == (void *)(uintptr_t)GUEST_BASE);
    check_buffers();
    check_decode();
    IpcResp response = {0};
    float volume = 1.1f;
    IpcReq request = {.cmd = 7, .data = (const uint8_t *)&volume, .data_size = 4};
    audio_device(NULL, &request, &response);
    request.cmd = 8;
    audio_device(NULL, &request, &response);
    CHECK(response.data_size == 4 && *(float *)response.data == volume);
    puts("Audio protocol bounds, PCM channels, ADPCM and device gain checks passed");
    return 0;
}
