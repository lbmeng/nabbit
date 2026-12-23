#pragma once

#include "files.h"

namespace launcher {

void export_diagnostics(const Path &destination, const Path &user, const Path &workspace,
                        std::string version, bool chinese = use_chinese());

}
