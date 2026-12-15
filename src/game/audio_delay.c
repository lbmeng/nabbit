// Adapted from Ryujinx DelayState and DelayCommand under the MIT license
// See third_party/ryujinx/README.md and LICENSE.txt for provenance and terms
#include "audio_delay.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(NabbitDelayParameters) == 0x34, "Delay parameter wire layout");

static bool channels_valid(unsigned channels)
{
    return channels == 1 || channels == 2 || channels == 4 || channels == 6;
}

void nabbit_delay_free(NabbitDelay *delay)
{
    free(delay->samples);
    memset(delay, 0, sizeof *delay);
}

bool nabbit_delay_configure(NabbitDelay *delay, const NabbitDelayParameters *p, bool reset,
                            bool modern_channels)
{
    unsigned channels = p->channels, rate = p->sample_rate >> 14;
    if (!channels_valid(channels) || !channels_valid(p->channels_max) || channels > p->channels_max
        || (rate != 32000 && rate != 48000) || p->delay_max > 10000 || p->delay_ms > p->delay_max
        || p->input_gain > 16384 || p->feedback_gain > 16384 || p->output_gain > 16384
        || p->dry_gain > 16384 || p->spread > 16384 || p->low_pass > 16384)
        return false;
    for (unsigned c = 0; c < channels; ++c)
        if (p->input[c] >= 24 || p->output[c] >= 24)
            return false;

    // Preserve the upstream ring's count-minus-one wrap, including zero delay
    uint32_t length = (rate / 1000) * p->delay_ms;
    length = length > 1 ? length - 1 : 1;
    if (reset || !delay->ready || delay->parameters.channels != channels
        || delay->parameters.sample_rate != p->sample_rate || delay->length != length) {
        float *samples = calloc((size_t)length * channels, sizeof *samples);
        if (!samples)
            return false;
        nabbit_delay_free(delay);
        delay->samples = samples;
        delay->length = length;
    }
    delay->parameters = *p;
    memcpy(delay->input, p->input, sizeof delay->input);
    memcpy(delay->output, p->output, sizeof delay->output);
    if (channels == 6 && !modern_channels) {
        static const uint8_t order[] = {0, 1, 4, 5, 2, 3};
        for (unsigned c = 0; c < 6; ++c) {
            delay->input[c] = p->input[order[c]];
            delay->output[c] = p->output[order[c]];
        }
    }
    float feedback = (float)p->feedback_gain / 16384.0f;
    float spread = (float)p->spread / 16384.0f;
    float base = (1.0f - spread) * feedback * 0.98f;
    float cross = spread * feedback * (channels >= 4 ? 0.49f : 0.98f);
    memset(delay->feedback, 0, sizeof delay->feedback);
    for (unsigned c = 0; c < channels; ++c)
        delay->feedback[c][c] = base;
    if (channels == 1)
        delay->feedback[0][0] = feedback;
    if (channels == 2)
        delay->feedback[0][1] = delay->feedback[1][0] = cross;
    if (channels >= 4) {
        static const uint8_t quad[][2] = {{0, 1}, {0, 2}, {1, 3}, {2, 3}};
        static const uint8_t surround[][2] = {{0, 2}, {0, 4}, {1, 2}, {1, 5}, {4, 5}};
        const uint8_t (*pairs)[2] = channels == 4 ? quad : surround;
        for (unsigned i = 0; i < (channels == 4 ? 4u : 5u); ++i)
            delay->feedback[pairs[i][0]][pairs[i][1]] = delay->feedback[pairs[i][1]][pairs[i][0]] =
                cross;
        if (channels == 6)
            delay->feedback[3][3] = feedback;
    }
    delay->ready = true;
    return true;
}

void nabbit_delay_process(NabbitDelay *delay, float *const input[6], float *const output[6],
                          uint32_t count)
{
    if (!delay->ready)
        return;
    const NabbitDelayParameters *p = &delay->parameters;
    float input_gain = (float)p->input_gain / 16384.0f,
          output_gain = (float)p->output_gain / 16384.0f;
    float dry = (float)p->dry_gain / 16384.0f, low = 0.95f * (float)p->low_pass / 16384.0f;
    for (uint32_t i = 0; i < count; ++i) {
        float source[6], delayed[6];
        for (unsigned c = 0; c < p->channels; ++c) {
            source[c] = input[c][i] * 64.0f;
            delayed[c] = delay->samples[c * delay->length + delay->cursor];
        }
        for (unsigned c = 0; c < p->channels; ++c) {
            float value = source[c] * input_gain;
            for (unsigned other = 0; other < p->channels; ++other)
                value += delayed[other] * delay->feedback[c][other];
            value = low * delay->history[c] + value * (1.0f - low);
            delay->history[c] = value;
            delay->samples[c * delay->length + delay->cursor] = value;
            output[c][i] = (source[c] * dry + delayed[c] * output_gain) / 64.0f;
        }
        if (++delay->cursor == delay->length)
            delay->cursor = 0;
    }
}
