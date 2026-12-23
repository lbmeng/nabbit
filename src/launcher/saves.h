#pragma once

#include "files.h"

#include <vector>

namespace launcher {

struct RestoreResult {
    std::string generation;
    Path backup;
};

class Saves {
public:
    Saves(const Path &user, std::string profile);
    const Path &folder() const
    {
        return root;
    }
    const Path &backups() const
    {
        return backup_root;
    }
    Path export_to(const Path &destination) const;
    Path backup() const;
    RestoreResult restore(const Path &source, const Check &before_commit = {}) const;
    std::vector<std::string> prune(size_t keep = 5) const;

private:
    Lock lock() const;
    Path current(bool optional) const;
    Path export_locked(const Path &destination) const;
    Path backup_locked() const;
    std::string profile;
    Path save_root, root, backup_root;
};

} // namespace launcher
