#pragma once

#include "preparation.h"
#include "releases.h"
#include "saves.h"

#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>

namespace launcher {

enum class Work {
    idle,
    prepare,
    play,
    rollback,
    diagnostic,
    tools,
    verify_tools,
    clear_tools,
    backup,
    restore,
    export_save,
    prune
};

struct Language {
    const char *code;
    const char *name;
};
inline constexpr Language languages[] = {
    {"auto", nullptr},         {"zh-Hans", "简体中文"},
    {"zh-Hant", "繁體中文"},   {"en-US", "English (US)"},
    {"en-GB", "English (UK)"}, {"ja", "日本語"},
    {"fr", "Français"},        {"fr-CA", "Français (Canada)"},
    {"de", "Deutsch"},         {"it", "Italiano"},
    {"es", "Español"},         {"es-419", "Español (Latinoamérica)"},
    {"nl", "Nederlands"},      {"pt", "Português"},
    {"ru", "Русский"},         {"ko", "한국어"}};

class Controller {
public:
    explicit Controller(const Path &root, std::shared_ptr<Payload> payload = {});
    ~Controller();
    void tick();
    void cancel();
    void close();
    void start(Work action, const Path &path = {});
    void event(const Json &value);
    void report(const std::string &message);
    void install_changed();
    void refresh_install();
    void refresh_profiles();
    void edit_profile(const std::string &name, bool rename);
    void use_profile();
    void set_language(size_t index);
    void open_log();
    std::string release_tag() const
    {
        return bundle.release_tag();
    }
    std::shared_ptr<Payload> payload() const
    {
        return bundle.payload();
    }
    Saves saves() const;
    bool busy() const
    {
        return action != Work::idle;
    }
    bool preparing() const
    {
        return action == Work::prepare;
    }
    bool cancellable() const
    {
        return (preparing() || action == Work::rollback || action == Work::tools
                || action == Work::verify_tools)
               && !cancelled;
    }
    bool can_play() const
    {
        return ready && !busy() && !game;
    }
    bool can_rollback() const
    {
        return previous && !busy() && !game;
    }
    bool running() const
    {
        return game.has_value();
    }
    bool done() const
    {
        return closing && !busy();
    }

    const Path user;
    Inputs inputs;
    NabbitProfiles profiles{};
    size_t selected = 0, language = 0;
    std::string status, error, details, save_note;
    float progress = 0;
    bool ready = false;

private:
    struct Result {
        std::string message;
        std::optional<Child> game;
    };
    Bundle bundle;
    Work action = Work::idle;
    bool previous = false, closing = false;
    Path log;
    std::optional<std::string> sdk_diagnostic;
    std::optional<Child> game;
    std::optional<std::chrono::steady_clock::time_point> refresh_due;
    std::future<Result> job;
    std::atomic_bool cancelled{false};
    std::mutex mutex;
    std::condition_variable space;
    std::deque<Json> queue;
    bool discard = false;

    void append(std::string_view content);
    void post(const Json &value);
    void drain();
    void finish();
    Result execute(Work work, Inputs options, std::string profile, Path path);
};

} // namespace launcher
