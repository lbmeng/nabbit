#include "host_mutex.h"
#include <stdlib.h>
#include <string.h>

#include "nvn/nvn.h"

// World maps retain tens of thousands of command records across pools
enum { COMMAND_BUCKETS = 65536 };
typedef struct NvnCommandEntry {
    struct NvnCommandEntry *hash_next, *pool_next;
    NvnPool *pool;
    CmdRec *record;
    uint32_t address, capacity;
    uint64_t token;
} NvnCommandEntry;

static NvnCommandEntry *buckets[COMMAND_BUCKETS];
static HostMutex command_lock = HOST_MUTEX_INIT;
static uint64_t next_token;

static unsigned bucket(uint32_t address)
{
    return (address >> 3) % COMMAND_BUCKETS;
}

CmdRec *nvn_command_write(NvnPool *pool, uint64_t address, uint32_t op, uint32_t size)
{
    if (!pool || address < pool->storage || address > UINT32_MAX - 7
        || address - pool->storage > pool->size || pool->size - (address - pool->storage) < 8
        || size < sizeof(CmdRec) || size > 64 * 1024 * 1024)
        FATAL("invalid command record allocation\n");
    host_lock(&command_lock);
    unsigned index = bucket((uint32_t)address);
    NvnCommandEntry *entry = buckets[index];
    while (entry && entry->address != address)
        entry = entry->hash_next;
    if (!entry) {
        entry = calloc(1, sizeof *entry);
        if (!entry)
            FATAL("cannot allocate command entry\n");
        entry->pool = pool;
        entry->address = (uint32_t)address;
        entry->hash_next = buckets[index];
        buckets[index] = entry;
        entry->pool_next = pool->commands;
        pool->commands = entry;
    }
    if (entry->pool != pool)
        FATAL("overlapping command memory pools\n");
    if (entry->capacity < size) {
        CmdRec *record = realloc(entry->record, size);
        if (!record)
            FATAL("cannot allocate command payload\n");
        entry->record = record;
        entry->capacity = size;
    }
    memset(entry->record, 0, sizeof *entry->record);
    entry->record->op = op;
    entry->record->size = 8;
    entry->token = ++next_token;
    ST64((uint32_t)address, entry->token);
    CmdRec *result = entry->record;
    host_unlock(&command_lock);
    return result;
}

CmdRec *nvn_command_read(uint64_t address)
{
    if (address > UINT32_MAX - 7)
        FATAL("invalid command handle\n");
    host_lock(&command_lock);
    NvnCommandEntry *entry = buckets[bucket((uint32_t)address)];
    while (entry && entry->address != address)
        entry = entry->hash_next;
    if (!entry || LD64((uint32_t)address) != entry->token)
        FATAL("missing or overwritten command record at %08llx\n", (unsigned long long)address);
    CmdRec *result = entry->record;
    host_unlock(&command_lock);
    return result;
}

void nvn_commands_release(NvnPool *pool)
{
    host_lock(&command_lock);
    NvnCommandEntry *entry = pool->commands;
    while (entry) {
        NvnCommandEntry **link = &buckets[bucket(entry->address)];
        while (*link != entry)
            link = &(*link)->hash_next;
        *link = entry->hash_next;
        NvnCommandEntry *next = entry->pool_next;
        free(entry->record);
        free(entry);
        entry = next;
    }
    pool->commands = NULL;
    host_unlock(&command_lock);
}
