#pragma once

#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "cpu.h"
#include "game_layout.h"
#include "runtime_host.h"

#define MAIN_BASE 0x00200000u
#define SDK_BASE 0x02400000u
#define TLS_BASE 0x03100000u
#define TLS_SIZE 0x00100000u
#define HLE_HEAP 0x04000000u
#define HLE_HEAP_SIZE 0x04000000u
#define HEAP_BASE 0x08000000u
#define HEAP_MAX 0xa0000000u
#define ALIAS_BASE 0xa8000000u
#define ALIAS_SIZE 0x28000000u
#define STACK_BASE 0xd0000000u
#define STACK_SIZE 0x20000000u

#define LOG(...) fprintf(stderr, __VA_ARGS__)
#define FATAL(...) (fprintf(stderr, "game: " __VA_ARGS__), rt_fatal_trace())
#define HLE_CAT2(a, b) a##b
#define HLE_CAT(a, b) HLE_CAT2(a, b)
#define ENV(name) getenv(name)

typedef struct KThread KThread;
void kernel_init(void);
KThread *kernel_create_main_thread(uint32_t entry, uint32_t size, int priority);
void kernel_run_main(KThread *thread, uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3);
KThread *kernel_current_thread(void);
void kernel_map_region(uint32_t address, uint32_t size, uint32_t type, uint32_t permission);
bool kernel_mapped(uint64_t address, uint32_t size);
void guest_call(Cpu *cpu, uint32_t address);
void rt_fatal_trace(void) __attribute__((noreturn));
uint32_t nabbit_random(void);
const char *loader_symbol_at(uint32_t address, uint32_t *offset);
uint32_t ipc_connect_named_port(const char *name);
int ipc_handle_request(Cpu *cpu, uint32_t handle);

static inline const char *gstr(uint32_t address)
{
    return G2H(address);
}
