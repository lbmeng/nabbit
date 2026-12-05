#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nvn/cmdbuf.c"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)

static unsigned callbacks;
void rt_fatal_trace(void)
{
    abort();
}

void guest_call(Cpu *cpu, uint32_t address)
{
    CHECK(address == 0x3456 && cpu->r[0] == 0x200 && cpu->r[1] == 0);
    CHECK(cpu->r[2] == 16 && cpu->r[3] == 0x7890);
    NvnArgs args = {.x = {0x200, 0x100, 0x100, 256}};
    nvn_impl_nvnCommandBufferAddCommandMemory(cpu, &args);
    ++callbacks;
}

int main(void)
{
    CHECK(VirtualAlloc((void *)(uintptr_t)GUEST_BASE, 0x10000, MEM_RESERVE | MEM_COMMIT,
                       PAGE_READWRITE)
          == (void *)(uintptr_t)GUEST_BASE);
    Cpu cpu = {0};
    NvnPool pool = {.storage = 0x1000, .size = 0x1000};
    SET_HOST(0x100, &pool);
    memset(G2H(0x1000), 0xcc, 0x1000);
    NvnArgs args = {.x = {0x200}};
    nvn_impl_nvnCommandBufferInitialize(&cpu, &args);
    args.x[1] = 0x3456;
    nvn_impl_nvnCommandBufferSetMemoryCallback(&cpu, &args);
    args.x[1] = 0x7890;
    nvn_impl_nvnCommandBufferSetMemoryCallbackData(&cpu, &args);
    args.x[1] = 0x100;
    args.x[2] = 0;
    args.x[3] = 96;
    nvn_impl_nvnCommandBufferAddCommandMemory(&cpu, &args);
    nvn_impl_nvnCommandBufferBeginRecording(&cpu, &args);
    for (unsigned i = 0; i < 20; ++i) {
        ST32(0x300, 0x12340000 + i);
        args.x[1] = 0x300;
        nvn_impl_nvnCommandBufferBindChannelMaskState(&cpu, &args);
    }
    nvn_impl_nvnCommandBufferEndRecording(&cpu, &args);
    uint64_t handle = ((uint64_t)cpu.r[1] << 32) | cpu.r[0];
    CHECK(handle == 0x1000 && callbacks == 1);
    nvn_impl_nvnCommandBufferFinalize(&cpu, &args);
    CHECK(HOST(NvnCmdBuf, 0x200) == NULL);
    unsigned seen = 0, jumps = 0;
    for (unsigned guard = 0; guard < 30; ++guard) {
        CmdRec *record = nvn_command_read(handle);
        if (record->op == CMD_END)
            break;
        if (record->op == CMD_JUMP) {
            handle = record->x[0];
            ++jumps;
            continue;
        }
        if (record->op == CMD_BIND_CHANNEL_MASK) {
            uint32_t mask;
            memcpy(&mask, record->extra, sizeof mask);
            CHECK(mask == 0x12340000 + seen++);
        }
        CHECK(record->size == 8);
        handle += record->size;
    }
    CHECK(seen == 20 && jumps == 1);
    CHECK(LD64(0x1060) == UINT64_C(0xcccccccccccccccc));
    CHECK(LD64(0x1200) == UINT64_C(0xcccccccccccccccc));
    CmdRec *replacement = nvn_command_write(&pool, 0x1000, CMD_BARRIER, sizeof(CmdRec) + 4096);
    CHECK(nvn_command_read(0x1000) == replacement && replacement->op == CMD_BARRIER);
    nvn_commands_release(&pool);
    CHECK(pool.commands == NULL);
    nvn_commands_release(&pool);
    puts("Command payload lifetime, chunk callbacks, copying and reuse checks passed");
    return 0;
}
