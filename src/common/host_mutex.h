#pragma once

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
