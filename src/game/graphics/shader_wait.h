#pragma once

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>

bool nabbit_shader_wait(pthread_mutex_t *lock, pthread_cond_t *condition, _Atomic int *state,
                        void (*promote)(void *), void *job);
