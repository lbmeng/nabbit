#pragma once

#include "preparation.h"

namespace launcher {

int prepare_headless(const Bundle &bundle, std::span<char *> args,
                     SpaceQuery space = available_space);

}
