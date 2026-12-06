#include <windows.h>
#include <stdlib.h>
#include "nvn/nvn.h"
#undef HLE_FUNC
#define HLE_FUNC(symbol, function) static void function(Cpu *c)
#include "nvn/objects.c"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)
void rt_fatal_trace(void)
{
    abort();
}

int main(void)
{
    CHECK(VirtualAlloc(G2H(0), 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) == G2H(0));
    Cpu cpu = {0};
    cpu.r[0] = 0x1000;
    hle_nvnSamplerBuilderSetDefaults(&cpu);
    cpu.r[1] = 4;
    cpu.r[2] = 1;
    hle_nvnSamplerBuilderSetMinMagFilter(&cpu);
    cpu.r[0] = 0x2000;
    cpu.r[1] = 0x1000;
    hle_nvnSamplerInitialize(&cpu);
    CHECK(cpu.r[0] == 1);
    memcpy(G2H(0x3000), G2H(0x2000), 0x60);
    cpu.r[0] = 0x2000;
    hle_nvnSamplerFinalize(&cpu);
    cpu.r[0] = 0x3000;
    cpu.r[1] = 0x4000;
    cpu.r[2] = 0x4004;
    hle_nvnSamplerGetMinMagFilter(&cpu);
    CHECK(LD32(0x4000) == 4 && LD32(0x4004) == 1);
    cpu.r[0] = 0x2000;
    cpu.r[1] = 0x1000;
    hle_nvnSamplerInitialize(&cpu);
    cpu.r[0] = 0x3000;
    cpu.r[1] = 0x2000;
    hle_nvnSamplerCompare(&cpu);
    CHECK(cpu.r[0] == 1);
    cpu.r[0] = 0x1000;
    cpu.r[1] = 1;
    cpu.r[2] = 1;
    hle_nvnSamplerBuilderSetMinMagFilter(&cpu);
    cpu.r[0] = 0x2000;
    cpu.r[1] = 0x1000;
    hle_nvnSamplerInitialize(&cpu);
    cpu.r[0] = 0x3000;
    cpu.r[1] = 0x2000;
    hle_nvnSamplerCompare(&cpu);
    CHECK(cpu.r[0] == 0);
    cpu.r[0] = 0x3000;
    hle_nvnSamplerFinalize(&cpu);
    cpu.r[0] = 0x2000;
    hle_nvnSamplerFinalize(&cpu);
    puts("Copied samplers survive source finalization and compare by value");
    return 0;
}
