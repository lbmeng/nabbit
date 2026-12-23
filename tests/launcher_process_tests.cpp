#include "launcher_test.h"
#include "process.h"

#include <chrono>
#include <cstdlib>
#include <thread>
#ifndef _WIN32
#include <unistd.h>
#endif

using namespace launcher;
using namespace std::chrono_literals;

int main(int argc, char **argv)
try {
    if (argc > 1) {
        if (std::string_view(argv[1]) == "leaf") {
            write_atomic("ready", "ready");
            std::this_thread::sleep_for(15s);
            return 2;
        }
        if (std::string_view(argv[1]) == "tree") {
            auto directory = fs::current_path() / "child";
#ifdef _WIN32
            Child leaf({executable_path(), {"leaf"}, directory, directory});
#else
            const auto pid = fork();
            CHECK(pid >= 0);
            if (pid == 0) {
                if (chdir(directory.c_str()))
                    _exit(3);
                execl("/proc/self/exe", "helper", "leaf", nullptr);
                _exit(4);
            }
#endif
            for (int i = 0; i < 500 && !fs::exists(directory / "ready"); ++i)
                std::this_thread::sleep_for(10ms);
            CHECK(fs::exists(directory / "ready"));
            std::cout << "ready" << std::flush;
            std::this_thread::sleep_for(15s);
            return 2;
        }
        if (std::string_view(argv[1]) == "block") {
            std::cout << "started" << std::flush;
            std::this_thread::sleep_for(15s);
            return 2;
        }
        CHECK(argc == 4);
        CHECK(!std::getenv("PYTHONHOME") && !std::getenv("PYTHONPATH"));
        CHECK(std::getenv("PYTHONNOUSERSITE")
              && std::string_view(std::getenv("PYTHONNOUSERSITE")) == "1");
        CHECK(std::getenv("PYTHONDONTWRITEBYTECODE")
              && std::string_view(std::getenv("PYTHONDONTWRITEBYTECODE")) == "1");
        CHECK(std::getenv("PYTHONPATH_EXTRA")
              && std::string_view(std::getenv("PYTHONPATH_EXTRA")) == "keep");
        CHECK(std::string_view(argv[2]) == "space & \"quote\"\\");
        CHECK(!*argv[3]);
        CHECK(fs::current_path() == user_root());
#ifndef _WIN32
        CHECK(getsid(0) == getpid());
#endif
        std::cout << std::string(81920, 'x');
        return 0;
    }
    Temporary temp;
    make_dirs(temp.user);
#ifdef _WIN32
    CHECK(SetEnvironmentVariableW(L"PythonHome", L"old"));
    CHECK(SetEnvironmentVariableW(L"PythonPath", L"old"));
    CHECK(SetEnvironmentVariableW(L"PYTHONPATH_EXTRA", L"keep"));
    CHECK(SetEnvironmentVariableW(L"PYTHONNOUSERSITE", L"0"));
    CHECK(SetEnvironmentVariableW(L"PYTHONDONTWRITEBYTECODE", L"0"));
    CHECK(SetEnvironmentVariableW(L"NABBIT_USER_DIR", temp.root.c_str()));
#else
    CHECK(!setenv("PYTHONHOME", "old", 1));
    CHECK(!setenv("PYTHONPATH", "old", 1));
    CHECK(!setenv("PYTHONPATH_EXTRA", "keep", 1));
    CHECK(!setenv("PYTHONNOUSERSITE", "0", 1));
    CHECK(!setenv("PYTHONDONTWRITEBYTECODE", "0", 1));
    CHECK(!setenv("NABBIT_USER_DIR", temp.root.c_str(), 1));
#endif
    auto child = temp.user / path_of("child 测试" + executable_path().extension().string());
    fs::copy_file(executable_path(), child);
    Command command{child, {"echo", "space & \"quote\"\\", ""}, temp.user, temp.user};
    std::string data;
    run(command, 15s, [&](auto piece) { data.append(piece); }, {});
    CHECK(data == std::string(81920, 'x'));
    command.args = {"block"};
    bool ready = false;
    rejects(
        [&] {
            run(
                command, 15s, [&](auto) { ready = true; },
                [&] {
                    if (ready) {
                        CHECK(running_in(temp.user));
                        throw Cancelled();
                    }
                });
        },
        tr("cancelled"));
    for (int i = 0; i < 200 && running_in(temp.user); ++i)
        std::this_thread::sleep_for(10ms);
    CHECK(!running_in(temp.user));
    rejects([&] { run(command, 0s, [](auto) {}, {}); }, tr("time_limit"));
    auto directory = temp.user / "child";
    make_dirs(directory);
    command.args = {"tree"};
    rejects([&] { run(command, 15s, [](auto) { throw std::runtime_error("bad event"); }, {}); },
            "bad event");
    CHECK(fs::exists(directory / "ready"));
    CHECK(fs::remove_all(directory) == 2);
    for (int i = 0; i < 200 && running_in(temp.user); ++i)
        std::this_thread::sleep_for(10ms);
    CHECK(!running_in(temp.user));
    command.program = temp.user / "missing";
    rejects([&] { Child missing(command); });
    std::cout << "Native process arguments, cancellation, output and timeout passed\n";
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
