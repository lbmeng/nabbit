#include "process.h"

#include <thread>

namespace launcher {

void open_directory(const Path &path)
{
    make_dirs(path);
    open_path(path);
}

void run(const Command &command, std::chrono::seconds timeout, const Output &output,
         const Check &check)
{
    if (check)
        check();
    Child child(command, true);
    auto deadline = std::chrono::steady_clock::now() + timeout;
    char buffer[8192];
    for (;;) {
        if (check)
            check();
        if (std::chrono::steady_clock::now() >= deadline)
            fail("time_limit");
        if (auto code = child.poll()) {
            // The worker and its descendants have stopped writing
            while (size_t n = child.read(buffer, sizeof buffer))
                output({buffer, n});
            if (*code == 130)
                throw Cancelled();
            if (*code)
                throw std::runtime_error(
                    format("failed_command", {{"code", std::to_string(*code)}}));
            return;
        }
        if (size_t n = child.read(buffer, sizeof buffer))
            output({buffer, n});
        else
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

} // namespace launcher
