#include "desktop.h"
#include "application_id.h"
#include "host_locale.h"

#include <SDL3/SDL_main.h>
#include <cstdio>
#ifndef _WIN32
#include <sys/stat.h>
extern "C" {
#include "application_icon.h"
}
#endif

using namespace launcher;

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
        auto root = executable_path().parent_path();
        auto command = argc > 1 ? std::string_view(argv[1]) : std::string_view{};
        if (argc == 2 && command == "--verify-package") {
            Bundle(root).verify([](auto &) {}, [] {});
            return 0;
        }
        if (argc == 2 && command == "--help") {
            std::puts("NabbitLauncher [--check-window | --verify-package | --print-app-id]\n"
                      "               [--play [installation]]");
            return 0;
        }
        auto user = user_root();
        Lock instance(user / "launcher.lock", "already_running");
        if (command == "--play" && argc <= 3) {
            auto path = installation(argc == 3 ? argv[2] : Inputs::load(user).install);
            auto child = start_game(path, user);
            if (argc == 3 && !nabbit_settings_set("launcher.install", utf8(path).c_str()))
                std::fprintf(stderr, "%s\n", tr("not_writable"));
            return 0;
        }
        bool probe = argc == 2 && command == "--check-window";
        if (argc != 1 && !probe)
            return 2;
        Controller app(root);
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
