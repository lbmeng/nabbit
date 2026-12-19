#include "game_host.h"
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

enum { WORKERS = 4, RECORDS = 256, ROUNDS = 32, COMMAND_STRIDE = 0x80000 };
#ifdef _WIN32
typedef HANDLE Start;
#else
typedef pthread_barrier_t *Start;
#endif
typedef struct {
    NvnPool *pool;
    Start start;
    unsigned id;
} Worker;

#ifdef _WIN32
static DWORD WINAPI record_commands(void *argument)
{
#else
static void *record_commands(void *argument)
{
#endif
    Worker *worker = argument;
#ifdef _WIN32
    CHECK(WaitForSingleObject(worker->start, INFINITE) == WAIT_OBJECT_0);
#else
    pthread_barrier_wait(worker->start);
#endif
    for (unsigned round = 0; round < ROUNDS; ++round) {
        for (unsigned i = 0; i < RECORDS; ++i) {
            uint64_t address = worker->pool->storage + worker->id * COMMAND_STRIDE + i * 8;
            unsigned extra = 16 * (round % 4 + 1);
            CmdRec *record =
                nvn_command_write(worker->pool, address, CMD_BARRIER, sizeof(CmdRec) + extra);
            record->x[0] = ((uint64_t)worker->id << 32) | round;
            memset(record->extra, (int)i, extra);
            CHECK(nvn_command_read(address) == record);
            CHECK(record->extra[extra - 1] == (uint8_t)i);
            CHECK(nvn_command_read(COMMAND_STRIDE + i * 8)->x[0] == i);
        }
    }
    return 0;
}

static int compare_tokens(const void *a, const void *b)
{
    uint64_t left = *(const uint64_t *)a, right = *(const uint64_t *)b;
    return (left > right) - (left < right);
}

static void concurrent_storage(void)
{
    NvnPool stable = {.storage = COMMAND_STRIDE, .size = COMMAND_STRIDE};
    NvnPool recording = {.storage = 2 * COMMAND_STRIDE, .size = WORKERS * COMMAND_STRIDE};
    for (unsigned i = 0; i < RECORDS; ++i)
        nvn_command_write(&stable, stable.storage + i * 8, CMD_BARRIER, sizeof(CmdRec))->x[0] = i;
    Worker workers[WORKERS];
#ifdef _WIN32
    HANDLE start = CreateEventW(NULL, TRUE, FALSE, NULL), threads[WORKERS];
    CHECK(start != NULL);
    for (unsigned i = 0; i < WORKERS; ++i) {
        workers[i] = (Worker){&recording, start, i};
        threads[i] = CreateThread(NULL, 0, record_commands, &workers[i], 0, NULL);
        CHECK(threads[i] != NULL);
    }
    CHECK(SetEvent(start));
    CHECK(WaitForMultipleObjects(WORKERS, threads, TRUE, 30000) == WAIT_OBJECT_0);
#else
    pthread_barrier_t start;
    pthread_t threads[WORKERS];
    CHECK(!pthread_barrier_init(&start, NULL, WORKERS));
    for (unsigned i = 0; i < WORKERS; ++i) {
        workers[i] = (Worker){&recording, &start, i};
        CHECK(!pthread_create(&threads[i], NULL, record_commands, &workers[i]));
    }
    for (unsigned i = 0; i < WORKERS; ++i)
        CHECK(!pthread_join(threads[i], NULL));
    pthread_barrier_destroy(&start);
#endif
    uint64_t tokens[WORKERS * RECORDS];
    for (unsigned worker = 0; worker < WORKERS; ++worker) {
#ifdef _WIN32
        CHECK(CloseHandle(threads[worker]));
#endif
        for (unsigned i = 0; i < RECORDS; ++i) {
            uint64_t address = recording.storage + worker * COMMAND_STRIDE + i * 8;
            CmdRec *record = nvn_command_read(address);
            CHECK(record->op == CMD_BARRIER && record->size == 8);
            CHECK(record->x[0] == (((uint64_t)worker << 32) | (ROUNDS - 1)));
            CHECK(record->extra[63] == (uint8_t)i);
            tokens[worker * RECORDS + i] = LD64((uint32_t)address);
        }
    }
    qsort(tokens, WORKERS * RECORDS, sizeof *tokens, compare_tokens);
    for (unsigned i = 1; i < WORKERS * RECORDS; ++i)
        CHECK(tokens[i] != tokens[i - 1]);
    nvn_commands_release(&recording);
    CHECK(recording.commands == NULL);
    for (unsigned i = 0; i < RECORDS; ++i)
        CHECK(nvn_command_read(stable.storage + i * 8)->x[0] == i);
    NvnPool reused = {.storage = recording.storage, .size = recording.size};
    nvn_command_write(&reused, reused.storage, CMD_END, sizeof(CmdRec));
    CHECK(nvn_command_read(reused.storage)->op == CMD_END);
    nvn_commands_release(&reused);
    nvn_commands_release(&stable);
#ifdef _WIN32
    CHECK(CloseHandle(start));
#endif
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
    CHECK(test_guest_memory((WORKERS + 2) * COMMAND_STRIDE));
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
    concurrent_storage();
    puts("Command payload lifetime, callbacks, concurrent recording and reuse checks passed");
    return 0;
}
