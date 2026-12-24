// An isolated stand-in for a prepared release and the preparation interpreter
#include "launcher_test.h"
#include "process.h"

#include <thread>
#ifdef _WIN32
#include <shellapi.h>
#else
#include <unistd.h>
#endif

using namespace launcher;
using namespace std::chrono_literals;

static int graphics(const std::vector<std::string> &args)
{
    CHECK(args.size() == 4);
    CHECK(read_file(path_of(args[2]), 1024) == "catalog");
    CHECK(user_root().filename().string().starts_with("rollback-"));
    Json report = {{"schema", 1},
                   {"programs", 2},
                   {"ready", 2},
                   {"failed", 0},
                   {"unsupported", 0},
                   {"pipelines_created", 2},
                   {"elapsed_ms", 1},
                   {"spirv_cache_hits", 1},
                   {"spirv_compiled", 1},
                   {"pipeline_cache_loaded_bytes", 0},
                   {"vendor_id", 4318},
                   {"device_id", 7040},
                   {"driver_version", 5},
                   {"api_version", 3},
                   {"renderer", std::string(64, 'a')},
                   {"pipeline_cache_uuid", std::string(32, 'b')},
                   {"status", "complete"},
                   {"cache_saved", !fs::exists("fail-graphics")}};
    write_json(path_of(args[3]), report);
    return 0;
}

static int worker(const std::vector<std::string> &args)
{
    CHECK(args.size() == 10);
    CHECK(args[1] == "-I" && args[2] == "-B" && args[3] == "-X" && args[4] == "utf8");
    CHECK(path_of(args[5]) == fs::current_path() / "tools/prepare_game.py");
    CHECK(args[6] == "--request" && args[8] == "--workspace");
    auto request = read_json(path_of(args[7]));
    auto workspace = path_of(args[9]);
    CHECK(workspace.is_absolute() && request.at("schema") == 1);
    Json event = {
        {"protocol", 1}, {"type", "task"}, {"run_id", std::string(32, 'a')}, {"status", "running"}};
    std::cout << event.dump() << std::endl;
    if (request.contains("cancel")) {
        auto path = workspace / "cancel.json";
        for (int i = 0; i < 300 && !fs::exists(path); ++i)
            std::this_thread::sleep_for(10ms);
        CHECK(read_json(path)["run_id"] == event["run_id"]);
        return 130;
    }
    event["status"] = "complete";
    std::cout << event.dump() << std::endl;
    return 0;
}

int main(int argc, char **argv)
try {
    std::vector<std::string> args;
#ifdef _WIN32
    auto wide = CommandLineToArgvW(GetCommandLineW(), &argc);
    CHECK(wide);
    for (int i = 0; i < argc; i++)
        args.push_back(utf8(Path(wide[i])));
    LocalFree(wide);
#else
    args.assign(argv, argv + argc);
    CHECK(getsid(0) == getpid());
#endif
    if (args.size() > 1 && args[1] == "--prepare-graphics")
        return graphics(args);
    if (args.size() > 1 && args[1] == "-I")
        return worker(args);
    CHECK(args.size() == 1);
    Json started = {{"user", utf8(user_root())}, {"exe", utf8(executable_path())}};
#ifdef _WIN32
    started["pid"] = GetCurrentProcessId();
#endif
    write_json("started.json", started);
    for (int i = 0; i < 500 && fs::exists("hold"); i++)
        std::this_thread::sleep_for(10ms);
    return 23;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
