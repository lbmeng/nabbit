#pragma once

#include "controller.h"
#include <SDL3/SDL.h>

namespace launcher {

enum class Pick {
    source,
    update,
    keys,
    game,
    install,
    firmware_zip,
    firmware_folder,
    export_save,
    import_save,
    backup,
    import_folder,
    diagnostics,
    downloads
};

struct Selection {
    Pick type;
    SDL_FileDialogType mode = SDL_FILEDIALOG_OPENFILE;
    const char *title = "open_file";
    std::string initial;
    std::string path;
    std::string error;
    std::atomic_bool done{false};
    SDL_DialogFileFilter filters[2]{};

    Selection(Pick type, const Controller &app);
};

std::shared_ptr<Selection> choose_file(SDL_Window *window, Pick type, const Controller &app);

} // namespace launcher
