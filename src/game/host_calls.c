#include <stdlib.h>
#include <string.h>

#include "hle.h"

enum { HOST_BASE = 0x03000100, HOST_LIMIT = 4096 };
static struct {
    char *name;
    HostFn function;
} slots[HOST_LIMIT];
static unsigned count;
static int trace_nvn = -1;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t heap_next = HLE_HEAP;

uint32_t hle_alloc(uint32_t size)
{
    uint64_t rounded = ((uint64_t)size + 63) & ~UINT64_C(63);
    pthread_mutex_lock(&lock);
    if (!size || rounded > HLE_HEAP + HLE_HEAP_SIZE - heap_next)
        FATAL("host object heap exhausted\n");
    uint32_t address = heap_next;
    heap_next += (uint32_t)rounded;
    plat_commit(GUEST_BASE + address, rounded);
    memset(G2H(address), 0, rounded);
    pthread_mutex_unlock(&lock);
    return address;
}

#ifdef __linux__
extern const HleImplEntry __start_hle_impls[], __stop_hle_impls[];
#else
__attribute__((section(".hle$a"), used)) static const HleImplEntry first[1];
__attribute__((section(".hle$z"), used)) static const HleImplEntry last[1];
#endif

static HostFn lookup_host(const char *name)
{
#ifdef __linux__
    const HleImplEntry *begin = __start_hle_impls, *end = __stop_hle_impls;
#else
    const HleImplEntry *begin = first, *end = last;
#endif
    __asm__("" : "+r"(begin), "+r"(end));
    for (const HleImplEntry *entry = begin; entry < end; ++entry)
        if (entry->name && !strcmp(entry->name, name))
            return entry->fn;
    return NULL;
}

static uint32_t resolve_host(uint32_t address)
{
    if (!address || !kernel_mapped(address, 1))
        FATAL("invalid NVN procedure name\n");
    char name[128];
    unsigned length = 0;
    for (; length < sizeof name; ++length) {
        if ((uint64_t)address + length >= GUEST_SPACE || !kernel_mapped(address + length, 1))
            FATAL("unmapped NVN procedure name\n");
        name[length] = *(char *)G2H(address + length);
        if (!name[length])
            break;
    }
    if (!length || length == sizeof name)
        FATAL("invalid NVN procedure name length\n");
    pthread_mutex_lock(&lock);
    for (unsigned i = 0; i < count; ++i) {
        if (!strcmp(slots[i].name, name)) {
            pthread_mutex_unlock(&lock);
            return HOST_BASE + i * 16;
        }
    }
    HostFn function = lookup_host(name);
    if (count == HOST_LIMIT)
        FATAL("host procedure table exhausted\n");
    unsigned index = count++;
    slots[index].name = strdup(name);
    slots[index].function = function;
    if (!slots[index].name)
        FATAL("cannot allocate host procedure name\n");
    pthread_mutex_unlock(&lock);
    return HOST_BASE + index * 16;
}

bool nabbit_host_call(Cpu *cpu)
{
    if (cpu->pc < HOST_BASE || cpu->pc >= HOST_BASE + HOST_LIMIT * 16)
        return false;
    unsigned index = (cpu->pc - HOST_BASE) / 16;
    pthread_mutex_lock(&lock);
    if ((cpu->pc - HOST_BASE) % 16 || index >= count)
        FATAL("invalid host procedure address\n");
    if (trace_nvn < 0)
        trace_nvn = getenv("NABBIT_TRACE_NVN") != NULL;
    HostFn function = slots[index].function;
    const char *name = slots[index].name;
    pthread_mutex_unlock(&lock);
    if (!function)
        FATAL("unimplemented NVN procedure %s\n", name);
    if (trace_nvn)
        LOG("[nvn] %s r0=%08x r1=%08x r2=%08x r3=%08x lr=%08x\n", name, cpu->r[0], cpu->r[1],
            cpu->r[2], cpu->r[3], cpu->r[14]);
    function(cpu);
    return true;
}

void hle_nvnBootstrapLoader(Cpu *cpu)
{
    cpu->r[0] = resolve_host(cpu->r[0]);
}
HLE_FUNC("nvnDeviceGetProcAddress", device_get_proc)
{
    RET(resolve_host(ARG(1)));
}
