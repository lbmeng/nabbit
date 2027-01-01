#include "controller.h"
#include "cache.h"
#include "diagnostics.h"
#include "host_text.h"

#include <SDL3/SDL_thread.h>
#include <algorithm>

namespace launcher {

using namespace std::chrono_literals;

static std::string trim(std::string value)
{
    value.erase(0, value.find_first_not_of(" \t\n\r"));
    value.erase(value.find_last_not_of(" \t\n\r") + 1);
    return value;
}

static void record_sdk_error(std::string &diagnostic, const std::string &line)
{
    // Keep Ninja's failed target until the first tool reports a specific error
    if (!diagnostic.empty() && !diagnostic.starts_with("FAILED:"))
        return;
    bool error = line.find("error:") != line.npos || line.starts_with("CMake Error")
                 || line.starts_with("LLVM ERROR:") || line.starts_with("CreateProcess failed");
    bool target = diagnostic.empty() && line.starts_with("FAILED:");
    if (!error && !target)
        return;
    // Leave long commands in the activity log and keep the dialog readable
    size_t length = std::min<size_t>(line.size(), 1024);
    while (length && length < line.size() && (line[length] & 0xc0) == 0x80)
        --length;
    diagnostic = trim(line.substr(0, length));
}

static const char *operation(Work action)
{
    if (action == Work::tools || action == Work::verify_tools || action == Work::clear_tools)
        return tr("tool_cache");
    if (action == Work::diagnostic)
        return tr("diagnostics_action");
    if (action == Work::rollback)
        return tr("rollback_action");
    return tr("save_action");
}

Controller::Controller(const Path &root, std::shared_ptr<Payload> payload)
    : user(user_root()), inputs(Inputs::load(user)), bundle(root, std::move(payload))
{
    auto code = setting("game.language", "auto");
    for (size_t i = 0; i < std::size(languages); ++i)
        if (languages[i].code == code)
            language = i;
    refresh_profiles();
    refresh_install();
}

Controller::~Controller()
{
    cancelled = true;
    {
        std::lock_guard guard(mutex);
        discard = true;
    }
    space.notify_all();
    if (job.valid())
        job.wait();
}

void Controller::refresh_profiles()
{
    check_host(nabbit_load_profiles(&profiles));
    selected = profiles.active;
    save_note = format("profile_note", {{"name", profiles.profiles[selected].name}});
}

Saves Controller::saves() const
{
    if (selected >= profiles.count)
        fail("choose_profile");
    return Saves(user, profiles.profiles[selected].id);
}

void Controller::edit_profile(const std::string &name, bool rename)
{
    auto value = trim(name);
    if (value.empty() || value.size() > 31 || !host_utf8(value.c_str()))
        fail("invalid_name");
    auto index = selected;
    if (rename) {
        if (index >= profiles.count)
            fail("choose_profile");
        check_host(nabbit_rename_profile(profiles.profiles[index].id, value.c_str()));
    } else {
        if (profiles.count == NABBIT_PROFILE_LIMIT)
            fail("profile_limit");
        check_host(nabbit_create_profile(value.c_str()));
    }
    refresh_profiles();
    if (rename && index < profiles.count)
        selected = index;
}

void Controller::use_profile()
{
    if (selected >= profiles.count)
        fail("choose_profile");
    check_host(nabbit_select_profile(profiles.profiles[selected].id));
    refresh_profiles();
}

void Controller::set_language(size_t index)
{
    if (index >= std::size(languages))
        fail("invalid_input");
    check_host(nabbit_settings_set("game.language", languages[index].code));
    language = index;
}

void Controller::install_changed()
{
    ready = previous = false;
    refresh_due = std::chrono::steady_clock::now() + 200ms;
    status = tr("checking_install");
}

void Controller::refresh_install()
{
    ready = previous = false;
    status = tr(refresh_due ? "select_install" : "select_inputs");
    refresh_due.reset();
    try {
        auto path = installation(trim(inputs.install));
        previous = fs::is_regular_file(path / "previous-build.json");
        installed_release(path, false);
        ready = true;
        status = tr("ready");
    } catch (const std::exception &) {
        // A new installation and a partial path are both normal while editing
    }
}

void Controller::append(std::string_view content)
{
    if (content.size() > 16384)
        content.remove_prefix(content.size() - 16384);
    details.append(content);
    if (details.size() > 256 * 1024) {
        auto begin = details.size() - 192 * 1024;
        while (begin < details.size() && (details[begin] & 0xc0) == 0x80)
            ++begin;
        details.erase(0, begin);
    }
    auto count = std::count(details.begin(), details.end(), '\n');
    if (count > 500) {
        size_t at = 0;
        while (count-- > 400)
            at = details.find('\n', at) + 1;
        details.erase(0, at);
    }
}

void Controller::report(const std::string &message)
{
    error = message;
    if (sdk_diagnostic && !busy()) {
        error = format("sdk_failed", {{"error", message}});
        if (!sdk_diagnostic->empty())
            error += "\n\n" + *sdk_diagnostic;
    }
    append(error + "\n");
}

void Controller::event(const Json &value)
{
    auto kind = value.value("type", "");
    if (kind == "stage") {
        auto state = value.value("status", "");
        auto stage = value.value("stage", tr("preparation"));
        sdk_diagnostic.reset();
        if (stage == "build-sdk" && state == "running")
            sdk_diagnostic.emplace();
        status = format("stage_status",
                        {{"stage", label("stage", stage)}, {"status", label("status", state)}});
        append(status + "\n");
        progress = state == "running" ? 0 : 1;
    } else if (kind == "progress") {
        auto total = value.value("total", uint64_t(0));
        auto count = value.value("completed", uint64_t(0));
        if (total) {
            progress = std::min(1.f, float(count) / float(total));
            status = format("stage_progress",
                            {{"stage", label("stage", value.value("operation", tr("preparation")))},
                             {"completed", number(count)},
                             {"total", number(total)}});
        }
    } else if (kind == "output") {
        auto text = value.value("text", "");
        append(text);
        if (sdk_diagnostic)
            record_sdk_error(*sdk_diagnostic, text);
    } else if (kind == "error")
        append(value.value("message", tr("preparation_failed")) + "\n");
    else if (kind == "log")
        log = path_of(value.at("path").get<std::string>());
}

void Controller::post(const Json &value)
{
    std::unique_lock guard(mutex);
    space.wait(guard, [this] { return discard || queue.size() < 256; });
    if (!discard)
        queue.push_back(value);
}

void Controller::drain()
{
    std::deque<Json> pending;
    {
        std::lock_guard guard(mutex);
        pending.swap(queue);
    }
    space.notify_one();
    for (auto &item : pending) {
        try {
            event(item);
        } catch (const std::exception &) {
            report(tr("invalid_progress"));
        }
    }
}

void Controller::start(Work work, const Path &path)
{
    if (busy() || closing || work == Work::idle || selected >= profiles.count)
        return;
    if ((work == Work::play || work == Work::rollback) && game)
        return;
    auto options = inputs;
    for (auto field : {&options.source, &options.update, &options.game, &options.firmware,
                       &options.keys, &options.install})
        *field = trim(*field);
    if (work == Work::prepare)
        bundle.request(options);
    cancelled = false;
    job = std::async(std::launch::async, &Controller::execute, this, work, std::move(options),
                     std::string(profiles.profiles[selected].id), path);
    action = work;
    refresh_due.reset();
    progress = 0;
    if (work == Work::prepare)
        status = tr("checking_setup");
    else if (work == Work::play)
        status = tr("starting");
    else
        status = format("working", {{"operation", operation(work)}});
    if (work >= Work::backup)
        save_note = tr("saving");
}

Controller::Result Controller::execute(Work work, Inputs options, std::string profile, Path path)
{
    // std::async threads do not run SDL's thread exit handler
    struct Cleanup {
        ~Cleanup()
        {
            SDL_CleanupTLS();
        }
    } cleanup;
    Notify notify = [this](const auto &value) { post(value); };
    Check check = [this] {
        if (cancelled)
            throw Cancelled();
    };
    if (work == Work::tools || work == Work::verify_tools || work == Work::clear_tools) {
        if (!bundle.payload())
            fail("unreadable_manifest");
        Cache cache;
        if (work == Work::clear_tools) {
            cache.clear();
            return {tr("cache_cleared"), {}};
        }
        cache.resolve(*bundle.payload(), notify, check, path, work == Work::verify_tools);
        return {tr("cache_ready"), {}};
    }
    if (work == Work::prepare) {
        prepare(bundle, options, notify, cancelled);
        return {tr("prepared"), {}};
    }
    if (work == Work::play) {
        auto workspace = installation(options.install);
        Child child = start_game(workspace, user, check);
        try {
            auto value = utf8(workspace);
            if (setting("launcher.install") != value)
                check_host(nabbit_settings_set("launcher.install", value.c_str()));
        } catch (const std::exception &ex) {
            post({{"type", "error"},
                  {"message", format("install_save_error", {{"error", ex.what()}})}});
        }
        return {tr("started"), std::move(child)};
    }
    if (work == Work::rollback) {
        rollback(installation(options.install), notify, check);
        return {tr("rolled_back"), {}};
    }
    if (work == Work::diagnostic) {
        export_diagnostics(path, user, installation(options.install), bundle.version());
        return {format("diagnostics_saved", {{"path", utf8(path)}}), {}};
    }
    Saves store(user, profile);
    if (work == Work::backup)
        return {format("backed_up", {{"path", utf8(store.backup())}}), {}};
    if (work == Work::export_save)
        return {format("exported", {{"path", utf8(store.export_to(path))}}), {}};
    if (work == Work::prune)
        return {format("cleaned", {{"count", number(store.prune().size())}}), {}};
    auto result = store.restore(path, check);
    if (result.backup.empty())
        return {tr("imported"), {}};
    return {format("imported_backup", {{"path", utf8(result.backup)}}), {}};
}

void Controller::finish()
{
    auto work = action;
    action = Work::idle;
    drain();
    refresh_install();
    try {
        auto result = job.get();
        if (result.game)
            game = std::move(result.game);
        if (work >= Work::backup)
            save_note = result.message;
        status = std::move(result.message);
        progress = 1;
    } catch (const Cancelled &) {
        status = work == Work::prepare
                     ? tr("cancelled")
                     : format("operation_cancelled", {{"operation", operation(work)}});
    } catch (const std::exception &ex) {
        status = work == Work::play || work == Work::prepare
                     ? tr("failed")
                     : format("operation_failed", {{"operation", operation(work)}});
        if (work >= Work::backup)
            save_note = tr("save_error");
        report(ex.what());
    }
    sdk_diagnostic.reset();
    append(status + "\n");
}

void Controller::tick()
{
    if (refresh_due && std::chrono::steady_clock::now() >= *refresh_due)
        refresh_install();
    if (busy()) {
        drain();
        if (job.wait_for(0s) == std::future_status::ready)
            finish();
    }
    if (game) {
        if (auto code = game->poll()) {
            game.reset();
            if (!busy()) {
                refresh_install();
                if (*code)
                    status = format("exited", {{"code", std::to_string(*code)}});
            }
        }
    }
}

void Controller::open_log()
{
    if (log.extension() == ".log" && fs::is_regular_file(log))
        open_path(log);
    else
        open_directory(installation(trim(inputs.install)) / "logs");
}

void Controller::cancel()
{
    if (!cancellable())
        return;
    cancelled = true;
    status = tr(preparing() ? "cancelling_preparation" : "cancelling_operation");
}

void Controller::close()
{
    closing = true;
    if (busy())
        cancelled = true;
}

} // namespace launcher
