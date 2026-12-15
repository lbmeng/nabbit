#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio_delay.h"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)

static NabbitDelayParameters parameters(unsigned channels)
{
    NabbitDelayParameters p = {.channels_max = 6,
                               .channels = channels,
                               .sample_rate = 32000u << 14,
                               .delay_max = 350,
                               .delay_ms = 1,
                               .input_gain = 16384,
                               .output_gain = 16384};
    for (unsigned c = 0; c < 6; ++c)
        p.input[c] = p.output[c] = c;
    return p;
}

static void impulse(unsigned channels)
{
    NabbitDelay delay = {0};
    NabbitDelayParameters p = parameters(channels);
    p.feedback_gain = 8192;
    p.spread = 16384;
    float data[6][96] = {{1}}, *buffers[6];
    for (unsigned c = 0; c < 6; ++c)
        buffers[c] = data[c];
    CHECK(nabbit_delay_configure(&delay, &p, false, true));
    CHECK(delay.length == 31);
    nabbit_delay_process(&delay, buffers, buffers, 37);
    for (unsigned c = 0; c < 6; ++c)
        buffers[c] += 37;
    nabbit_delay_process(&delay, buffers, buffers, 59);
    for (unsigned c = 0; c < channels; ++c)
        for (unsigned i = 0; i < 93; ++i) {
            float expected = i == 31 && c == 0 ? 1.0f : 0;
            if (i == 62) {
                if (channels == 1 && c == 0)
                    expected = 0.5f;
                if (channels == 2 && c == 1)
                    expected = 0.49f;
                if (channels == 4 && (c == 1 || c == 2))
                    expected = 0.245f;
                if (channels == 6 && (c == 2 || c == 4))
                    expected = 0.245f;
            }
            CHECK(fabsf(data[c][i] - expected) < 0.00001f);
        }
    float *saved = delay.samples;
    p.output_gain = 8192;
    CHECK(nabbit_delay_configure(&delay, &p, false, true));
    CHECK(delay.samples == saved && delay.cursor == 3);
    p.delay_ms = 2;
    CHECK(nabbit_delay_configure(&delay, &p, false, true));
    CHECK(delay.length == 63 && delay.cursor == 0 && delay.history[0] == 0);
    nabbit_delay_free(&delay);
    CHECK(!delay.ready && !delay.samples);
}

int main(void)
{
    impulse(1);
    impulse(2);
    impulse(4);
    impulse(6);
    NabbitDelay delay = {0};
    NabbitDelayParameters p = parameters(1);
    p.low_pass = 16384;
    p.dry_gain = 8192;
    float data[64] = {1}, *buffers[6] = {data};
    CHECK(nabbit_delay_configure(&delay, &p, false, false));
    nabbit_delay_process(&delay, buffers, buffers, 64);
    CHECK(fabsf(data[0] - 0.5f) < 0.00001f);
    CHECK(fabsf(data[31] - 0.05f) < 0.00001f);
    CHECK(fabsf(data[32] - 0.0475f) < 0.00001f);
    NabbitDelay saved = delay;
    p.delay_max = UINT32_MAX;
    CHECK(!nabbit_delay_configure(&delay, &p, true, true));
    CHECK(!memcmp(&delay, &saved, sizeof delay));
    p = parameters(6);
    CHECK(nabbit_delay_configure(&delay, &p, true, false));
    CHECK(!memcmp(delay.input, (uint8_t[]){0, 1, 4, 5, 2, 3}, 6));
    CHECK(!memcmp(delay.output, delay.input, 6));
    p.sample_rate = 48000u << 14;
    p.delay_ms = 160;
    CHECK(nabbit_delay_configure(&delay, &p, true, true));
    CHECK(delay.length == 7679);
    CHECK(!memcmp(delay.input, (uint8_t[]){0, 1, 2, 3, 4, 5}, 6));
    p.delay_ms = 0;
    CHECK(nabbit_delay_configure(&delay, &p, true, true));
    CHECK(delay.length == 1);
    p.channels = 3;
    CHECK(!nabbit_delay_configure(&delay, &p, true, true));
    p = parameters(1);
    p.output[0] = 24;
    CHECK(!nabbit_delay_configure(&delay, &p, true, true));
    p = parameters(1);
    p.feedback_gain = UINT32_MAX;
    CHECK(!nabbit_delay_configure(&delay, &p, true, true));
    nabbit_delay_free(&delay);
    puts("Delay impulse timing, feedback, channel spread, filtering, updates and bounds passed");
    return 0;
}
