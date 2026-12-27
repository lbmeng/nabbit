#include "headless.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>

namespace launcher {
namespace {

std::atomic_bool cancelled{false};
static_assert(std::atomic_bool::is_always_lock_free);

void cancel(int)
{
    cancelled.store(true, std::memory_order_relaxed);
}

[[noreturn]] void wrong(const char *id, const char *reason)
{
    throw std::invalid_argument(std::string("wrong-input ") + id + " " + reason);
}

std::string extension_of(const Path &path)
{
    auto extension = utf8(path.extension());
    for (auto &ch : extension)
        if (ch >= 'A' && ch <= 'Z')
            ch += 'a' - 'A';
    return extension;
}

bool package(const Path &path)
{
    auto extension = extension_of(path);
    return (extension == ".xci" || extension == ".nsp") && fs::is_regular_file(path);
}

Inputs arguments(std::span<char *> args)
{
    Inputs in;
    for (size_t i = 0; i < args.size(); ++i) {
        std::string_view arg = args[i];
        auto eq = arg.find('=');
        auto key = arg.substr(0, eq);
        std::string *dest = nullptr;
        if (key == "--game")
            dest = &in.game;
        else if (key == "--keys")
            dest = &in.keys;
        else if (key == "--update")
            dest = &in.update;
        else if (key == "--firmware")
            dest = &in.firmware;
        else if (key == "--install")
            dest = &in.install;
        else
            throw std::invalid_argument("Unknown preparation option. See --help.");
        if (!dest->empty())
            throw std::invalid_argument("Duplicate preparation option.");
        if (eq != arg.npos)
            *dest = arg.substr(eq + 1);
        else if (++i < args.size() && !std::string_view(args[i]).starts_with("--"))
            *dest = args[i];
        if (dest->empty())
            throw std::invalid_argument("Missing preparation option value.");
    }
    if (in.install.empty())
        in.install = utf8(managed_installation());
    if (!path_of(in.install).is_absolute())
        throw std::invalid_argument("Supply an absolute --install directory.");
    auto game = path_of(in.game);
    in.imported = !in.game.empty() && fs::is_directory(game);
    if (in.imported) {
        if (!fs::is_regular_file(game / "import.json"))
            wrong("game", "Choose the Nabbit import folder containing import.json.");
        if (!in.update.empty())
            wrong("update", "Updates require a base package.");
    } else {
        if (!package(game))
            wrong("game", "Choose an NSP, XCI or Nabbit import folder.");
        in.game.swap(in.source);
        if (!in.update.empty() && !package(path_of(in.update)))
            wrong("update", "Choose an NSP or XCI update.");
    }
    if (!in.firmware.empty()) {
        auto path = path_of(in.firmware);
        if (!fs::is_directory(path) && !(extension_of(path) == ".zip" && fs::is_regular_file(path)))
            wrong("firmware", "Choose a firmware ZIP or NCA directory.");
    }
    if (in.needs_keys() && (in.keys.empty() || !fs::is_regular_file(path_of(in.keys))))
        wrong("keys", "Choose your prod.keys file.");
    return in;
}

// Ranges describe the whole job, even when an earlier stage is reused
struct Stage {
    std::string_view name;
    unsigned begin, end;
};

constexpr Stage stages[] = {
    {"check-package", 0, 2},     {"check-cache", 2, 3},       {"download-tools", 3, 12},
    {"install-tools", 12, 25},   {"build-sdk", 14, 25},       {"import-system", 25, 28},
    {"import", 28, 35},          {"check-game", 35, 37},      {"check-source", 37, 38},
    {"check-toolchain", 38, 40}, {"configure", 40, 45},       {"compile", 45, 80},
    {"verify-source", 80, 81},   {"collect-shaders", 81, 85}, {"prepare-graphics", 85, 97},
    {"publish", 97, 99}};

class Progress {
    unsigned percent = 0;
    std::string stage;
    std::chrono::steady_clock::time_point last{};

public:
    void report(const Json &event)
    {
        auto kind = event.value("type", "");
        if (kind == "error") {
            std::fprintf(stderr, "%s\n", event.value("message", tr("preparation_failed")).c_str());
            return;
        }
        auto now = std::chrono::steady_clock::now();
        auto name = event.value(kind == "progress" ? "operation" : "stage", "");
        auto next = percent;
        if (kind == "stage" || kind == "progress") {
            for (const auto &item : stages) {
                if (item.name != name)
                    continue;
                auto done = event.value("completed", uint64_t{});
                auto total = event.value("total", uint64_t{});
                auto status = event.value("status", "");
                next = item.begin;
                if (status == "complete" || status == "reused")
                    next = item.end;
                else if (total)
                    next +=
                        unsigned((item.end - item.begin) * (double(std::min(done, total)) / total));
                break;
            }
        } else
            name.clear();
        // Do not copy raw compiler output or input paths into the launcher's protocol
        if (name.empty())
            name = stage;
        if (next <= percent && name == stage && now - last < std::chrono::seconds(15))
            return;
        percent = std::max(percent, next);
        last = now;
        stage = name;
        std::printf("progress 0.%02u %s\n", percent, label("stage", stage).c_str());
        std::fflush(stdout);
    }
};

} // namespace

int prepare_headless(const Bundle &bundle, std::span<char *> args, SpaceQuery space)
{
    try {
        auto in = arguments(args);
        std::signal(SIGINT, cancel);
        std::signal(SIGTERM, cancel);
        Progress progress;
        prepare(
            bundle, in, [&](const Json &e) { progress.report(e); }, cancelled,
            PreparationMode::Headless, space);
        std::printf("progress 1 %s\n", tr("ready"));
        return 0;
    } catch (const std::invalid_argument &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 2;
    } catch (const Cancelled &) {
        return 130;
    }
}

} // namespace launcher
