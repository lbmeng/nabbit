#include "cache.h"
#include "download.h"
#include "process.h"

#include <cstdlib>

namespace launcher {
namespace {

using namespace std::chrono_literals;

Path environment(const char *key)
{
#ifdef _WIN32
    std::wstring value(32768, L'\0');
    auto length = GetEnvironmentVariableW(path_of(key).c_str(), value.data(), DWORD(value.size()));
    if (length >= value.size())
        fail("invalid_input");
    value.resize(length);
    return value;
#else
    auto value = std::getenv(key);
    return value ? path_of(value) : Path{};
#endif
}

// SDK object files can exceed MAX_PATH even when the installed tools fit
Path removal_path(Path dir)
{
#ifdef _WIN32
    const auto &name = dir.make_preferred().native();
    if (name.starts_with(LR"(\\?\)") || name.starts_with(LR"(\\.\)"))
        return dir;
    if (name.starts_with(LR"(\\)"))
        return LR"(\\?\UNC\)" + name.substr(2);
    return LR"(\\?\)" + name;
#else
    return dir;
#endif
}

void remove_tree(const Path &dir)
{
    auto tree = removal_path(dir);
    fs::remove_all(tree);
    // A missing descendant can end a recursive removal before the root is gone
    if (fs::exists(tree))
        io_error(dir);
}

constexpr std::string_view staging_prefix = ".tmp-";
constexpr size_t staging_digits = 16;

void remove_abandoned_staging(const Path &parent, const Check &check)
{
    if (is_link(parent))
        fail("package_link");
    if (!fs::exists(parent))
        return;
    for (const auto &entry : fs::directory_iterator(parent)) {
        check();
        auto name = utf8(entry.path().filename());
        if (!name.starts_with(staging_prefix)
            || !lower_hex(std::string_view(name).substr(staging_prefix.size()), staging_digits))
            continue;
        if (!is_link(entry.path()) && entry.is_directory())
            remove_tree(entry.path());
    }
}

struct Temporary {
    Path root;
    Path cleanup;
    explicit Temporary(const Path &parent)
        : root(parent / (std::string(staging_prefix) + random_id().substr(0, staging_digits))),
          cleanup(removal_path(root))
    {
        if (!fs::create_directory(root))
            io_error(root);
    }
    ~Temporary()
    {
        std::error_code error;
        fs::remove_all(cleanup, error);
    }
};

void stage(const Notify &notify, const char *name, const char *status = "running")
{
    notify({{"type", "stage"}, {"stage", name}, {"status", status}});
}

void publish(const Path &next, const Path &dest, const Path &temporary)
{
    if (is_link(dest))
        fail("package_link");
    auto backup = temporary / "old";
    bool replaced = fs::exists(dest);
    if (replaced)
        fs::rename(dest, backup);
    try {
        fs::rename(next, dest);
    } catch (...) {
        if (replaced)
            fs::rename(backup, dest);
        throw;
    }
}

bool matches(const Path &dir, const Json &files, const Check &check)
{
    if (is_link(dir) || !fs::is_directory(dir) || !files.is_object() || files.empty())
        return false;
    size_t count = 0;
    for (const auto &entry : fs::recursive_directory_iterator(dir)) {
        check();
        if (is_link(entry.path()))
            return false;
        if (entry.is_directory())
            continue;
        auto name = relative_name(entry.path(), dir);
        if (!entry.is_regular_file() || !files.contains(name)
            || fingerprint(entry.path(), check) != files.at(name))
            return false;
        ++count;
    }
    return count == files.size();
}

void check_programs(const Path &tools)
{
    auto paths = Bundle::paths();
    for (auto key : {"python", "cmake", "ninja"})
        if (!executable(tools / path_of(paths.at(key).get<std::string>())))
            fail("missing_inputs");
    auto bin = tools / path_of(paths.at("toolchain").get<std::string>()) / "bin";
    for (auto name : Bundle::toolchain_programs)
        if (!executable(bin / name))
            fail("missing_inputs");
    auto sdk = tools / path_of(paths.at("graphics_sdk").get<std::string>());
    if (!fs::is_regular_file(sdk / "graphics-sdk.json"))
        fail("missing_inputs");
}

bool usable(const Path &tools, const std::string &key, const Check &check)
{
    try {
        auto index = tools / "index.json";
        if (is_link(tools) || is_link(index) || !fs::is_regular_file(index))
            return false;
        auto cached = read_json(index, 32 * mib);
        if (cached.at("key") != key || !matches(tools / "runtime", cached.at("files"), check))
            return false;
        check_programs(tools);
        return true;
    } catch (const Cancelled &) {
        throw;
    } catch (const std::exception &) {
        return false;
    }
}

void record(const Path &tools, const std::string &key, const Check &check)
{
    check_programs(tools);
    Json files = Json::object();
    auto runtime = tools / "runtime";
    for (const auto &entry : fs::recursive_directory_iterator(runtime)) {
        check();
        if (is_link(entry.path()))
            fail("package_link");
        if (entry.is_directory())
            continue;
        if (!entry.is_regular_file())
            fail("invalid_inventory");
        files[relative_name(entry.path(), runtime)] = fingerprint(entry.path(), check);
    }
    auto index = Json{{"key", key}, {"files", std::move(files)}}.dump();
    if (index.size() > 32 * mib)
        fail("manifest_size");
    write_atomic(tools / "index.json", index);
}

Path unpack_python(const Json &inputs, const Path &downloads, const Path &temp, const Check &check)
{
    auto file = [&](const char *key) {
        return downloads / inputs.at(key).at("sha256").get<std::string>();
    };
#ifdef _WIN32
    auto dir = temp / "runtime/python";
    make_dirs(dir);
    ZipReader python(file("python"), 512);
    for (const auto &[name, size] : python.entries()) {
        check();
        if (name.empty() || name == "." || name == ".." || name.find_first_of("/\\:") != name.npos
            || size > 64 * mib)
            fail("invalid_inventory");
        if (name != "pythonw.exe")
            python.extract(name, dir / path_of(name), size);
    }
    return dir / "python.exe";
#else
    auto packages = temp / "packages";
    make_dirs(packages);
    for (auto key : {"python3.14-minimal", "libpython3.14-minimal", "libpython3.14-stdlib"})
        run(
            {"/usr/bin/env",
             {"-i", "PATH=/usr/bin:/bin", "LANG=C.UTF-8", "/usr/bin/dpkg-deb", "-x",
              utf8(file(key)), utf8(packages)},
             temp,
             {}},
            2min, [](auto) {}, check);
    return packages / "usr/bin/python3.14";
#endif
}

void install(const Json &inputs, const Path &downloads, const Path &source, const Path &temp,
             const Notify &notify, const Check &check)
{
    stage(notify, "install-tools");
    auto python = unpack_python(inputs, downloads, temp, check);
    auto script = source / "source/tools/setup_launcher.py";
    std::string pending;
    auto log = [&](std::string_view bytes) {
        pending.append(bytes);
        size_t end;
        while ((end = pending.find('\n')) != pending.npos) {
            auto line = pending.substr(0, end + 1);
            pending.erase(0, end + 1);
            if (line.starts_with("NABBIT_STAGE graphics-sdk"))
                stage(notify, "build-sdk");
            else
                notify({{"type", "output"}, {"text", line}});
        }
        if (pending.size() > mib)
            fail("event_too_large");
    };
    run({python, {"-I", "-S", "-B", "-X", "utf8", utf8(script), utf8(downloads)}, temp, {}}, 3h,
        log, check);
    if (!pending.empty())
        log("\n");
}

} // namespace

Path cache_path()
{
    auto base = environment("NABBIT_CACHE_DIR");
    const bool use_default = base.empty();
    if (use_default) {
#ifdef _WIN32
        base = environment("LOCALAPPDATA");
#else
        base = environment("XDG_CACHE_HOME");
        if (!base.is_absolute())
            base = environment("HOME") / ".cache";
#endif
    }
    if (!base.is_absolute())
        fail("invalid_input");
    // Resolve the base first so an existing Windows profile cannot change the app spelling
    base = fs::weakly_canonical(base);
    if (use_default) {
        base /= HOST_APP_DIR;
#ifdef _WIN32
        if (is_link(base))
            base = fs::canonical(base);
        base /= "Cache";
#endif
        if (is_link(base))
            base = fs::canonical(base);
    }
    return base / "launcher-v1";
}

Cache::Cache() : root(plain(cache_path(), "package_link")), lock(root / "cache.lock", "cache_busy")
{
    auto marker = root / "owner";
    if (is_link(marker))
        fail("package_link");
    if (!fs::exists(marker)) {
        for (const auto &item : fs::directory_iterator(root))
            if (item.path().filename() != "cache.lock")
                fail("cache_foreign");
        write_atomic(marker, "Nabbit Launcher 1\n");
    }
    if (read_file(marker, 64) != "Nabbit Launcher 1\n")
        fail("cache_foreign");
}

void Cache::clean_staging(const Check &check) const
{
    // A frontend can kill the launcher without running the staging destructors
    for (auto name : {"sources", "tools"})
        remove_abandoned_staging(root / name, check);
}

void Cache::clear()
{
    for (auto name : {"sources", "tools", "downloads"}) {
        auto dir = root / name;
        if (is_link(dir))
            fail("package_link");
        remove_tree(dir);
    }
}

Bundle Cache::resolve(const Payload &payload, const Notify &notify, const Check &check,
                      const Path &offline, bool verify_only) const
{
    const auto &info = payload.manifest();
    auto key = info.at("runtime").get<std::string>();
    auto downloads = root / "downloads";
    auto tools = root / "tools" / key.substr(0, 20);
    auto source = root / "sources" / payload.id().substr(0, 20);
    auto backend = source / nstool_path;
    for (auto dir : {downloads, tools.parent_path(), source.parent_path(), tools, source})
        if (is_link(dir))
            fail("package_link");
    stage(notify, "check-cache");
    if (!verify_only)
        clean_staging(check);
    if (!matches(source, info.at("files"), check) || !executable(backend)) {
        if (verify_only)
            fail("cache_missing");
        make_dirs(source.parent_path());
        Temporary temp(source.parent_path());
        auto next = temp.root / "new";
        payload.extract(next, check);
        check();
        publish(next, source, temp.root);
    }
    bool ready = usable(tools, key, check);
    if (!ready && info.contains("legacy_runtimes")) {
        // Leave verified older installations in place for users switching versions
        for (const auto &legacy : info.at("legacy_runtimes")) {
            const auto &id = legacy.get_ref<const std::string &>();
            auto previous = tools.parent_path() / id.substr(0, 20);
            if (!usable(previous, id, check))
                continue;
            tools = previous;
            ready = true;
            break;
        }
    }
    if (!ready) {
        if (verify_only)
            fail("cache_missing");
        stage(notify, "download-tools");
        auto input = offline;
        if (input.empty() && environment("NABBIT_OFFLINE") == "1")
            input = downloads;
        fetch_inputs(info.at("downloads"), downloads, input, notify, check);
        make_dirs(tools.parent_path());
        Temporary temp(tools.parent_path());
        install(info.at("downloads"), downloads, source, temp.root, notify, check);
        auto next = temp.root / "new";
        make_dirs(next);
        fs::rename(temp.root / "runtime", next / "runtime");
        record(next, key, check);
        check();
        publish(next, tools, temp.root);
        stage(notify, "install-tools", "complete");
    } else {
        stage(notify, "check-cache", "reused");
    }
    return Bundle(source, {}, tools);
}

} // namespace launcher
