#pragma once

#include "process.h"

namespace launcher {

Path installation(const std::string &value);
Json installed_release(const Path &workspace, bool verify, const Check &check = {});
void recover_activation(const Path &workspace);
Child start_game(const Path &workspace, const Path &user, const Check &check = {},
                 bool supervised = false);
void rollback(const Path &workspace, const Notify &notify, const Check &check);

} // namespace launcher
