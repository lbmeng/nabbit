#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t input[6], output[6];
    uint16_t channels_max, channels;
    uint32_t delay_max, delay_ms, sample_rate;
    uint32_t input_gain, feedback_gain, output_gain, dry_gain;
    uint32_t spread, low_pass;
} NabbitDelayParameters;

typedef struct {
    NabbitDelayParameters parameters;
    float *samples;
    uint32_t length, cursor;
    float history[6], feedback[6][6];
    uint8_t input[6], output[6];
    bool ready;
} NabbitDelay;

bool nabbit_delay_configure(NabbitDelay *delay, const NabbitDelayParameters *parameters, bool reset,
                            bool modern_channels);
void nabbit_delay_process(NabbitDelay *delay, float *const input[6], float *const output[6],
                          uint32_t count);
void nabbit_delay_free(NabbitDelay *delay);
