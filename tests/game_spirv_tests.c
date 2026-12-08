#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spirv.h"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)
#define INS(length, op) ((length) << 16 | (op))

// A handwritten fragment module with a terminating main function
static const uint32_t fragment[] = {
    0x07230203, 0x00010000, 0,          5, 0,           INS(2, 17), 1,           INS(3, 14),
    0,          1,          INS(5, 15), 4, 3,           0x6e69616d, 0,           INS(3, 16),
    3,          7,          INS(2, 19), 1, INS(3, 33),  2,          1,           INS(5, 54),
    1,          3,          0,          2, INS(2, 248), 4,          INS(1, 252), INS(1, 56),
};

static uint32_t *copy(const uint32_t *input, size_t count)
{
    uint32_t *out = malloc(count * sizeof *out);
    CHECK(out != NULL);
    memcpy(out, input, count * sizeof *out);
    return out;
}

static unsigned opcode_count(const uint32_t *words, size_t count, unsigned opcode)
{
    unsigned found = 0;
    for (size_t i = 5; i < count; i += words[i] >> 16) {
        CHECK(words[i] >> 16 && (words[i] >> 16) <= count - i);
        found += (words[i] & 0xffff) == opcode;
    }
    return found;
}

int main(void)
{
    size_t original_count = sizeof fragment / sizeof *fragment, count = original_count;
    uint32_t *words = copy(fragment, count);
    CHECK(vk_spirv_terminate_invocations(&words, &count));
    CHECK(opcode_count(words, count, 252) == 0 && opcode_count(words, count, 4416) == 1);
    CHECK(opcode_count(words, count, 10) == 1);
    CHECK(!memcmp(words, fragment, 7 * sizeof *words));
    CHECK((words[7] & 0xffff) == 10);
    CHECK(!strcmp((const char *)(words + 8), "SPV_KHR_terminate_invocation"));
    size_t added = count - original_count;
    for (size_t i = 7; i < original_count; ++i)
        CHECK(words[i + added] == (fragment[i] == INS(1, 252) ? INS(1, 4416) : fragment[i]));
    uint32_t *unchanged = words;
    CHECK(vk_spirv_terminate_invocations(&words, &count) && words == unchanged);
    // A declared extension must not be duplicated when another kill is lowered
    words[count - 2] = INS(1, 252);
    size_t declared_count = count;
    CHECK(vk_spirv_terminate_invocations(&words, &count) && count == declared_count);
    CHECK(opcode_count(words, count, 10) == 1 && opcode_count(words, count, 4416) == 1);
    free(words);

    // Modules without discard are preserved byte for byte
    count = original_count;
    words = copy(fragment, count);
    words[count - 2] = INS(1, 253);
    unchanged = words;
    CHECK(vk_spirv_terminate_invocations(&words, &count) && words == unchanged);
    CHECK(count == original_count && opcode_count(words, count, 10) == 0);
    free(words);

    // Invalid instruction boundaries must fail without changing the caller's buffer
    for (unsigned bad = 0; bad < 4; ++bad) {
        count = original_count;
        words = copy(fragment, count);
        if (bad == 0)
            words[0] = 0;
        if (bad == 1)
            words[5] = INS(0, 17);
        if (bad == 2)
            words[count - 1] = INS(2, 56);
        if (bad == 3)
            words[count - 2] = INS(2, 252);
        unchanged = words;
        CHECK(!vk_spirv_terminate_invocations(&words, &count));
        CHECK(words == unchanged && count == original_count);
        free(words);
    }
    puts("Fragment termination preserves module layout, declarations and non-discard code");
    return 0;
}
