#include <stdlib.h>

#include "kernel.h"
#include "runner_host.h"
#include "runtime_host.h"

#define CHECK(test)                                            \
    do {                                                       \
        if (!(test)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #test); \
            exit(1);                                           \
        }                                                      \
    } while (0)

static unsigned child_calls;

void rt_fatal_trace(void)
{
    exit(1);
}
const char *loader_symbol_at(uint32_t address, uint32_t *offset)
{
    (void)address;
    *offset = 0;
    return NULL;
}
uint32_t ipc_connect_named_port(const char *name)
{
    (void)name;
    abort();
}
int ipc_handle_request(Cpu *cpu, uint32_t handle)
{
    (void)cpu;
    (void)handle;
    abort();
}
uint32_t nabbit_random(void)
{
    return 0x12345678;
}

_Noreturn void runner_fail(const char *message)
{
    fprintf(stderr, "%s\n", message);
    exit(1);
}

void guest_call(Cpu *cpu, uint32_t address)
{
    if (address == 2) {
        __atomic_fetch_add(&child_calls, 1, __ATOMIC_SEQ_CST);
        rt_svc(cpu, 0x0a, 0);
        abort();
    }
    CHECK(address == 1);
    CHECK(cpu->tpidruro >= TLS_BASE);
    CHECK(kernel_current_thread() != NULL);
    cpu->r[0] = 0;
    cpu->r[1] = 4;
    cpu->r[2] = 0xffff8001;
    cpu->r[3] = 0;
    rt_svc(cpu, 0x29, 0);
    CHECK(cpu->r[0] == 0 && cpu->r[1] == HEAP_BASE && cpu->r[2] == 0);
    cpu->r[1] = 0x200000;
    rt_svc(cpu, 0x01, 0);
    CHECK(cpu->r[0] == 0 && cpu->r[1] == HEAP_BASE && kernel_heap_size() == 0x200000);
    cpu->r[0] = cpu->r[13] - 0x100;
    cpu->r[2] = HEAP_BASE;
    rt_svc(cpu, 0x06, 0);
    CHECK(cpu->r[0] == 0 && LD64(cpu->r[13] - 0x100) == HEAP_BASE);
    CHECK(LD64(cpu->r[13] - 0xf8) == 0x200000);
    CHECK(LD32(cpu->r[13] - 0xf0) == 5);
    cpu->r[1] = HEAP_MAX + 0x1000;
    rt_svc(cpu, 0x01, 0);
    CHECK(cpu->r[0] == 0xd001 && kernel_heap_size() == 0x200000);

    rt_svc(cpu, 0x45, 0);
    CHECK(cpu->r[0] == 0);
    uint32_t writable = cpu->r[1], readable = cpu->r[2];
    cpu->r[0] = writable;
    rt_svc(cpu, 0x11, 0);
    CHECK(cpu->r[0] == 0);
    ST32(cpu->r[13] - 0x80, readable);
    cpu->r[0] = 0;
    cpu->r[1] = cpu->r[13] - 0x80;
    cpu->r[2] = 1;
    cpu->r[3] = 0;
    rt_svc(cpu, 0x18, 0);
    CHECK(cpu->r[0] == 0 && cpu->r[1] == 0);
    cpu->r[0] = readable;
    rt_svc(cpu, 0x17, 0);
    CHECK(cpu->r[0] == 0);
    cpu->r[0] = 0;
    cpu->r[1] = cpu->r[13] - 0x80;
    cpu->r[2] = 1;
    cpu->r[3] = 0;
    rt_svc(cpu, 0x18, 0);
    CHECK(cpu->r[0] == 0xea01);

    kernel_map_region(STACK_BASE, 0x10000, 0xb, 3);
    cpu->r[0] = 44;
    cpu->r[1] = 2;
    cpu->r[2] = 0;
    cpu->r[3] = STACK_BASE + 0x10000;
    cpu->r[4] = 0;
    rt_svc(cpu, 0x08, 0);
    CHECK(cpu->r[0] == 0);
    uint32_t child = cpu->r[1];
    cpu->r[0] = child;
    rt_svc(cpu, 0x09, 0);
    CHECK(cpu->r[0] == 0);
    ST32(cpu->r[13] - 0x80, child);
    cpu->r[0] = 1000000000;
    cpu->r[1] = cpu->r[13] - 0x80;
    cpu->r[2] = 1;
    cpu->r[3] = 0;
    rt_svc(cpu, 0x18, 0);
    CHECK(cpu->r[0] == 0 && cpu->r[1] == 0);
    CHECK(__atomic_load_n(&child_calls, __ATOMIC_SEQ_CST) == 1);
    CHECK(!pthread_join(((KThread *)handle_get(child))->host, NULL));
    cpu->r[0] = child;
    rt_svc(cpu, 0x16, 0);
    CHECK(cpu->r[0] == 0 && handle_get(child) == NULL);
}

int main(void)
{
    CHECK(plat_reserve_guest());
    kernel_init();
    KThread *thread = kernel_create_main_thread(1, 0x10000, 44);
    kernel_run_main(thread, 0, 0, 0, 0);
    CHECK(!pthread_join(thread->host, NULL));
    puts("Kernel memory, event and thread checks passed");
    return 0;
}
