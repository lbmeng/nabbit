#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "digest.h"
#include "host_random.h"
#include "runner_host.h"
#include "runtime_host.h"
#include "game_layout.h"
#include "game_languages.h"
#include "kernel.h"
#include "language.h"
#include "language_setting.h"
#include "log.h"
#include "active_profile.h"
#include "graphics/prepare.h"

extern const uint32_t main_fn_addrs[], main_fn_count, sdk_fn_addrs[], sdk_fn_count;
extern const GuestFn main_fn_ptrs[], sdk_fn_ptrs[];

_Thread_local RunnerTrace runner_trace;
const char *nabbit_image_directory;

_Noreturn void runner_fail(const char *message)
{
    fprintf(stderr, "game: %s\n", message);
    fprintf(stderr, "Recent function entries:");
    uint64_t begin =
        runner_trace.calls > RUNNER_TRACE_CAP ? runner_trace.calls - RUNNER_TRACE_CAP : 0;
    for (uint64_t i = begin; i < runner_trace.calls; ++i)
        fprintf(stderr, " %08x", runner_trace.recent[i % RUNNER_TRACE_CAP]);
    fputc('\n', stderr);
    exit(1);
}

static void map(uint32_t address, size_t size)
{
    if (!size || (uint64_t)address + size > GUEST_SPACE)
        runner_fail("invalid guest mapping");
    plat_commit(GUEST_BASE + address, size);
}

static void load_images(const char *directory)
{
    for (size_t i = 0; i < sizeof game_modules / sizeof game_modules[0]; ++i) {
        const GameModule *module = &game_modules[i];
        char path[4096];
        int length = snprintf(path, sizeof path, "%s/%s.bin", directory, module->name);
        if (length < 0 || (size_t)length >= sizeof path)
            runner_fail("module path is too long");
        FILE *file = plat_fopen_utf8(path, "rb");
        if (!file)
            runner_fail("cannot open a generated module image");
        map(module->base, module->size);
        if (fread(G2H(module->base), 1, module->size, file) != module->size || fgetc(file) != EOF)
            runner_fail("generated image size mismatch");
        fclose(file);
        unsigned char digest[GAME_DIGEST_SIZE];
        if (!game_digest(G2H(module->base), module->size, digest))
            runner_fail("cannot hash generated image");
        if (memcmp(digest, module->digest, sizeof digest))
            runner_fail("generated image hash mismatch; reconfigure the build for this game");
        fprintf(stderr, "Loaded %s at %08x, %u bytes\n", module->name, module->base, module->size);
    }
}

void nabbit_enter(Cpu *cpu, uint32_t address)
{
    runner_trace.cpu = cpu;
    runner_trace.recent[runner_trace.calls++ % RUNNER_TRACE_CAP] = address;
}

static GuestFn lookup(uint32_t address, const uint32_t *addresses, const GuestFn *functions,
                      uint32_t count)
{
    uint32_t low = 0, high = count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (addresses[middle] < address)
            low = middle + 1;
        else
            high = middle;
    }
    return low < count && addresses[low] == address ? functions[low] : NULL;
}

void guest_call(Cpu *cpu, uint32_t address)
{
    uint32_t link = cpu->r[14];
    cpu->r[14] = 0;
    cpu->pc = address;
    rt_dispatch(cpu);
    cpu->r[14] = link;
}

void rt_dispatch(Cpu *cpu)
{
    if (!cpu->pc)
        return;
    if (nabbit_host_call(cpu))
        return;
    if (cpu->pc == 0x03000000 || cpu->pc == 0x03000010) {
        size_t index = cpu->pc == 0x03000000 ? 1 : 0;
        fprintf(stderr, "Initializing %s\n", game_modules[index].name);
        if (game_modules[index].init)
            guest_call(cpu, game_modules[index].init);
        return;
    }
    if (cpu->pc & 1)
        rt_thumb(cpu, cpu->pc);
    GuestFn function = lookup(cpu->pc, main_fn_addrs, main_fn_ptrs, main_fn_count);
    if (!function)
        function = lookup(cpu->pc, sdk_fn_addrs, sdk_fn_ptrs, sdk_fn_count);
    if (!function) {
        fprintf(stderr, "Missing static function at %08x, lr=%08x\n", cpu->pc, cpu->r[14]);
        runner_fail("no interpreter or JIT fallback is available");
    }
    __attribute__((musttail)) return function(cpu);
}

void rt_fatal_trace(void)
{
    runner_fail("Horizon runtime stopped");
}

void rt_bkpt(Cpu *cpu, uint32_t immediate, uint32_t pc)
{
    (void)cpu;
    fprintf(stderr, "Guest BKPT %x at %08x\n", immediate, pc);
    runner_fail("guest breakpoint");
}

void rt_udf(Cpu *cpu, uint32_t pc)
{
    (void)cpu;
    fprintf(stderr, "Unsupported instruction or generated fallthrough at %08x\n", pc);
    runner_fail("static instruction coverage gap");
}

void rt_thumb(Cpu *cpu, uint32_t pc)
{
    (void)cpu;
    fprintf(stderr, "Thumb transfer at %08x\n", pc);
    runner_fail("Thumb execution is not implemented");
}

uint32_t nabbit_random(void)
{
    uint32_t value;
    if (!host_random_bytes(&value, sizeof value))
        runner_fail("host random generator failed");
    return value;
}

const char *loader_symbol_at(uint32_t address, uint32_t *offset)
{
    (void)address;
    *offset = 0;
    return NULL;
}

int runner_main(int argc, char **argv)
{
    bool preparing = argc == 4 && !strcmp(argv[1], "--prepare-graphics");
    wchar_t log_error[NABBIT_LOG_ERROR_CAP];
    if (!nabbit_log_init(log_error)) {
        runner_log_error(log_error, preparing);
        return 1;
    }
    if (argc == 2 && !strcmp(argv[1], "--help")) {
        puts("nabbit-game [generated-image-directory]\n"
             "nabbit-game --prepare-graphics shader-catalog report-json\n"
             "Without an argument, load the generated directory beside the executable");
        return 0;
    }
    if (preparing)
        return nabbit_prepare_graphics(argv[2], argv[3]);
    char image_directory[32768];
    if (argc == 1) {
        if (!plat_exe_path(image_directory, sizeof image_directory))
            runner_fail("cannot locate the executable");
        char *separator = strrchr(image_directory, plat_path_separator);
        if (!separator
            || sizeof image_directory - (size_t)(separator + 1 - image_directory)
                   < sizeof "generated")
            runner_fail("executable directory is too long");
        memcpy(separator + 1, "generated", sizeof "generated");
        nabbit_image_directory = image_directory;
    } else if (argc == 2) {
        nabbit_image_directory = argv[1];
    } else {
        runner_fail("supply at most one generated image directory, or --help");
    }
    if (!plat_reserve_guest())
        runner_fail("cannot reserve the guest address window");
    runner_install_fault_handler();
    load_images(nabbit_image_directory);
    if (!GAME_STACK_SIZE || GAME_STACK_SIZE > 64 * 1024 * 1024 || GAME_STACK_SIZE % GUEST_PAGE_SIZE)
        runner_fail("unsupported main stack size");
    nabbit_profile_init();
    nabbit_language_setting_load(GAME_LANGUAGE_MASK);
    nabbit_language_init(GAME_LANGUAGE_MASK, nabbit_language_setting());
    kernel_init();
    nabbit_ui_init();
    KThread *thread = kernel_create_main_thread(GAME_START, GAME_STACK_SIZE, GAME_THREAD_PRIORITY);
    fprintf(stderr, "Starting SDK at %08x with %u main and %u SDK static functions\n", GAME_START,
            main_fn_count, sdk_fn_count);
    kernel_run_main(thread, thread->handle, 0, 0x03000000, 0x03000010);
    nabbit_ui_run();
    pthread_join(thread->host, NULL);
    fprintf(stderr, "Guest main thread returned\n");
    return 0;
}
