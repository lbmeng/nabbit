#include "game_memory_tests.h"

void rt_fatal_trace(void)
{
    abort();
}

int main(void)
{
    check_guest_mapping();
    puts("Linux guest protections passed");
    return 0;
}
