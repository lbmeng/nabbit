#include <time.h>

#include "shader_wait.h"

bool nabbit_shader_wait(pthread_mutex_t *lock, pthread_cond_t *condition, _Atomic int *state,
                        void (*promote)(void *), void *job)
{
    pthread_mutex_lock(lock);
    int status;
    while (!(status = atomic_load(state))) {
        // Translation can enqueue compilation after the first promotion
        pthread_mutex_unlock(lock);
        promote(job);
        pthread_mutex_lock(lock);
        if (atomic_load(state))
            continue;
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_nsec += 1000000;
        if (until.tv_nsec >= 1000000000) {
            ++until.tv_sec;
            until.tv_nsec -= 1000000000;
        }
        pthread_cond_timedwait(condition, lock, &until);
    }
    pthread_mutex_unlock(lock);
    return status == 1;
}
