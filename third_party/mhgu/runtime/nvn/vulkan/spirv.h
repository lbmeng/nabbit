#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Replace OpKill with explicit termination; on failure leave the owned buffer unchanged
bool vk_spirv_terminate_invocations(uint32_t **words, size_t *count);
