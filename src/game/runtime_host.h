#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define GUEST_SPACE UINT64_C(0x100000000)
enum { GUEST_PAGE_SIZE = 4096 };

bool plat_reserve_guest(void);
uint64_t plat_now_ns(void);
void plat_sleep_until_ns(uint64_t deadline);
void plat_commit(uint64_t address, uint64_t size);
