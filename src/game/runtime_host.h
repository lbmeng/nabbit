#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define GUEST_SPACE UINT64_C(0x100000000)
enum { GUEST_PAGE_SIZE = 4096 };

bool plat_reserve_guest(void);
void plat_commit(uint64_t address, uint64_t size);
