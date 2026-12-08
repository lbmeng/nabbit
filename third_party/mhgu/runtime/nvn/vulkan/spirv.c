#include <stdlib.h>
#include <string.h>

#include "spirv.h"

bool vk_spirv_terminate_invocations(uint32_t **words, size_t *count) {
    enum { OP_EXTENSION = 10, OP_CAPABILITY = 17, OP_KILL = 252, OP_TERMINATE = 4416 };
    static const char extension[] = "SPV_KHR_terminate_invocation";
    const size_t extension_words = 1 + (sizeof extension + 3) / 4;
    uint32_t *input = *words;
    size_t n = *count, insertion = 5;
    bool kill = false, declared = false;
    if (n < 5 || input[0] != 0x07230203) return false;
    for (size_t i = 5; i < n;) {
        uint32_t length = input[i] >> 16, op = input[i] & 0xffff;
        if (!length || length > n - i) return false;
        if (op == OP_CAPABILITY) insertion = i + length;
        if (op == OP_EXTENSION && (length - 1) * 4 >= sizeof extension &&
                !memcmp(input + i + 1, extension, sizeof extension)) declared = true;
        if (op == OP_KILL) {
            if (length != 1) return false;
            kill = true;
        }
        i += length;
    }
    if (!kill) return true;
    size_t extra = declared ? 0 : extension_words;
    if (n > SIZE_MAX / sizeof *input - extra) return false;
    uint32_t *output = calloc(n + extra, sizeof *output);
    if (!output) return false;
    memcpy(output, input, insertion * sizeof *input);
    if (extra) {
        output[insertion] = (uint32_t)extension_words << 16 | OP_EXTENSION;
        memcpy(output + insertion + 1, extension, sizeof extension);
    }
    memcpy(output + insertion + extra, input + insertion, (n - insertion) * sizeof *input);
    for (size_t i = 5; i < n + extra; i += output[i] >> 16)
        if ((output[i] & 0xffff) == OP_KILL) output[i] = 1u << 16 | OP_TERMINATE;
    free(input);
    *words = output;
    *count = n + extra;
    return true;
}
