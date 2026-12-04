#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nvn/nvn.h"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)

int main(void)
{
    CHECK(VirtualAlloc((void *)(uintptr_t)GUEST_BASE, 0x10000, MEM_RESERVE | MEM_COMMIT,
                       PAGE_READWRITE)
          == (void *)(uintptr_t)GUEST_BASE);
    Cpu cpu = {0};
    cpu.r[0] = 11;
    cpu.r[1] = 0xdeadbeef;
    cpu.r[2] = 0x76543210;
    cpu.r[3] = 0xfedcba98;
    cpu.r[13] = 0x100;
    cpu.v.f[0] = 0.25f;
    cpu.v.f[1] = -3.5f;
    ST32(0x100, 22);
    ST32(0x104, 0xaaaaaaaa);
    ST64(0x108, UINT64_C(0x123456789abcdef0));
    ST32(0x110, 33);
    NvnArgs args;
    memset(&args, 0xcc, sizeof args);
    nvn_args(&cpu, "iliflif", &args);
    CHECK(args.x[0] == 11);
    CHECK(args.x[1] == UINT64_C(0xfedcba9876543210));
    CHECK(args.x[2] == 22);
    CHECK(args.x[3] == UINT64_C(0x123456789abcdef0));
    CHECK(args.x[4] == 33 && args.x[5] == 0);
    CHECK(args.f[0] == 0.25f && args.f[1] == -3.5f);
    CHECK(cpu.r[13] == 0x100);
    for (unsigned i = 0; i < 12; ++i)
        ST32(0x100 + i * 4, 100 + i);
    nvn_args(&cpu, NULL, &args);
    CHECK(args.x[0] == 11 && args.x[1] == 0xdeadbeef);
    CHECK(args.x[4] == 100 && args.x[15] == 111);
    puts("NVN AAPCS register, alignment, stack and VFP checks passed");
    return 0;
}
