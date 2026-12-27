#pragma once

#include "messages.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <nlohmann/json.hpp>

#ifdef _WIN32
#include <windows.h>
#endif
extern "C" {
#include "host_files.h"
#include "profiles.h"
#include "settings.h"
}

namespace launcher {

namespace fs = std::filesystem;
using Path = fs::path;
using Json = nlohmann::json;
using Check = std::function<void()>;
using Notify = std::function<void(const Json &)>;

#ifdef _WIN32
inline constexpr char game_file[] = "nabbit-game.exe";
inline constexpr char nstool_path[] = "runtime/nstool.exe";
inline constexpr char decoder_file[] = "nabbit-yaz0.dll";
#else
inline constexpr char game_file[] = "nabbit-game";
inline constexpr char nstool_path[] = "runtime/nstool";
inline constexpr char decoder_file[] = "nabbit-yaz0.so";
#endif
inline constexpr size_t mib = 1024 * 1024;

class Cancelled : public std::runtime_error {
public:
    Cancelled() : std::runtime_error(tr("cancelled"))
    {
    }
};

[[noreturn]] void fail(std::string_view key);
[[noreturn]] void io_error(const Path &path);
void check_host(bool ok);
std::string setting(const char *key, const char *fallback = "");
Path environment_path(const char *key);
void configure_managed_data();
const Path &managed_installation();
Path user_root();
Path path_of(std::string_view value);
std::string utf8(const Path &path);
std::string relative_name(const Path &path, const Path &root);
bool within(const Path &path, const Path &root);
bool is_link(const Path &path);
Path plain(const Path &path, const char *error);
void make_dirs(const Path &path);
std::string random_id();
bool lower_hex(std::string_view text, size_t length);
std::string read_file(const Path &path, size_t limit);
Json parse_json(std::string_view bytes);
Json read_json(const Path &path, size_t limit = mib);
void write_atomic(const Path &path, std::string_view bytes);
void write_json(const Path &path, const Json &document);
void move_file(const Path &source, const Path &target, bool replace);
std::string timestamp(bool utc);

class Lock {
public:
    Lock(const Path &path, const char *busy);
    ~Lock()
    {
        host_close_file(file);
    }
    Lock(const Lock &) = delete;
    Lock &operator=(const Lock &) = delete;

private:
    HostFile file = HOST_INVALID_FILE;
};

class Digest {
public:
    Digest();
    ~Digest();
    void update(const void *data, size_t size);
    std::string finish();

private:
    struct State;
    std::unique_ptr<State> state;
};

Json fingerprint(const Path &path, const Check &check = {}, uint64_t limit = UINT64_MAX);
void verify_file(const Path &path, const Json &record, const Check &check, const char *error);

} // namespace launcher
