#pragma once

#include "files.h"

#include <chrono>
#include <optional>
#include <string_view>
#include <vector>

namespace launcher {

inline constexpr HostChar user_prefix[] = HOST_USER_DIR_ENV HOST_PATH("=");
inline constexpr HostChar no_site[] = HOST_PATH("PYTHONNOUSERSITE=1");
inline constexpr HostChar no_bytecode[] = HOST_PATH("PYTHONDONTWRITEBYTECODE=1");

template <class Matches> bool replaced_variable(bool set_user, Matches matches)
{
    return matches(HOST_PATH("PYTHONHOME=")) || matches(HOST_PATH("PYTHONPATH="))
           || matches(HOST_PATH("PYTHONNOUSERSITE="))
           || matches(HOST_PATH("PYTHONDONTWRITEBYTECODE=")) || (set_user && matches(user_prefix));
}

struct Command {
    Path program;
    std::vector<std::string> args;
    Path directory;
    Path user;
};

// Standalone games outlive the launcher. Supervised commands own a pipe
// and a process group or Windows job, including games run by a frontend.
class Child {
public:
    explicit Child(const Command &command, bool supervised = false);
    ~Child();
    Child(Child &&) noexcept;
    Child &operator=(Child &&) noexcept;
    std::optional<int> poll();
    size_t read(char *buffer, size_t capacity);

private:
    struct State;
    std::unique_ptr<State> state;
};

using Output = std::function<void(std::string_view)>;
void run(const Command &command, std::chrono::seconds timeout, const Output &output,
         const Check &check);
Path executable_path();
bool running_in(const Path &directory);
bool executable(const Path &path);
void open_path(const Path &path);
void open_directory(const Path &path);
std::string platform_version();

} // namespace launcher
