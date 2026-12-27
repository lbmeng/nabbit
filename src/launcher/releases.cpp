#include "releases.h"

#include <array>
#include <chrono>
#include <fstream>
#include <set>

namespace launcher {

using namespace std::chrono_literals;

Path installation(const std::string &value)
{
    auto path = path_of(value);
    if (!path.is_absolute())
        fail("absolute_install");
    path = fs::weakly_canonical(path);
    if (path.has_relative_path() && path.filename().empty())
        path = path.parent_path();
    const auto &managed = managed_installation();
    if (!managed.empty() && path != managed)
        fail("release_outside");
    return path;
}

static Json optional_record(const Path &path)
{
    if (is_link(path))
        fail("release_outside");
    if (!fs::exists(path))
        return nullptr;
    auto value = read_json(path);
    if (!value.is_object())
        fail("incomplete_release");
    return value;
}

static bool same_version(const Json &a, const Json &b)
{
    return a.contains("directory") && b.contains("directory") && a.contains("files")
           && b.contains("files") && a["directory"].is_string() && b["directory"].is_string()
           && a["files"] == b["files"]
           && path_of(a["directory"].get<std::string>()).filename()
                  == path_of(b["directory"].get<std::string>()).filename();
}

// Keep the same recovery rule as the worker. The current pointer is
// authoritative even if the previous pointer was already replaced.
void recover_activation(const Path &workspace)
{
    auto path = workspace / "release-transition.json";
    auto journal = optional_record(path);
    if (journal.is_null())
        return;
    if (journal.size() != 4 || !journal.contains("schema")
        || !journal["schema"].is_number_unsigned() || journal["schema"] != 1
        || !journal.contains("before") || !journal.contains("previous")
        || !journal.contains("after") || !journal["after"].is_object())
        fail("invalid_transition");
    for (auto name : {"before", "previous"}) {
        if (!journal[name].is_null() && !journal[name].is_object())
            fail("invalid_transition");
    }
    auto current = optional_record(workspace / "current-build.json");
    auto &before = journal["before"];
    auto &previous = journal["previous"];
    if (current == journal["after"]) {
        if (before.is_object() && !same_version(before, current))
            previous = before;
    } else if (current != before) {
        fail("changed_transition");
    }
    auto dest = workspace / "previous-build.json";
    if (previous.is_null())
        fs::remove(dest);
    else
        write_json(dest, previous);
    fs::remove(path);
}

static void activate(const Path &workspace, const Json &before, const Json &previous,
                     const Json &after)
{
    auto journal = workspace / "release-transition.json";
    write_json(journal,
               {{"schema", 1}, {"before", before}, {"previous", previous}, {"after", after}});
    if (before.is_object())
        write_json(workspace / "previous-build.json", before);
    write_json(workspace / "current-build.json", after);
    std::error_code ignored;
    fs::remove(journal, ignored);
}

static void check_system(const Path &root)
{
    auto manifest = read_json(root / "import.json");
    const auto &archives = manifest.at("archives");
    if (!manifest.at("schema").is_number_unsigned() || manifest["schema"] != 1
        || !archives.is_array() || archives.size() != 1
        || archives[0].at("data_id") != "0100000000000802"
        || archives[0].at("image") != "0100000000000802.bin")
        fail("release_damaged");
    auto image = root / "0100000000000802.bin";
    std::array<uint64_t, 10> header{};
    auto size = fs::file_size(image);
    if (size < sizeof header || size > 256 * mib || size != archives[0].at("image_size")
        || !std::ifstream(image, std::ios::binary)
                .read(reinterpret_cast<char *>(header.data()), sizeof header)
        || header[0] != sizeof header || header[9] > size)
        fail("release_damaged");
    for (int i = 1; i <= 7; i += 2)
        if (header[i] > size || header[i + 1] > size - header[i])
            fail("release_damaged");
}

static std::set<std::string> files_under(const Path &root)
{
    if (is_link(root) || !fs::is_directory(root))
        fail("release_damaged");
    std::set<std::string> names;
    for (auto &entry : fs::recursive_directory_iterator(root)) {
        if (is_link(entry.path()))
            fail("release_outside");
        if (entry.is_directory())
            continue;
        if (!entry.is_regular_file() || names.size() >= 100000)
            fail("release_damaged");
        names.insert(relative_name(entry.path(), root));
    }
    return names;
}

static void verify_product(const Path &directory, const Json &files, const Check &check)
{
    // Reconstruct the inventory from the publisher's fixed layout. Never
    // use names from a release document to read arbitrary files.
    std::set<std::string> names{game_file,
                                decoder_file,
                                "generated/main.bin",
                                "generated/sdk.bin",
                                "generated/romfs.bin",
                                "generated/mii_fallback.bin",
                                "MHGURecomp-LICENSE.txt"};
    for (auto &name : files_under(directory / "licenses"))
        names.insert("licenses/" + name);
    if (is_link(directory / "generated"))
        fail("release_outside");
#ifndef _WIN32
    if (fs::exists(directory / "lib")) {
        auto libs = files_under(directory / "lib");
        if (libs != std::set<std::string>{"libSDL3.so.0", "libshaderc.so.1"})
            fail("release_damaged");
        for (auto &name : libs)
            names.insert("lib/" + name);
    }
#endif
    auto system = directory / "generated/system";
    if (fs::exists(system)) {
        auto items = files_under(system);
        if (items != std::set<std::string>{"import.json", "0100000000000802.bin"})
            fail("release_damaged");
        for (auto &name : items)
            names.insert("generated/system/" + name);
    }
    if (names.size() != files.size())
        fail("release_damaged");
    for (auto &name : names) {
        if (check)
            check();
        if (!files.contains(name))
            fail("release_damaged");
        verify_file(directory / path_of(name), files.at(name), check, "release_damaged");
        if (files.at(name).at("size") == 0)
            fail("release_damaged");
    }
    if (fs::exists(system))
        check_system(system);
}

static Path validate(const Path &workspace, const Json &release, bool verify, const Check &check)
{
    if (!release.contains("schema") || !release["schema"].is_number_unsigned()
        || release["schema"] != 1 || !release.contains("graphics_prepared")
        || release["graphics_prepared"] != true || !release.contains("directory")
        || !release["directory"].is_string() || !release.contains("files")
        || !release["files"].is_object() || !release.contains("graphics")
        || !release["graphics"].is_object())
        fail("incomplete_release");
    // Legacy absolute paths must share a base. Never open the old location
    auto recorded = path_of(release.at("directory").get<std::string>());
    auto base = recorded.is_absolute() ? recorded.parent_path().parent_path() : Path{};
    auto name = utf8(recorded.filename());
    if (name.empty() || name == "." || name == ".." || name.find_first_of("/\\:") != name.npos
        || recorded != recorded.lexically_normal() || recorded.parent_path() != base / "releases"
        || !release["graphics"].contains("runtime")
        || release["graphics"]["runtime"] != utf8(base / "runtime"))
        fail("release_outside");
    auto dir = workspace / "releases" / recorded.filename();
    auto runtime = workspace / "runtime";
    if (dir != plain(dir, "release_outside") || is_link(runtime) || !fs::is_directory(runtime))
        fail("release_outside");
    if (check)
        check();
    if (verify)
        verify_product(dir, release["files"], check);
    if (!executable(dir / game_file))
        fail("unusable_program");
    return dir;
}

Json installed_release(const Path &workspace, bool verify, const Check &check)
{
    auto record = optional_record(workspace / "current-build.json");
    auto directory = validate(workspace, record, verify, check);
    record["directory"] = utf8(directory);
    record["graphics"]["runtime"] = utf8(workspace / "runtime");
    return record;
}

Child start_game(const Path &workspace, const Path &user, const Check &check, bool supervised)
{
    Lock lock(workspace / "prepare.lock", "installation_busy");
    recover_activation(workspace);
    auto record = installed_release(workspace, true, check);
    if (check)
        check();
    return Child({path_of(record["directory"].get<std::string>()) / game_file,
                  {},
                  workspace / "runtime",
                  user},
                 supervised);
}

static Path find_catalog(const Path &directory, const std::string &hash, const Check &check)
{
    if (is_link(directory))
        fail("graphics_link");
    if (!fs::is_directory(directory))
        fail("missing_catalog");
    std::vector<Path> paths;
    for (auto &entry : fs::directory_iterator(directory)) {
        if (entry.path().extension() == ".bin")
            paths.push_back(entry.path());
        if (paths.size() > 1024)
            fail("too_many_catalogs");
    }
    for (const auto &path : paths) {
        if (check)
            check();
        if (is_link(path) || !fs::is_regular_file(path) || fs::file_size(path) > 512 * mib)
            continue;
        if (fingerprint(path, check)["sha256"] == hash)
            return path;
    }
    fail("missing_catalog");
}

static void apply_report(Json &graphics, const Json &report)
{
    for (auto key :
         {"schema", "programs", "ready", "failed", "unsupported", "pipelines_created", "elapsed_ms",
          "spirv_cache_hits", "spirv_compiled", "pipeline_cache_loaded_bytes", "vendor_id",
          "device_id", "driver_version", "api_version"}) {
        if (!report.contains(key) || !report[key].is_number_unsigned())
            fail("invalid_report");
    }
    if (report["schema"] != 1 || report["programs"] != graphics["programs"]
        || !lower_hex(report.value("renderer", ""), 64)
        || !lower_hex(report.value("pipeline_cache_uuid", ""), 32))
        fail("invalid_report");
    if (report.value("status", "") != "complete" || !report.contains("cache_saved")
        || report["cache_saved"] != true || report["ready"] != report["programs"]
        || report["failed"] != 0 || report["unsupported"] != 0 || report["pipelines_created"] == 0)
        fail("rollback_graphics_failed");
    for (auto key : {"renderer", "vendor_id", "device_id", "driver_version", "api_version",
                     "pipeline_cache_uuid"})
        graphics[key] = report[key];
}

void rollback(const Path &workspace, const Notify &notify, const Check &check)
{
    Lock lock(workspace / "prepare.lock", "installation_busy");
    recover_activation(workspace);
    check();
    if (running_in(workspace / "releases"))
        fail("close_before_rollback");
    auto before = optional_record(workspace / "current-build.json");
    auto previous = optional_record(workspace / "previous-build.json");
    auto directory = validate(workspace, previous, true, check);
    if (same_version(before, previous))
        fail("no_previous");
    auto after = previous;
    auto &graphics = after["graphics"];
    auto hash = graphics.value("catalog_sha256", "");
    if (!graphics.contains("programs") || !graphics["programs"].is_number_unsigned()
        || graphics["programs"] == 0 || graphics["programs"] > 100000 || !lower_hex(hash, 64))
        fail("invalid_graphics");
    auto catalog = find_catalog(workspace / "graphics", hash, check);
    auto id = "rollback-" + random_id();
    auto report = workspace / "graphics" / (id + ".json");
    auto user = workspace / "logs" / id;
    notify({{"type", "log"}, {"path", utf8(user / HOST_LOG_DIR / HOST_LOG_FILE)}});
    notify({{"type", "stage"}, {"stage", "rollback-graphics"}, {"status", "running"}});
    run(
        {directory / game_file,
         {"--prepare-graphics", utf8(catalog), utf8(report)},
         workspace / "runtime",
         user},
        30min, [&](auto text) { notify({{"type", "output"}, {"text", text}}); }, check);
    // Older games cannot replace an open report on Windows
    apply_report(graphics, read_json(report, 65536));
    notify({{"type", "stage"}, {"stage", "rollback-graphics"}, {"status", "complete"}});
    check();
    activate(workspace, before, previous, after);
}

} // namespace launcher
