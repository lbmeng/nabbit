#include "dialogs.h"

namespace launcher {

using Pending = std::shared_ptr<Selection>;

// SDL may call back from another thread, including after the window is closed
static void SDLCALL selected(void *data, const char *const *files, int)
{
    std::unique_ptr<Pending> pending(static_cast<Pending *>(data));
    auto &value = **pending;
    if (!files)
        value.error = tr("manual_hint");
    else if (*files)
        value.path = *files;
    value.done.store(true, std::memory_order_release);
}

Selection::Selection(Pick which, const Controller &app) : type(which)
{
    auto &filter = filters[0];
    switch (type) {
    case Pick::source:
    case Pick::update:
        filter = {tr("game_files"), "nsp;xci"};
        break;
    case Pick::keys:
        filter = {tr("key_files"), "keys"};
        break;
    case Pick::game:
    case Pick::install:
    case Pick::downloads:
    case Pick::firmware_folder:
    case Pick::import_folder:
        mode = SDL_FILEDIALOG_OPENFOLDER;
        title = type == Pick::import_folder ? "import_title" : "choose_folder";
        break;
    case Pick::firmware_zip:
        filter = {tr("firmware_zip"), "zip"};
        break;
    case Pick::import_save:
        title = "import_title";
        filter = {tr("nabbit_zip"), "zip"};
        break;
    case Pick::backup: {
        auto folder = app.saves().backups();
        make_dirs(folder);
        title = "restore_title";
        filter = {tr("backup_zip"), "zip"};
        initial = utf8(folder);
        break;
    }
    case Pick::export_save:
        mode = SDL_FILEDIALOG_SAVEFILE;
        title = "export_title";
        filter = {tr("save_zip"), "zip"};
        initial = "nabbit-save.zip";
        break;
    case Pick::diagnostics:
        mode = SDL_FILEDIALOG_SAVEFILE;
        title = "diagnostics_title";
        filter = {tr("diagnostics_zip"), "zip"};
        initial = "nabbit-diagnostics-" + timestamp(false) + ".zip";
        break;
    }
    if (filter.name)
        filters[1] = {tr("all_files"), "*"};
}

Pending choose_file(SDL_Window *window, Pick type, const Controller &app)
{
    auto value = std::make_shared<Selection>(type, app);
    auto props = SDL_CreateProperties();
    if (!props)
        throw std::runtime_error(SDL_GetError());
    if (value->filters[0].name) {
        SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, value->filters);
        SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, 2);
    }
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, window);
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, tr(value->title));
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_CANCEL_STRING, tr("cancel"));
    if (!value->initial.empty())
        SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, value->initial.c_str());
    SDL_ShowFileDialogWithProperties(value->mode, selected, new Pending(value), props);
    SDL_DestroyProperties(props);
    return value;
}

} // namespace launcher
