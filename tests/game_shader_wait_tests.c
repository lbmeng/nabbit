#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <time.h>

#include "graphics/shader_wait.h"

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t condition;
    _Atomic int state, promotions, started, finished;
    int payload, terminal;
} Build;

static void promote(void *opaque)
{
    Build *build = opaque;
    atomic_fetch_add(&build->promotions, 1);
}

static void *waiter(void *opaque)
{
    Build *build = opaque;
    atomic_fetch_add(&build->started, 1);
    bool result =
        nabbit_shader_wait(&build->lock, &build->condition, &build->state, promote, build);
    assert(result == (build->terminal == 1));
    assert(build->payload == 0x12345678);
    atomic_fetch_add(&build->finished, 1);
    return NULL;
}

static void delayed_build(int terminal)
{
    Build build = {.terminal = terminal};
    assert(pthread_mutex_init(&build.lock, NULL) == 0);
    assert(pthread_cond_init(&build.condition, NULL) == 0);
    pthread_t threads[2];
    for (unsigned i = 0; i < 2; ++i)
        assert(pthread_create(&threads[i], NULL, waiter, &build) == 0);
    struct timespec millisecond = {0, 1000000}, delay = {0, 20000000};
    while (atomic_load(&build.started) != 2 || atomic_load(&build.promotions) < 2)
        nanosleep(&millisecond, NULL);
    nanosleep(&delay, NULL);
    assert(atomic_load(&build.finished) == 0);
    // Another job's completion must not release either pending consumer
    pthread_mutex_lock(&build.lock);
    pthread_cond_broadcast(&build.condition);
    pthread_mutex_unlock(&build.lock);
    nanosleep(&delay, NULL);
    assert(atomic_load(&build.finished) == 0);
    pthread_mutex_lock(&build.lock);
    build.payload = 0x12345678;
    atomic_store(&build.state, terminal);
    pthread_cond_broadcast(&build.condition);
    pthread_mutex_unlock(&build.lock);
    for (unsigned i = 0; i < 2; ++i)
        assert(pthread_join(threads[i], NULL) == 0);
    assert(atomic_load(&build.finished) == 2);
    pthread_cond_destroy(&build.condition);
    pthread_mutex_destroy(&build.lock);
}

int main(void)
{
    Build build = {
        .lock = PTHREAD_MUTEX_INITIALIZER, .condition = PTHREAD_COND_INITIALIZER, .state = 1};
    assert(nabbit_shader_wait(&build.lock, &build.condition, &build.state, promote, &build));
    atomic_store(&build.state, 2);
    assert(!nabbit_shader_wait(&build.lock, &build.condition, &build.state, promote, &build));
    assert(atomic_load(&build.promotions) == 0);
    pthread_cond_destroy(&build.condition);
    pthread_mutex_destroy(&build.lock);
    delayed_build(1);
    delayed_build(2);
    puts("Shader consumers wait for completion and observe failures without dropping pending work");
    return 0;
}
