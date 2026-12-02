#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "runner_host.h"

static LONG CALLBACK guest_fault(EXCEPTION_POINTERS *exception)
{
    if (exception->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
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

int main(int argc, char **argv)
{
    return runner_main(argc, argv);
}
