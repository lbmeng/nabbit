#include "diagnostics.h"
#include "archive.h"
#include "process.h"

#include <SDL3/SDL_platform.h>
#include <SDL3/SDL_stdinc.h>
#include <sstream>
#include <algorithm>
#include <charconv>
#include <deque>
#include <fstream>
#include <regex>
#include <set>

namespace launcher {
namespace {

Path checked(const Path &path)
{
    return plain(path, "diagnostic_links");
}

Json settings_summary(const Path &user)
{
    static const std::set<std::string> numbers = {"input.keyboard_player",
                                                  "input.deadzone",
                                                  "input.rumble",
                                                  "audio.volume",
                                                  "audio.background_mute",
                                                  "audio.channels",
                                                  "window.pause_background",
                                                  "window.show_fps",
                                                  "graphics.vsync",
                                                  "graphics.msaa",
                                                  "graphics.fxaa",
                                                  "graphics.anisotropy",
                                                  "graphics.resolution",
                                                  "window.fullscreen",
                                                  "window.width",
                                                  "window.height"};
    static const std::set<std::string> languages = {
        "auto", "zh-Hans", "zh-Hant", "en-US",  "en-GB", "ja", "fr", "fr-CA",
        "de",   "it",      "es",      "es-419", "nl",    "pt", "ru", "ko"};
    auto trim = [](std::string value) {
        value.erase(0, value.find_first_not_of(" \t\r"));
        value.erase(value.find_last_not_of(" \t\r") + 1);
        return value;
    };
    Json result = Json::object();
    std::istringstream file(
        read_file(checked(user / NABBIT_SETTINGS_FILE), NABBIT_SETTINGS_FILE_CAP));
    for (std::string line; std::getline(file, line);) {
        auto pos = line.find('=');
        if (pos == line.npos)
            continue;
        auto key = trim(line.substr(0, pos)), value = trim(line.substr(pos + 1));
        if (key == "game.language" && languages.contains(value))
            result[key] = value;
        else if (numbers.contains(key) && !value.empty()
                 && value.size() <= (value[0] == '-' ? 11u : 10u)) {
            int64_t numeric;
            auto end = value.data() + value.size();
            auto [ptr, ec] = std::from_chars(value.data(), end, numeric);
            if (ec == std::errc{} && ptr == end)
                result[key] = numeric;
        }
    }
    return result;
}

Json release_summary(const Path &root)
{
    auto record = read_json(checked(root / "current-build.json"));
    auto result = Json::object();
    if (record.contains("graphics")) {
        auto &graphics = record["graphics"];
        for (auto key : {"vendor_id", "device_id", "driver_version", "api_version", "programs"})
            if (graphics.contains(key) && graphics[key].is_number_unsigned()
                && graphics[key] <= UINT32_MAX)
                result[key] = graphics[key];
        for (auto key : {"renderer", "catalog_sha256", "pipeline_cache_uuid"}) {
            if (!graphics.contains(key) || !graphics[key].is_string())
                continue;
            auto text = graphics[key].get<std::string>();
            if (lower_hex(text, 32) || lower_hex(text, 64))
                result[key] = text;
        }
    }
    if (record.contains("files") && record["files"].contains(game_file)) {
        auto &file = record["files"][game_file];
        if (file.contains("sha256") && file["sha256"].is_string()
            && lower_hex(file["sha256"].get<std::string>(), 64))
            result["executable_sha256"] = file["sha256"];
    }
    return result;
}

Json task_summary(const Path &root)
{
    auto task = read_json(checked(root / "prepare.json"));
    auto result = Json::object();
    auto valid = [](const Json &item) {
        if (!item.contains("status"))
            return false;
        const auto &status = item["status"];
        return status == "running" || status == "complete" || status == "failed"
               || status == "cancelled";
    };
    if (valid(task))
        result["status"] = task["status"];
    if (task.contains("stages") && task["stages"].is_object()) {
        auto &stages = task["stages"];
        result["stages"] = Json::object();
        for (auto key : {"import", "import-system", "configure", "compile", "collect-shaders",
                         "prepare-graphics", "publish"})
            if (stages.contains(key) && valid(stages[key]))
                result["stages"][key] = stages[key]["status"];
    }
    return result;
}

static bool permitted(std::string_view line)
{
    for (auto prefix :
         {"[vk]", "[shader]", "[prepare]", "[settings]", "[save]", "[audio]", "[window]", "[log]",
          "[audren] effect type", "[audren] output ", "[audren] renderer ", "[audren] invalid ",
          "[audren] cannot ", "CMake Error", "FAILED:"})
        if (line.starts_with(prefix))
            return true;
    return line == "FATAL" || line == "ERROR" || line.starts_with("FATAL ")
           || line.starts_with("ERROR ") || line.starts_with("FATAL:")
           || line.starts_with("ERROR:");
}

static std::string filter(std::string text, const std::vector<std::string> &roots)
{
    // Discard the rest of a line at an absolute path or a secret assignment
    std::replace(text.begin(), text.end(), '\\', '/');
    auto lower = text;
    for (char &c : lower)
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
    size_t cut = text.size();
    std::string suffix;
    for (auto &root : roots) {
        const char *p = SDL_strcasestr(text.c_str(), root.c_str());
        if (p && size_t(p - text.data()) < cut) {
            cut = p - text.data();
            suffix = "<local-path>";
        }
    }
    for (size_t i = 0; i < cut; ++i) {
        auto rest = std::string_view(lower).substr(i);
        if ((text[i] == '/' && (!i || text[i - 1] != '/'))
            || (lower[i] >= 'a' && lower[i] <= 'z' && rest.size() >= 3
                && rest.substr(1, 2) == ":/")) {
            cut = i;
            suffix = "<local-path>";
        } else if (rest.starts_with("prod.keys") || rest.starts_with("title.keys")
                   || rest.starts_with("key") || rest.starts_with("secret")
                   || rest.starts_with("password") || rest.starts_with("token")) {
            cut = i;
            suffix = "<redacted-secret>";
        }
    }
    text.resize(cut);
    static const std::regex hex(R"(\b(?:[0-9a-fA-F]{64}|[0-9a-fA-F]{32})\b)");
    text = std::regex_replace(text, hex, "<redacted-hex>") + suffix;
    if (text.size() > 1024) {
        size_t n = 1024;
        while (n && (text[n] & 0xc0) == 0x80)
            --n;
        text.resize(n);
    }
    return text;
}

std::string excerpt(const Path &file, const std::vector<std::string> &roots)
{
    auto path = checked(file);
    if (!fs::exists(path))
        return {};
    if (!fs::is_regular_file(path))
        fail("diagnostic_files");
    constexpr size_t limit = 256 * 1024;
    auto length = fs::file_size(path);
    auto size = std::min<uint64_t>(length, limit);
    std::string text(size, '\0');
#ifdef _WIN32
    HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        io_error(path);
    DWORD received = 0;
    LARGE_INTEGER offset{};
    offset.QuadPart = length - size;
    bool ok = SetFilePointerEx(handle, offset, nullptr, FILE_BEGIN)
              && ReadFile(handle, text.data(), static_cast<DWORD>(size), &received, nullptr);
    CloseHandle(handle);
    if (!ok)
        io_error(path);
    text.resize(received);
#else
    std::ifstream stream(path, std::ios::binary);
    if (!stream.seekg(length - size))
        io_error(path);
    stream.read(text.data(), size);
    text.resize(stream.gcount());
#endif
    std::deque<std::string> lines;
    std::istringstream input(text);
    std::string line;
    if (length > limit)
        std::getline(input, line);
    while (std::getline(input, line)) {
        if (!permitted(line))
            continue;
        if (lines.size() >= 512)
            lines.pop_front();
        lines.push_back(std::move(line));
    }
    std::string result;
    for (auto &entry : lines) {
        if (auto end = entry.find_first_of("\r\0", 0, 2); end != entry.npos)
            entry.resize(end);
        result += filter(entry, roots) + "\n";
    }
    return result;
}

} // namespace

void export_diagnostics(const Path &dest, const Path &user, const Path &workspace,
                        std::string version, bool chinese)
{
    auto destination = checked(dest);
    if (SDL_strcasecmp(utf8(destination.extension()).c_str(), ".zip") != 0)
        fail("diagnostic_extension");
    if (!std::regex_match(version, std::regex("[a-zA-Z0-9_.-]{1,64}")))
        version = "unknown";
    Json summary = {
        {"schema", 1},
        {"created_utc", timestamp(true)},
        {"launcher_version", version},
        {"platform",
         {{"system", SDL_GetPlatform()}, {"machine", "x86_64"}, {"release", platform_version()}}}};
    std::vector<std::string> omissions, roots{utf8(user), utf8(workspace)};
    for (auto key : {"HOME", "USERPROFILE", "LOCALAPPDATA"})
        if (auto value = SDL_getenv(key); value && *value)
            roots.emplace_back(value);
    for (auto &root : roots)
        std::replace(root.begin(), root.end(), '\\', '/');
    auto collect = [&](const std::string &name, auto function, const Path &dir) {
        try {
            summary[name] = function(dir);
        } catch (const std::exception &) {
            omissions.push_back(name + " unavailable");
        }
    };
    collect("settings", settings_summary, user);
    collect("release", release_summary, workspace);
    collect("preparation", task_summary, workspace);

    ZipWriter archive(destination);
    auto include = [&](const std::string &name, const Path &path) {
        std::string text;
        try {
            text = excerpt(path, roots);
        } catch (const std::exception &) {
            omissions.push_back(name + " unavailable");
            return;
        }
        if (!text.empty())
            archive.add(name, text);
    };
    for (unsigned i = 0; i < HOST_LOG_COUNT; ++i)
        include("logs/runtime-" + std::to_string(i) + ".txt",
                user / HOST_LOG_DIR / (i ? HOST_LOG_FILE "." + std::to_string(i) : HOST_LOG_FILE));

    std::vector<std::pair<fs::file_time_type, Path>> logs;
    try {
        static const std::regex task(
            "[0-9a-f]{32}-(configure|compile|import|import-system)-[0-9]{1,32}\\.log");
        static const std::regex gpu("([0-9a-f]{32}-graphics|rollback-[0-9a-f]{32})");
        int count = 0;
        for (auto &entry : fs::directory_iterator(checked(workspace / "logs"))) {
            if (++count > 10000) {
                omissions.emplace_back("preparation log inventory truncated");
                break;
            }
            auto path = entry.path();
            auto name = utf8(path.filename());
            if (std::regex_match(name, gpu))
                path /= HOST_LOG_DIR "/" HOST_LOG_FILE;
            else if (!std::regex_match(name, task))
                continue;
            if (fs::is_regular_file(checked(path)))
                logs.emplace_back(fs::last_write_time(path), path);
        }
        std::sort(logs.rbegin(), logs.rend());
    } catch (const std::exception &) {
        omissions.emplace_back("preparation logs unavailable");
    }
    for (size_t i = 0; i < std::min<size_t>(5, logs.size()); ++i)
        include("logs/preparation-" + std::to_string(i) + ".txt", logs[i].second);
    summary["omissions"] = omissions;
    archive.add("summary.json", summary.dump(2) + "\n");
    archive.add("README.txt", tr("diagnostic_readme", chinese));
    archive.publish();
}

} // namespace launcher
