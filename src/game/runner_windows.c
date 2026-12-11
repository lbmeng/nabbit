#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "runner_host.h"
#include "kernel.h"

static LONG CALLBACK guest_fault(EXCEPTION_POINTERS *exception)
{
    if (exception->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        uint64_t address = exception->ExceptionRecord->ExceptionInformation[1];
#ifdef NABBIT_GAME_ASAN
        // Let AddressSanitizer handle its own shadow-memory page faults
        if (address < GUEST_BASE || address >= GUEST_BASE + GUEST_SPACE)
            return EXCEPTION_CONTINUE_SEARCH;
#endif
        if (address >= GUEST_BASE + HEAP_BASE
            && address < GUEST_BASE + HEAP_BASE + kernel_heap_size()) {
            MEMORY_BASIC_INFORMATION info;
            if (VirtualQuery((void *)(uintptr_t)address, &info, sizeof info)
                && info.State == MEM_RESERVE) {
                if (VirtualAlloc((void *)(uintptr_t)(address & ~(uint64_t)(GUEST_PAGE_SIZE - 1)),
                                 GUEST_PAGE_SIZE, MEM_COMMIT, PAGE_READWRITE))
                    return EXCEPTION_CONTINUE_EXECUTION;
            }
        }
        fprintf(stderr, "Host access violation at %p, address 0x%llx\n",
                exception->ExceptionRecord->ExceptionAddress,
                (unsigned long long)exception->ExceptionRecord->ExceptionInformation[1]);
        if (runner_trace.cpu)
            fprintf(stderr, "Guest pc=%08x lr=%08x sp=%08x\n", runner_trace.cpu->pc,
                    runner_trace.cpu->r[14], runner_trace.cpu->r[13]);
        runner_fail("guest memory fault");
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void runner_install_fault_handler(void)
{
    AddVectoredExceptionHandler(1, guest_fault);
}

void runner_log_error(const wchar_t *message, bool preparing)
{
    if (preparing)
        fwprintf(stderr, L"[prepare] %ls\n", message);
    else
        MessageBoxW(NULL, message, L"Nabbit - Log initialization failed", MB_OK | MB_ICONERROR);
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
    (void)instance;
    (void)previous;
    (void)command;
    (void)show;
    int argc = 0;
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), &argc);
    char **argv = wide ? calloc((size_t)argc + 1, sizeof *argv) : NULL;
    if (!argv) {
        if (wide)
            LocalFree(wide);
        return 1;
    }
    for (int i = 0; i < argc; ++i) {
        int length = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, NULL, 0, NULL, NULL);
        argv[i] = length ? malloc((size_t)length) : NULL;
        if (!argv[i]) {
            for (int j = 0; j < i; ++j)
                free(argv[j]);
            free(argv);
            LocalFree(wide);
            return 1;
        }
        WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, argv[i], length, NULL, NULL);
    }
    LocalFree(wide);
    int result = runner_main(argc, argv);
    for (int i = 0; i < argc; ++i)
        free(argv[i]);
    free(argv);
    return result;
}
