#include "desktop.h"
#include "application_id.h"
#include "cache.h"
#include "headless.h"
#include "host_locale.h"

#include <SDL3/SDL_main.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#ifndef _WIN32
#include <sys/stat.h>
extern "C" {
#include "application_icon.h"
}
#endif

using namespace launcher;

static int wait_for_game(Child &child)
{
    // Keep the frontend's process alive for play time, stopping and save sync
    char bytes[8192];
    for (;;) {
        auto code = child.poll();
        while (auto n = child.read(bytes, sizeof bytes))
            std::fwrite(bytes, 1, n, stderr);
        if (code) {
#ifndef _WIN32
            if (*code < 0)
                return 128 - *code;
#endif
            return *code;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

int main(int argc, char **argv)
{
#ifndef _WIN32
    umask(0077);
    if (argc == 2 && std::string_view(argv[1]) == "--print-icon") {
        if (std::fwrite(nabbit_icon_png, 1, nabbit_icon_size, stdout) != nabbit_icon_size)
            return 1;
        return std::fflush(stdout) != 0;
    }
#endif
    if (argc == 2 && std::string_view(argv[1]) == "--print-app-id")
        return std::puts(NABBIT_APP_ID) < 0;
    char locale[HOST_LOCALE_CAP];
    set_display_locale(host_ui_locale(locale));
    try {
        auto program = executable_path();
        auto root = program.parent_path();
        auto command = argc > 1 ? std::string_view(argv[1]) : std::string_view{};
        auto payload = Payload::open(program);
        if (argc == 2 && (command == "--licenses" || command == "--version")) {
            if (!payload)
                fail("unreadable_manifest");
            Json info;
            for (auto key : {"platform", "revision", "version", "release", "channel"})
                if (payload->manifest().contains(key))
                    info[key] = payload->manifest().at(key);
            auto text = command == "--licenses" ? payload->licenses() : info.dump() + "\n";
            return std::fwrite(text.data(), 1, text.size(), stdout) == text.size() ? 0 : 1;
        }
        if (argc == 2 && command == "--verify-package") {
            Bundle(root, payload).verify([](auto &) {}, [] {});
            return 0;
        }
        if (argc == 2 && command == "--help") {
            std::puts(
                "NabbitLauncher [--check-window | --verify-package | --version | --licenses | --print-app-id]\n"
                "               [--play [installation]]\n"
                "               [--prepare-game --game PATH [--install DIR] [--keys FILE] [--update FILE] [--firmware PATH]]\n"
                "               [--cache-dir | --prepare-cache | --verify-cache | --clear-cache | --import-cache DIR]\n"
                "Supply --install unless RECOMPLAUNCHER_DATA selects the installation.");
            return 0;
        }
        configure_managed_data();
        if (argc == 2 && command == "--cache-dir") {
            std::puts(utf8(cache_path()).c_str());
            return 0;
        }
        if ((argc == 2
             && (command == "--prepare-cache" || command == "--verify-cache"
                 || command == "--clear-cache"))
            || (argc == 3 && command == "--import-cache")) {
            if (!payload)
                fail("unreadable_manifest");
            Cache cache;
            if (command == "--clear-cache") {
                cache.clear();
                return 0;
            }
            auto report = [](const Json &event) {
                auto line = event.dump(-1, ' ', false, Json::error_handler_t::replace);
                std::puts(line.c_str());
                std::fflush(stdout);
            };
            Path offline;
            if (command == "--import-cache")
                offline = fs::canonical(path_of(argv[2]));
            auto ready =
                cache.resolve(*payload, report, [] {}, offline, command == "--verify-cache");
            report({{"type", "cache"},
                    {"source", utf8(ready.component("source_root"))},
                    {"runtime", utf8(ready.component("ninja").parent_path())},
                    {"nstool", utf8(ready.component("nstool"))}});
            return 0;
        }
        auto user = user_root();
        Lock instance(user / "launcher.lock", "already_running");
        if (command == "--prepare-game")
            return prepare_headless(Bundle(root, payload),
                                    {argv + 2, static_cast<size_t>(argc - 2)});
        if (command == "--play" && argc <= 3) {
            auto path = installation(argc == 3 ? argv[2] : Inputs::load(user).install);
            const char *frontend = std::getenv("RECOMPLAUNCHER");
            bool managed =
                !managed_installation().empty() || (frontend && std::string_view(frontend) == "1");
            auto child = start_game(path, user, {}, managed);
            if (argc == 3 && managed_installation().empty()
                && !nabbit_settings_set("launcher.install", utf8(path).c_str()))
                std::fprintf(stderr, "%s\n", tr("not_writable"));
            return managed ? wait_for_game(child) : 0;
        }
        bool probe = argc == 2 && command == "--check-window";
        if (argc != 1 && !probe)
            return 2;
        Controller app(root, payload);
        Desktop desktop(app);
        do {
            desktop.poll(0);
            desktop.frame();
            if (probe)
                break;
            desktop.poll(app.busy() ? 16 : 60);
        } while (!app.done());
        return 0;
    } catch (const std::exception &error) {
        if (argc == 1)
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, tr("title"), error.what(), nullptr);
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
