#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif

EXPORT int nabbit_decode_yaz0(const uint8_t *input, size_t input_size, uint8_t *output,
                              size_t output_size)
{
    if (!input || input_size < 16 || (!output && output_size) || output_size > 256u * 1024u * 1024u)
        return 0;
    if (input[0] != 'Y' || input[1] != 'a' || input[2] != 'z' || input[3] != '0')
        return 0;
    uint32_t declared =
        (uint32_t)input[4] << 24 | (uint32_t)input[5] << 16 | (uint32_t)input[6] << 8 | input[7];
    if (declared != output_size)
        return 0;
    size_t read = 16, written = 0;
    while (written < output_size) {
        if (read == input_size)
            return 0;
        unsigned flags = input[read++];
        for (unsigned bit = 0x80; bit && written < output_size; bit >>= 1) {
            if (flags & bit) {
                if (read == input_size)
                    return 0;
                output[written++] = input[read++];
                continue;
            }
            if (input_size - read < 2)
                return 0;
            unsigned code = (unsigned)input[read] << 8 | input[read + 1];
            read += 2;
            size_t length = code >> 12, distance = (code & 0xfff) + 1;
            if (length)
                length += 2;
            else {
                if (read == input_size)
                    return 0;
                length = input[read++] + 0x12;
            }
            if (distance > written || length > output_size - written)
                return 0;
            for (size_t i = 0; i < length; ++i, ++written)
                output[written] = output[written - distance];
        }
    }
    return 1;
}
