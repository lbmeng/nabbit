#include "game_host.h"
#include "hle.h"

#define CHECK(test)                                            \
    do {                                                       \
        if (!(test)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #test); \
            exit(1);                                           \
        }                                                      \
    } while (0)

void hle_nvnBootstrapLoader(Cpu *cpu);
void rt_fatal_trace(void)
{
    exit(2);
}
bool kernel_mapped(uint64_t addr, uint32_t size)
{
    return addr < 0x10000 && size <= 0x10000 - addr;
}
void plat_commit(uint64_t addr, uint64_t size)
{
    (void)addr;
    (void)size;
    abort();
}

// This entry lives in a different translation unit from the bootstrap.
HLE_FUNC("nvnTestProcedure", test_procedure)
{
    RET(ARG(0) + 42);
}

int main(void)
{
    CHECK(test_guest_memory(0x10000));
    strcpy(G2H(0x1000), "nvnDeviceGetProcAddress");
    strcpy(G2H(0x1100), "nvnTestProcedure");
    Cpu cpu = {0};
    cpu.r[0] = 0x1000;
    hle_nvnBootstrapLoader(&cpu);
    uint32_t get_proc = cpu.r[0];
    cpu.pc = get_proc;
    cpu.r[1] = 0x1100;
    CHECK(nabbit_host_call(&cpu));
    uint32_t procedure = cpu.r[0];
    CHECK(procedure != get_proc);
    CHECK(nabbit_host_call(&cpu) && cpu.r[0] == procedure);
    cpu.pc = procedure;
    cpu.r[0] = 5;
    CHECK(nabbit_host_call(&cpu) && cpu.r[0] == 47);
    puts("NVN bootstrap, cross-object lookup and stable procedure handles passed");
    return 0;
}
