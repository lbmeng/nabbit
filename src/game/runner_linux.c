#include <signal.h>
#include <stdio.h>
#include <unistd.h>
#include <wchar.h>

#include "runner_host.h"

#ifndef NABBIT_GAME_ASAN
// Keep fatal diagnostics async-signal-safe, including faults on guest threads
static void write_address(const char *label, size_t length, uint64_t address)
{
    char hex[17];
    for (int i = 15; i >= 0; --i, address >>= 4)
        hex[i] = "0123456789abcdef"[address & 15];
    hex[16] = '\n';
    ssize_t result = write(STDERR_FILENO, label, length);
    if (result > 0)
        result = write(STDERR_FILENO, hex, sizeof hex);
    (void)result;
}

static void guest_fault(int signal_number, siginfo_t *info, void *context)
{
    (void)context;
#define DUMP(label, address) write_address(label, sizeof label - 1, address)
    DUMP("Host memory fault at 0x", (uintptr_t)info->si_addr);
    if (runner_trace.cpu) {
        DUMP("Guest pc=0x", runner_trace.cpu->pc);
        DUMP("Guest lr=0x", runner_trace.cpu->r[14]);
        DUMP("Guest sp=0x", runner_trace.cpu->r[13]);
    }
    uint64_t begin =
        runner_trace.calls > RUNNER_TRACE_CAP ? runner_trace.calls - RUNNER_TRACE_CAP : 0;
    for (uint64_t i = begin; i < runner_trace.calls; ++i)
        DUMP("Guest entry 0x", runner_trace.recent[i % RUNNER_TRACE_CAP]);
#undef DUMP
    _exit(128 + signal_number);
}
#endif

void runner_install_fault_handler(void)
{
#ifndef NABBIT_GAME_ASAN
    struct sigaction action = {.sa_sigaction = guest_fault, .sa_flags = SA_SIGINFO | SA_RESETHAND};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGSEGV, &action, NULL) || sigaction(SIGBUS, &action, NULL))
        runner_fail("cannot install fault handler");
#endif
}

void runner_log_error(const wchar_t *message, bool preparing)
{
    (void)preparing;
    fwprintf(stderr, L"%ls\n", message);
}

int main(int argc, char **argv)
{
    return runner_main(argc, argv);
}
