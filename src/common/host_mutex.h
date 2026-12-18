#pragma once

// Use the native lock on each platform
#ifdef _WIN32
#include <windows.h>
typedef SRWLOCK HostMutex;
#define HOST_MUTEX_INIT SRWLOCK_INIT
static inline void host_lock(HostMutex *lock)
{
    AcquireSRWLockExclusive(lock);
}
static inline void host_unlock(HostMutex *lock)
{
    ReleaseSRWLockExclusive(lock);
}
#else
#include <pthread.h>
typedef pthread_mutex_t HostMutex;
#define HOST_MUTEX_INIT PTHREAD_MUTEX_INITIALIZER
static inline void host_lock(HostMutex *lock)
{
    pthread_mutex_lock(lock);
}
static inline void host_unlock(HostMutex *lock)
{
    pthread_mutex_unlock(lock);
}
#endif
