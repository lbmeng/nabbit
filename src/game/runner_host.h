#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cpu.h"

enum { RUNNER_TRACE_CAP = 16 };

typedef struct {
    uint64_t calls;
    uint32_t recent[RUNNER_TRACE_CAP];
    Cpu *cpu;
} RunnerTrace;

extern _Thread_local RunnerTrace runner_trace;

int runner_main(int argc, char **argv);
_Noreturn void runner_fail(const char *message);
void runner_install_fault_handler(void);
void runner_log_error(const wchar_t *message, bool preparing);
