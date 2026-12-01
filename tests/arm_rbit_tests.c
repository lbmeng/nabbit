#include "cpu.h"

int main(void)
{
    if (rbit32(0) || rbit32(UINT32_MAX) != UINT32_MAX)
        return 1;
    if (rbit32(0x01234567u) != 0xe6a2c480u)
        return 1;
    for (unsigned i = 0; i < 32; ++i)
        if (rbit32(1u << i) != (1u << (31 - i)))
            return 1;
    return 0;
}
