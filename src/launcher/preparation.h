#pragma once

#include "payload.h"

#include <atomic>

namespace launcher {

struct Inputs {
    bool imported = false;
    std::string game, source, update, keys, firmware, install;

    static Inputs load(const Path &user);
    bool needs_keys() const
    {
        return !imported || !firmware.empty();
    }
    void remember() const;
};

class Bundle {
public:
#ifdef _WIN32
    static constexpr const char *toolchain_programs[] = {"x86_64-w64-mingw32-clang.exe",
                                                         "x86_64-w64-mingw32-clang++.exe"};
#else
    static constexpr const char *toolchain_programs[] = {"clang", "clang++", "ld.lld", "ar",
                                                         "ranlib"};
#endif

    explicit Bundle(const Path &root, std::shared_ptr<Payload> embedded = {}, Path tools = {});
    std::shared_ptr<Payload> payload() const
    {
        return embedded;
    }
    static Json paths();
    Path component(const std::string &name) const;
    const Path &root() const
    {
        return directory;
    }
    std::string version() const;
    std::string release_tag() const;
    void verify(const Notify &notify, const Check &check) const;
    Json request(const Inputs &inputs) const;

private:
    Path directory;
    Path tools;
    std::shared_ptr<Payload> embedded;
};

class Events {
public:
    explicit Events(Notify receiver) : notify(std::move(receiver))
    {
    }
    void append(std::string_view data);
    void finish() const;
    bool completed() const
    {
        return complete;
    }
    const std::string &id() const
    {
        return run_id;
    }

private:
    void event(const Json &value);
    Notify notify;
    std::string pending, run_id;
    bool complete = false;
};

enum class PreparationMode { Desktop, Headless };
using SpaceQuery = std::function<uintmax_t(const Path &)>;
uintmax_t available_space(const Path &workspace);

void run_worker(const Bundle &bundle, const Path &workspace, const Json &request,
                const Notify &notify, const std::atomic_bool &cancel,
                PreparationMode mode = PreparationMode::Desktop);
void prepare(const Bundle &bundle, const Inputs &inputs, const Notify &notify,
             const std::atomic_bool &cancel, PreparationMode mode = PreparationMode::Desktop,
             SpaceQuery space = available_space);

} // namespace launcher
