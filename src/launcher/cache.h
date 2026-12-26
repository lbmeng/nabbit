#pragma once

#include "preparation.h"

namespace launcher {

Path cache_path();

// Keep the lock through the worker's lifetime so a second installation
// cannot clean or replace the compiler while the first is using it
class Cache {
public:
    Cache();
    void clear();
    void clean_staging(const Check &check) const;
    Bundle resolve(const Payload &payload, const Notify &notify, const Check &check,
                   const Path &offline = {}, bool verify_only = false) const;

private:
    Path root;
    Lock lock;
};

} // namespace launcher
