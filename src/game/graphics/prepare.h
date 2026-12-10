#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct NvnProgram;

bool vk_prepare_begin(void);
void *vk_prepare_program(struct NvnProgram *program);
int vk_prepare_poll(void *program);
bool vk_prepare_idle(void);
uint32_t vk_prepare_pipeline_count(void);
void vk_prepare_release(void *program);
int nabbit_prepare_graphics(const char *catalog_path, const char *report_path);
