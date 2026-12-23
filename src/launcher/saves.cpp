#include "save_format.h"
#include "saves.h"
#include "archive.h"
#include "host_text.h"

#include <SDL3/SDL_stdinc.h>
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <set>

namespace launcher {
namespace {

struct Folded {
    bool operator()(const std::string &a, const std::string &b) const
    {
        return SDL_strcasecmp(a.c_str(), b.c_str()) < 0;
    }
};

Path checked(const Path &path)
{
    return plain(path, "save_links");
}

bool generation(std::string_view name)
{
    return name.starts_with(SAVE_GENERATION_PREFIX)
           && lower_hex(name.substr(SAVE_PREFIX_LENGTH), SAVE_GENERATION_DIGITS);
}

void valid_name(const std::string &name)
{
    if (name.empty() || name.size() >= SAVE_PATH_CAP || !host_utf8(name.c_str()))
        fail("invalid_save_name");
    std::string_view rest(name);
    for (unsigned depth = 0;; ++depth) {
        if (depth >= SAVE_DEPTH_LIMIT)
            fail("save_depth");
        auto end = rest.find('/');
        auto part = rest.substr(0, end);
        if (part.empty() || part.back() == '.' || part.back() == ' '
            || part.find_first_of("\\:*?\"<>|") != part.npos
            || std::any_of(part.begin(), part.end(), [](unsigned char c) { return c < 32; }))
            fail("unsafe_save_name");
        auto device = std::string(part.substr(0, part.find('.')));
        for (auto &c : device)
            if (c >= 'a' && c <= 'z')
                c -= 'a' - 'A';
        if (device == "CON" || device == "PRN" || device == "AUX" || device == "NUL"
            || (device.size() == 4 && (device.starts_with("COM") || device.starts_with("LPT"))
                && device[3] >= '1' && device[3] <= '9'))
            fail("unsafe_save_name");
        if (end == rest.npos)
            break;
        rest.remove_prefix(end + 1);
    }
}

void validate(const Json &files, const Json &dirs)
{
    if (!files.is_object() || !dirs.is_array() || files.size() + dirs.size() > SAVE_ENTRY_LIMIT)
        fail("invalid_save_inventory");
    std::set<std::string, Folded> names;
    std::set<std::string> directories;
    auto add = [&](const std::string &name) {
        valid_name(name);
        if (!names.insert(name).second)
            fail("duplicate_save");
    };
    for (auto &dir : dirs) {
        if (!dir.is_string())
            fail("invalid_save_name");
        auto name = dir.get<std::string>();
        add(name);
        directories.insert(name);
    }
    uint64_t total = 0;
    for (const auto &[name, record] : files.items()) {
        add(name);
        if (!record.contains("size") || !record.at("size").is_number_unsigned()
            || !record.contains("sha256") || !record.at("sha256").is_string()
            || !lower_hex(record.at("sha256").get<std::string>(), 64))
            fail("invalid_save_record");
        auto size = record.at("size").get<uint64_t>();
        if (size > SAVE_LIMIT - total)
            fail("save_limit");
        total += size;
    }
    for (const auto &name : names) {
        auto pos = name.rfind('/');
        if (pos != name.npos && !directories.contains(name.substr(0, pos)))
            fail("missing_save_parent");
    }
}

Json inventory(const Path &base)
{
    Json files = Json::object();
    std::vector<std::string> dirs;
    uint64_t total = 0;
    for (auto &entry : fs::recursive_directory_iterator(checked(base))) {
        if (files.size() + dirs.size() >= SAVE_ENTRY_LIMIT)
            fail("save_entries");
        auto path = checked(entry.path());
        auto name = relative_name(path, base);
        valid_name(name);
        if (entry.is_directory())
            dirs.push_back(name);
        else if (entry.is_regular_file()) {
            auto record = fingerprint(path, {}, SAVE_LIMIT - total);
            total += record.at("size").get<uint64_t>();
            files[name] = std::move(record);
        } else
            fail("save_not_regular");
    }
    std::sort(dirs.begin(), dirs.end());
    validate(files, dirs);
    return {{"files", std::move(files)}, {"directories", dirs}};
}

struct Staging {
    Path path;
    explicit Staging(const Path &root) : path(root / ("pending-import-" + random_id()))
    {
        if (!fs::create_directory(path))
            io_error(path);
    }
    ~Staging()
    {
        std::error_code ignored;
        if (!path.empty())
            fs::remove_all(path, ignored);
    }
};

void import_zip(const Path &source, const Path &stage)
{
    if (!fs::is_regular_file(source) || fs::file_size(source) > SAVE_LIMIT + 16 * mib)
        fail("archive_size");
    ZipReader archive(source, SAVE_ENTRY_LIMIT + 1);
    Json manifest = parse_json(archive.read("manifest.json", mib));
    if (!manifest.contains("schema") || !manifest["schema"].is_number_unsigned()
        || manifest["schema"] != 1 || manifest.value("title", "") != SAVE_TITLE)
        fail("archive_format");
    auto &files = manifest["files"];
    auto &dirs = manifest["directories"];
    validate(files, dirs);
    if (files.empty())
        fail("empty_save");
    if (archive.count() != files.size() + dirs.size() + 1)
        fail("archive_inventory");
    for (auto &dir : dirs) {
        auto name = dir.get<std::string>();
        if (!archive.contains("files/" + name + "/"))
            fail("archive_inventory");
        make_dirs(stage / path_of(name));
    }
    for (const auto &[name, record] : files.items()) {
        auto path = stage / path_of(name);
        archive.extract("files/" + name, path, record.at("size").get<uint64_t>());
        verify_file(path, record, {}, "save_checksum");
    }
}

void import_folder(const Path &source, const Path &stage)
{
    auto snapshot = inventory(source);
    if (snapshot["files"].empty())
        fail("empty_save");
    for (auto &dir : snapshot["directories"])
        make_dirs(stage / path_of(dir.get<std::string>()));
    for (const auto &[name, record] : snapshot["files"].items()) {
        auto path = path_of(name);
        copy_payload(checked(source / path), stage / path, record);
    }
    if (inventory(stage) != snapshot)
        fail("save_copy_changed");
}

} // namespace

Saves::Saves(const Path &user, std::string id) : profile(std::move(id))
{
    if (!lower_hex(profile, 32) || profile == std::string(32, '0'))
        fail("invalid_profile");
    save_root = checked(user / SAVE_DIRECTORY);
    root = checked(save_root / SAVE_TITLE / profile);
    backup_root = checked(user / "backups" / SAVE_TITLE / profile);
}

Lock Saves::lock() const
{
    return Lock(checked(root / SAVE_LOCK_FILE), "save_busy");
}

Path Saves::current(bool optional) const
{
    auto pointer = checked(root / SAVE_CURRENT_FILE);
    if (!fs::exists(pointer)) {
        if (optional)
            return {};
        fail("no_save");
    }
    auto name = read_file(pointer, SAVE_GENERATION_CAP);
    if (!generation(name))
        fail("invalid_pointer");
    auto dir = checked(root / name);
    if (!fs::is_directory(dir))
        fail("missing_generation");
    return dir;
}

Path Saves::export_locked(const Path &destination) const
{
    auto path = checked(destination);
    if (within(path, save_root))
        fail("export_outside");
    auto dir = current(false);
    auto snapshot = inventory(dir);
    Json manifest = snapshot;
    manifest.update({{"schema", 1},
                     {"title", SAVE_TITLE},
                     {"profile", profile},
                     {"generation", utf8(dir.filename())}});
    auto text = manifest.dump() + "\n";
    if (text.size() > mib)
        fail("manifest_size");
    ZipWriter archive(path);
    archive.add("manifest.json", text);
    for (auto &item : snapshot["directories"])
        archive.add("files/" + item.get<std::string>() + "/", "");
    for (auto &[name, record] : snapshot["files"].items())
        archive.add_file("files/" + name, checked(dir / path_of(name)), record);
    if (inventory(dir) != snapshot)
        fail("save_export_changed");
    archive.publish();
    return path;
}

Path Saves::backup_locked() const
{
    auto name = "save-" + timestamp(false) + "-" + random_id().substr(0, 12) + ".zip";
    return export_locked(backup_root / name);
}

Path Saves::backup() const
{
    auto guard = lock();
    return backup_locked();
}

Path Saves::export_to(const Path &destination) const
{
    auto guard = lock();
    return export_locked(destination);
}

RestoreResult Saves::restore(const Path &input, const Check &before_commit) const
{
    auto source = checked(input);
    if (within(source, save_root) || within(root, source))
        fail("import_outside");
    auto guard = lock();
    auto previous = current(true);
    Staging stage(root);
    if (fs::is_directory(source))
        import_folder(source, stage.path);
    else
        import_zip(source, stage.path);
    auto backup = previous.empty() ? Path() : backup_locked();
    uint64_t highest = 0;
    for (auto &entry : fs::directory_iterator(root)) {
        auto name = utf8(entry.path().filename());
        if (!generation(name))
            continue;
        uint64_t value = 0;
        std::from_chars(name.data() + SAVE_PREFIX_LENGTH, name.data() + name.size(), value, 16);
        highest = std::max(highest, value);
    }
    if (highest == UINT64_MAX)
        fail("generation_limit");
    char next[SAVE_GENERATION_CAP];
    std::snprintf(next, sizeof next, SAVE_GENERATION_FORMAT,
                  static_cast<unsigned long long>(highest + 1));
    move_file(stage.path, root / next, false);
    stage.path.clear();
    if (before_commit)
        before_commit();
    write_atomic(checked(root / SAVE_CURRENT_FILE), next);
    return {next, backup};
}

std::vector<std::string> Saves::prune(size_t keep) const
{
    if (keep < 2 || keep > 100)
        fail("min_generations");
    auto guard = lock();
    auto selected = current(false);
    std::vector<std::string> old;
    for (auto &entry : fs::directory_iterator(root)) {
        auto name = utf8(entry.path().filename());
        if (generation(name) && entry.path() != selected)
            old.push_back(name);
    }
    std::sort(old.rbegin(), old.rend());
    old.erase(old.begin(), old.begin() + std::min(old.size(), keep - 1));
    // Reject the whole request before deleting any generation
    for (auto &name : old) {
        auto path = checked(root / name);
        if (!fs::is_directory(path))
            fail("invalid_generation");
        inventory(path);
    }
    for (auto &name : old)
        fs::remove_all(checked(root / name));
    return old;
}

} // namespace launcher
