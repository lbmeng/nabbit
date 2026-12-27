#include "preparation.h"
#include "cache.h"
#include "releases.h"

#include <chrono>
#include <cstdio>
#include <set>

namespace launcher {

using namespace std::chrono_literals;

Inputs Inputs::load(const Path &user)
{
    auto fallback = utf8(user / "installation");
    return {setting("launcher.mode") == "game",
            setting("launcher.game"),
            setting("launcher.source"),
            setting("launcher.update"),
            setting("launcher.keys"),
            setting("launcher.firmware"),
            managed_installation().empty() ? setting("launcher.install", fallback.c_str())
                                           : utf8(managed_installation())};
}

void Inputs::remember() const
{
    NabbitSetting entries[] = {{"launcher.mode", imported ? "game" : "package"},
                               {"launcher.game", game.c_str()},
                               {"launcher.source", source.c_str()},
                               {"launcher.update", update.c_str()},
                               {"launcher.keys", keys.c_str()},
                               {"launcher.firmware", firmware.c_str()},
                               {"launcher.install", install.c_str()}};
    check_host(nabbit_settings_set_many(entries, std::size(entries)));
}

Bundle::Bundle(const Path &root, std::shared_ptr<Payload> payload, Path runtime)
    : directory(fs::canonical(root)), tools(std::move(runtime)), embedded(std::move(payload))
{
}

Json Bundle::paths()
{
    return {
#ifdef _WIN32
        {"python", "runtime/python/python.exe"},
        {"cmake", "runtime/cmake/bin/cmake.exe"},
        {"ninja", "runtime/ninja.exe"},
        {"nstool", nstool_path},
        {"settings", "runtime/nabbit-config.dll"},
        {"launcher", "NabbitLauncher.exe"},
#else
        {"python", "runtime/python/bin/python3"},
        {"cmake", "runtime/cmake/bin/cmake"},
        {"ninja", "runtime/ninja"},
        {"nstool", nstool_path},
        {"settings", "runtime/nabbit-config.so"},
        {"launcher", "NabbitLauncher"},
#endif
        {"worker", "source/tools/prepare_game.py"},
        {"source_root", "source"},
        {"toolchain", "runtime/toolchain"},
        {"graphics_sdk", "runtime/graphics-sdk"}};
}

Path Bundle::component(const std::string &name) const
{
    auto relative = path_of(paths().at(name).get<std::string>());
    if (!tools.empty() && name != "nstool" && *relative.begin() == "runtime")
        return tools / relative;
    return directory / relative;
}

static Json manifest(const Path &root)
{
    auto file = root / "bundle.json";
    if (is_link(file) || !fs::is_regular_file(file))
        fail("unreadable_manifest");
    auto document = read_json(file, 32 * mib);
    if (!document.contains("schema") || !document["schema"].is_number_unsigned()
        || document["schema"] != 1 || !document.contains("version")
        || !document["version"].is_string()
        || document["version"].get_ref<const std::string &>().size() > 64
        || !document.contains("paths") || document["paths"] != Bundle::paths()
        || !document.contains("files") || !document["files"].is_object()
        || document["files"].empty() || document["files"].size() > 100000)
        fail("unsupported_manifest");
    return document;
}

std::string Bundle::version() const
{
    if (embedded)
        return embedded->manifest().at("version").get<std::string>();
    try {
        return manifest(directory)["version"].get<std::string>();
    } catch (const std::exception &) {
        return "unknown";
    }
}

std::string Bundle::release_tag() const
{
    if (embedded)
        return embedded->manifest().value("release", "");
    try {
        auto tag = manifest(directory).value("release", std::string{});
        if (tag.size() <= 64
            && tag.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") == std::string::npos)
            return tag;
    } catch (const std::exception &) {
        // A standalone launcher can still open an existing installation
    }
    return {};
}

void Bundle::verify(const Notify &notify, const Check &check) const
{
    if (embedded)
        return embedded->verify(check);
    check();
    auto data = manifest(directory);
    const auto &files = data["files"];
    std::set<std::string> programs;
    for (auto name : {"python", "cmake", "ninja", "nstool", "launcher"})
        programs.insert(data["paths"][name].get<std::string>());
    auto bin = data["paths"]["toolchain"].get<std::string>() + "/bin/";
    for (auto tool : toolchain_programs)
        programs.insert(bin + tool);
#ifndef _WIN32
    if (!files.contains("runtime/toolchain/sysroot/usr/include/stdlib.h"))
        fail("missing_inputs");
#endif
    for (auto &name : programs)
        if (!files.contains(name))
            fail("missing_inputs");
    for (auto key : {"settings", "worker"})
        if (!files.contains(data["paths"][key].get<std::string>()))
            fail("missing_inputs");
    for (auto name : {"source/CMakeLists.txt", "source/src/common/assets/nabbit.ico",
                      "runtime/graphics-sdk/graphics-sdk.json"})
        if (!files.contains(name))
            fail("missing_inputs");

    // Walk the package, not inventory paths supplied by the manifest
    size_t count = 0;
    for (auto &entry : fs::recursive_directory_iterator(directory)) {
        check();
        const auto &path = entry.path();
        if (is_link(path))
            fail("package_link");
        if (entry.is_directory())
            continue;
        auto name = relative_name(path, directory);
        if (name == "bundle.json")
            continue;
        if (!entry.is_regular_file() || !files.contains(name))
            fail("unexpected_files");
        const auto &record = files[name];
        if (!record.contains("size") || !record["size"].is_number_unsigned()
            || !record.contains("sha256") || !record["sha256"].is_string()
            || !lower_hex(record["sha256"].get<std::string>(), 64))
            fail("invalid_inventory");
        if (fs::file_size(path) != record["size"] || fingerprint(path, check) != record)
            throw std::runtime_error(format("damaged_file", {{"name", name}}));
        if (programs.contains(name) && !executable(path))
            throw std::runtime_error(format("not_executable", {{"name", name}}));
        ++count;
        if (count % 64 == 0 || count == files.size())
            notify({{"type", "progress"},
                    {"operation", "check-package"},
                    {"completed", count},
                    {"total", files.size()}});
    }
    if (count != files.size())
        fail("unexpected_files");
}

Json Bundle::request(const Inputs &in) const
{
    Json request = {{"schema", 1}, {"jobs", 8}};
    for (auto name : {"cmake", "ninja", "toolchain", "graphics_sdk"})
        request[name] = utf8(component(name));
    auto resolve = [](const std::string &path) {
        return utf8(fs::weakly_canonical(fs::absolute(path_of(path))));
    };
    if (in.imported) {
        if (in.game.empty())
            fail("select_imported");
        request["game"] = resolve(in.game);
    } else {
        if (in.source.empty() || in.keys.empty())
            fail("select_package");
        request["source"] = resolve(in.source);
        if (!in.update.empty())
            request["update"] = resolve(in.update);
    }
    if (in.needs_keys()) {
        if (in.keys.empty())
            fail("firmware_keys");
        request["keys"] = resolve(in.keys);
        request["nstool"] = utf8(component("nstool"));
    }
    if (!in.firmware.empty())
        request["firmware"] = resolve(in.firmware);
    return request;
}

void Events::event(const Json &value)
{
    if (!value.contains("protocol") || !value["protocol"].is_number_unsigned()
        || value["protocol"] != 1 || !value.contains("type") || !value["type"].is_string())
        fail("unsupported_protocol");
    if (value.contains("run_id")) {
        if (!value["run_id"].is_string())
            fail("invalid_task");
        auto id = value["run_id"].get<std::string>();
        if (!lower_hex(id, 32))
            fail("invalid_task");
        if (!run_id.empty() && run_id != id)
            fail("changed_task");
        run_id = id;
    }
    if (value["type"] == "task" && value.value("status", "") == "complete")
        complete = true;
    notify(value);
}

void Events::append(std::string_view data)
{
    while (!data.empty()) {
        auto end = data.find('\n');
        pending.append(data.substr(0, end));
        if (pending.size() > mib)
            fail("event_too_large");
        if (end == data.npos)
            return;
        data.remove_prefix(end + 1);
        if (pending.find_first_not_of(" \r\t") != pending.npos) {
            Json value;
            try {
                value = parse_json(pending);
            } catch (const std::exception &) {
                fail("invalid_progress");
            }
            event(value);
        }
        pending.clear();
    }
}

void Events::finish() const
{
    if (pending.find_first_not_of(" \t\r") != pending.npos)
        fail("incomplete_event");
    if (!complete)
        fail("unfinished_install");
}

static void remove_abandoned_requests(const Path &workspace)
{
    // The worker takes prepare.lock after reading its request
    Lock idle(workspace / "prepare.lock", "installation_busy");
    constexpr std::string_view prefix = "request-";
    for (const auto &entry : fs::directory_iterator(workspace)) {
        auto name = utf8(entry.path().stem());
        if (entry.path().extension() != ".json" || !name.starts_with(prefix)
            || !lower_hex(std::string_view(name).substr(prefix.size()), 32))
            continue;
        if (is_link(entry.path()) || !entry.is_regular_file())
            continue;
        // The installation can also contain the player's own worker requests
        try {
            auto doc = read_json(entry.path());
            if (doc.value("schema", 0) != 1 || !doc.contains("graphics_sdk")
                || !doc.contains("toolchain") || !doc.contains("cmake") || !doc.contains("ninja")
                || !doc.contains("jobs") || (!doc.contains("game") && !doc.contains("source")))
                continue;
        } catch (const std::exception &) {
            continue;
        }
        fs::remove(entry.path());
    }
}

void run_worker(const Bundle &bundle, const Path &workspace, const Json &request,
                const Notify &notify, const std::atomic_bool &cancel, PreparationMode mode)
{
    if (cancel)
        throw Cancelled();
    // Different user directories can target the same installation
    Lock owner(workspace / "request.lock", "installation_busy");
    remove_abandoned_requests(workspace);
    auto path = workspace / ("request-" + random_id() + ".json");
    write_json(path, request);
    auto discard = [&] {
        if (path.empty())
            return;
        std::error_code error;
        fs::remove(path, error);
        if (!error)
            path.clear();
    };
    Events events([&](const Json &event) {
        // The worker has read the paths before it announces the running task
        if (event.at("type") == "task" && event.value("status", "") == "running")
            discard();
        notify(event);
    });
    std::optional<std::chrono::steady_clock::time_point> deadline;
    auto poll = [&] {
        if (!cancel || events.completed())
            return;
        auto now = std::chrono::steady_clock::now();
        if (events.id().empty() || (deadline && now >= *deadline))
            throw Cancelled();
        if (!deadline) {
            write_json(workspace / "cancel.json", {{"run_id", events.id()}});
            deadline = now + 10s;
        }
    };
    try {
        run(
            {bundle.component("python"),
             {"-I", "-B", "-X", "utf8", utf8(bundle.component("worker")), "--request", utf8(path),
              "--workspace", utf8(workspace)},
             bundle.component("source_root"),
             {}},
            4h, [&](auto bytes) { events.append(bytes); }, poll);
        events.finish();
        // Task completion commits the active release. Finish validation even
        // if cancellation was requested after the worker switched versions.
        installed_release(workspace, mode == PreparationMode::Headless);
    } catch (...) {
        discard();
        throw;
    }
    discard();
}

uintmax_t available_space(const Path &workspace)
{
    auto existing = workspace;
    while (!fs::exists(existing) && existing != existing.root_path())
        existing = existing.parent_path();
    return fs::space(existing).available;
}

void prepare(const Bundle &bundle, const Inputs &inputs, const Notify &notify,
             const std::atomic_bool &cancel, PreparationMode mode, SpaceQuery space)
{
    auto workspace = installation(inputs.install);
    auto embedded = bundle.payload();
    if (embedded ? within(workspace, cache_path()) : within(workspace, bundle.root()))
        fail("outside_package");
    auto request = bundle.request(inputs);
    if (!embedded && !executable(bundle.component("python")))
        fail("no_python");
    auto check = [&] {
        if (cancel)
            throw Cancelled();
    };
    notify({{"type", "stage"}, {"stage", "check-package"}, {"status", "running"}});
    bundle.verify(notify, check);
    auto free = space(workspace);
    const unsigned required = inputs.imported ? 16 : 24;
    const auto minimum = required * uint64_t(1024 * mib);
    if (free < minimum && embedded && fs::exists(cache_path())) {
        // A stopped SDK build can leave too little space for the next attempt
        Cache cache;
        cache.clean_staging(check);
        free = space(workspace);
    }
    if (free < minimum) {
        char size[48];
        std::snprintf(size, sizeof size, "%.1f", free / double(1024 * mib));
        throw std::runtime_error(
            format("space_required", {{"required", std::to_string(required)}, {"free", size}}));
    }
    check();
    if (embedded) {
        Cache cache;
        auto prepared = cache.resolve(*embedded, notify, check);
        if (mode == PreparationMode::Desktop)
            inputs.remember();
        run_worker(prepared, workspace, prepared.request(inputs), notify, cancel, mode);
    } else {
        if (mode == PreparationMode::Desktop)
            inputs.remember();
        run_worker(bundle, workspace, request, notify, cancel, mode);
    }
}

} // namespace launcher
