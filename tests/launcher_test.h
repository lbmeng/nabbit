#pragma once

#include "files.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

#define CHECK(condition)                                                                    \
    do {                                                                                    \
        if (!(condition))                                                                   \
            throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) \
                                     + ": " #condition);                                    \
    } while (0)

template <class F> void rejects(F action, std::string_view message = {})
{
    try {
        action();
    } catch (const std::exception &error) {
        if (std::string_view(error.what()).find(message) == std::string_view::npos)
            throw;
        return;
    }
    throw std::runtime_error("Unexpected success");
}

struct Temporary {
    // Publish the same long, canonical paths as the preparation worker, even
    // when a Windows runner supplies an 8.3 alias for its temporary directory
    launcher::Path root = launcher::fs::canonical(launcher::fs::temp_directory_path())
                          / ("nabbit-" + launcher::random_id());
    launcher::Path user = root / launcher::path_of("配置 files");

    Temporary()
    {
        CHECK(launcher::fs::create_directory(root));
#ifdef _WIN32
        CHECK(SetEnvironmentVariableW(L"NABBIT_USER_DIR", user.c_str()));
#else
        CHECK(setenv("NABBIT_USER_DIR", user.c_str(), 1) == 0);
#endif
    }
    ~Temporary()
    {
        std::error_code ignored;
        launcher::fs::remove_all(root, ignored);
    }
};
