#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static inline bool nabbit_audio_parameters(const void *data, uint32_t size)
{
    if (size < 0x34)
        return false;
    uint32_t p[13];
    memcpy(p, data, sizeof p);
    bool rate = (p[0] == 48000 && p[1] == 240) || (p[0] == 32000 && p[1] == 160);
    return rate && p[2] && p[2] <= 256 && p[3] < 256 && p[4] && p[4] <= 1024 && p[5] && p[5] <= 256
           && p[6] <= 256 && p[9] <= 256 && (p[12] & 0xffffff) == 0x564552 && (p[12] >> 24) >= '1'
           && (p[12] >> 24) <= '6';
}

static inline bool nabbit_audio_update(const void *data, uint64_t size, uint64_t output,
                                       uint32_t revision, uint32_t voices, uint32_t effects,
                                       uint32_t mixes, uint32_t sinks)
{
    if (size < 0x40)
        return false;
    uint32_t h[16];
    memcpy(h, data, sizeof h);
    if (h[0] != revision || h[15] < 0x40 || h[15] > size || h[1] < 0x10)
        return false;
    uint64_t total = 0x40;
    for (unsigned i = 1; i < 9; ++i)
        total += h[i];
    if (total > h[15] || h[2] % 0x20 || h[3] % 0x170 || h[4] % 0x70 || h[5] % 0xc0 || h[6] % 0x930
        || h[7] % 0x140)
        return false;
    if (h[2] / 0x20 > 4 * voices + effects || h[3] / 0x170 != voices || h[4] / 0x70 > voices
        || h[5] / 0xc0 > effects || h[6] / 0x930 > mixes || h[7] / 0x140 > sinks)
        return false;
    uint64_t required = 0x40 + h[2] / 0x20 * 0x10 + voices * 0x10 + h[5] / 0xc0 * 0x10
                        + h[7] / 0x140 * 0x20 + (h[8] ? 0x10 : 0) + 0xb0;
    if ((revision >> 24) >= '5')
        required += 0x10;
    return output >= required;
}
