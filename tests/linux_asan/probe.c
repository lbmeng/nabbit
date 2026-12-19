#include <signal.h>
#include <stdio.h>

#include "../asan_probe.h"
#include "runner_host.h"

int runner_main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    if (check_asan_stack())
        return 1;

    const int signals[] = {SIGSEGV, SIGBUS};
    struct sigaction before[2];
    for (int i = 0; i < 2; ++i) {
        if (sigaction(signals[i], NULL, &before[i]))
            return 1;
        if (before[i].sa_handler == SIG_DFL || before[i].sa_handler == SIG_IGN) {
            fprintf(stderr, "Missing ASan handler for signal %d\n", signals[i]);
            return 1;
        }
    }

    runner_install_fault_handler();
    for (int i = 0; i < 2; ++i) {
        struct sigaction after;
        if (sigaction(signals[i], NULL, &after))
            return 1;
        if (before[i].sa_flags != after.sa_flags
            || (after.sa_flags & SA_SIGINFO ? before[i].sa_sigaction != after.sa_sigaction
                                            : before[i].sa_handler != after.sa_handler)) {
            fprintf(stderr, "Game runner replaced the ASan handler for signal %d\n", signals[i]);
            return 1;
        }
    }
    return 0;
}
