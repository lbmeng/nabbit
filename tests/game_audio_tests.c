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
static Renderer *tick_renderer;
static bool pause_audio;
bool nabbit_pause_held(void)
{
    return pause_audio;
}
uint64_t nabbit_pause_clock_ns(void)
{
    return plat_now_ns();
}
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
    CHECK(tick_renderer);
}
void kernel_signal(KEvent *event)
{
    (void)event;
    CHECK(tick_renderer);
    tick_renderer->quit = true;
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

static void check_delay_effect(void)
{
    Effect effect = {0};
    uint8_t wire[0xc0] = {3, 1, 1};
    NabbitDelayParameters p = {.input = {0, 1},
                               .output = {0, 1},
                               .channels_max = 2,
                               .channels = 2,
                               .delay_max = 350,
                               .delay_ms = 1,
                               .sample_rate = 32000u << 14,
                               .input_gain = 16384,
                               .output_gain = 16384};
    memcpy(wire + 0x20, &p, sizeof p);
    effect_update(&effect, wire, false);
    CHECK(effect.delay.ready);
    uint32_t sequence[1], order[1];
    int32_t mix_id[1];
    Renderer renderer = {.effects = 1,
                         .fx = &effect,
                         .sample_count = 64,
                         .fx_seq = sequence,
                         .fx_seq_ord = order,
                         .fx_seq_mix = mix_id};
    float samples[128] = {1};
    Mix mix = {.bufs = 2, .buf = samples};
    fx_order(&renderer);
    CHECK(renderer.nseq == 1);
    apply_effects(&renderer, 0, &mix);
    CHECK(samples[0] == 0 && samples[31] == 1 && samples[95] == 0);
    wire[1] = 0;
    wire[2] = 0;
    wire[0x54] = 2;
    p.output[0] = 1;
    p.output[1] = 0;
    memcpy(wire + 0x20, &p, sizeof p);
    effect_update(&effect, wire, false);
    samples[0] = 2;
    samples[64] = 3;
    apply_effects(&renderer, 0, &mix);
    CHECK(samples[0] == 3 && samples[64] == 2);
    wire[0] = 0;
    effect_update(&effect, wire, false);
    CHECK(!effect.delay.ready && !effect.delay.samples);
}

int main(void)
{
    nabbit_options_load();
    CHECK(VirtualAlloc((void *)(uintptr_t)GUEST_BASE, 0x10000, MEM_RESERVE | MEM_COMMIT,
                       PAGE_READWRITE)
          == (void *)(uintptr_t)GUEST_BASE);
    check_buffers();
    check_decode();
    check_delay_effect();
    Renderer paused = {.sample_count = 16,
                       .sample_rate = 48000,
                       .elapsed_frames = 7,
                       .lock = PTHREAD_MUTEX_INITIALIZER};
    pause_audio = true;
    tick_renderer = &paused;
    renderer_tick(&paused);
    CHECK(paused.elapsed_frames == 7);
    pthread_mutex_destroy(&paused.lock);
    tick_renderer = NULL;
    pause_audio = false;
    IpcResp response = {0};
    float volume = 1.1f;
    IpcReq request = {.cmd = 7, .data = (const uint8_t *)&volume, .data_size = 4};
    audio_device(NULL, &request, &response);
    request.cmd = 8;
    audio_device(NULL, &request, &response);
    CHECK(response.data_size == 4 && *(float *)response.data == volume);
    CHECK(SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy"));
    CHECK(audio_start());
    CHECK(output_channels() == 2);
    CHECK(nabbit_option_set(NABBIT_AUDIO_CHANNELS, 6));
    CHECK(output_channels() == 6);
    float channels[] = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f}, converted[6] = {0};
    to_device(channels, converted, 1, 6);
    CHECK(!memcmp(channels, converted, sizeof channels));
    to_device(channels, converted, 1, 2);
    CHECK(fabsf(converted[0] - (0.1f + 0.707f * 0.8f + 0.251f * 0.4f)) < 0.0001f);
    CHECK(fabsf(converted[1] - (0.2f + 0.707f * 0.9f + 0.251f * 0.4f)) < 0.0001f);
    char name[1024];
    CHECK(wanted_device(name, sizeof name) == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
    int count = 0;
    SDL_AudioDeviceID *devices = SDL_GetAudioPlaybackDevices(&count);
    CHECK(devices && count > 0);
    CHECK(nabbit_audio_device_set(SDL_GetAudioDeviceName(devices[0])));
    CHECK(wanted_device(name, sizeof name) == devices[0]);
    SDL_free(devices);
    CHECK(nabbit_audio_device_set("Missing test device"));
    CHECK(wanted_device(name, sizeof name) == 0);
    CHECK(nabbit_audio_device_set(""));
    SDL_AudioSpec spec = {SDL_AUDIO_F32, 6, 48000};
    SDL_AudioStream *stream = open_device("test", wanted_device(name, sizeof name), name, &spec);
    CHECK(stream);
    CHECK(nabbit_option_set(NABBIT_VOLUME, 50));
    apply_gain(stream);
    CHECK(fabsf(SDL_GetAudioStreamGain(stream) - 0.55f) < 0.0001f);
    CHECK(nabbit_option_set(NABBIT_BACKGROUND_MUTE, 1));
    nabbit_options_focus(false);
    apply_gain(stream);
    CHECK(SDL_GetAudioStreamGain(stream) == 0);
    nabbit_options_focus(true);
    apply_gain(stream);
    CHECK(fabsf(SDL_GetAudioStreamGain(stream) - 0.55f) < 0.0001f);
    SDL_DestroyAudioStream(stream);
    SDL_Quit();
    puts("Audio protocol bounds, PCM channels, ADPCM and device gain checks passed");
    return 0;
}
