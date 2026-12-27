#include "files.h"

#include "host_error.h"
#include "host_random.h"
#include "host_text.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <ctime>
#include <system_error>

#ifdef _WIN32
#include <bcrypt.h>
#else
#include <fcntl.h>
#include <openssl/evp.h>
#include <unistd.h>
#endif

namespace launcher {

void fail(std::string_view key)
{
    throw std::runtime_error(tr(key));
}

void io_error(const Path &path)
{
    throw std::runtime_error(format("failed_io", {{"path", utf8(path)}}));
}

void check_host(bool ok)
{
    if (!ok)
        throw std::system_error(host_error_code(), std::system_category());
}

std::string setting(const char *key, const char *fallback)
{
    char value[NABBIT_SETTING_VALUE_CAP];
    if (nabbit_settings_get(key, value, sizeof value))
        return value;
    auto error = host_error_code();
    if (error == HOST_MISSING)
        return fallback;
    throw std::system_error(error, std::system_category());
}

Path environment_path(const char *key)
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

static Path managed_workspace;

// Set once before reading settings or starting any worker threads
void configure_managed_data()
{
    auto data = environment_path("RECOMPLAUNCHER_DATA");
    if (data.empty())
        return;
    if (!data.is_absolute())
        fail("absolute_install");
    data = fs::weakly_canonical(data);
    auto user = plain(data / "user", "package_link");
    auto cache = plain(data / "cache", "package_link");
    managed_workspace = plain(data / "installation", "package_link");
#ifdef _WIN32
    check_host(SetEnvironmentVariableW(HOST_USER_DIR_ENV, user.c_str()));
    check_host(SetEnvironmentVariableW(L"NABBIT_CACHE_DIR", cache.c_str()));
#else
    check_host(!setenv(HOST_USER_DIR_ENV, user.c_str(), 1));
    check_host(!setenv("NABBIT_CACHE_DIR", cache.c_str(), 1));
#endif
}

const Path &managed_installation()
{
    return managed_workspace;
}

Path user_root()
{
    HostChar name[HOST_PATH_CAP];
    check_host(host_user_root(name, std::size(name)));
    return Path(name).lexically_normal();
}

Path path_of(std::string_view value)
{
    std::string bytes(value);
    if (bytes.find('\0') != bytes.npos || !host_utf8(bytes.c_str()))
        fail("invalid_input");
    return Path(std::u8string(bytes.begin(), bytes.end()));
}

std::string utf8(const Path &path)
{
    auto bytes = path.u8string();
    return {reinterpret_cast<const char *>(bytes.data()), bytes.size()};
}

std::string relative_name(const Path &path, const Path &root)
{
    auto bytes = path.lexically_relative(root).generic_u8string();
    return {reinterpret_cast<const char *>(bytes.data()), bytes.size()};
}

bool within(const Path &path, const Path &root)
{
    auto p = path.begin();
    for (const auto &dir : root) {
        if (p == path.end())
            return false;
#ifdef _WIN32
        if (CompareStringOrdinal(p->c_str(), -1, dir.c_str(), -1, TRUE) != CSTR_EQUAL)
            return false;
#else
        if (*p != dir)
            return false;
#endif
        ++p;
    }
    return true;
}

bool is_link(const Path &path)
{
#ifdef _WIN32
    auto attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES)
        return (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    if (!host_file_missing())
        io_error(path);
    return false;
#else
    return fs::is_symlink(fs::symlink_status(path));
#endif
}

Path plain(const Path &path, const char *error)
{
    if (path.empty())
        fail(error);
    auto full = fs::absolute(path).lexically_normal();
    if (full.has_relative_path() && full.filename().empty())
        full = full.parent_path();
    Path prefix = full.root_path();
    for (const auto &part : full.relative_path()) {
        prefix /= part;
        if (is_link(prefix))
            fail(error);
    }
    return full;
}

void make_dirs(const Path &path)
{
    if (!path.empty() && !host_make_dirs(Path(path).make_preferred().c_str()))
        io_error(path);
}

static std::string hex(const unsigned char *bytes, size_t size)
{
    static constexpr char digits[] = "0123456789abcdef";
    std::string value;
    value.reserve(size * 2);
    for (size_t i = 0; i < size; i++) {
        value += digits[bytes[i] >> 4];
        value += digits[bytes[i] & 15];
    }
    return value;
}

std::string random_id()
{
    unsigned char data[16];
    if (!host_random_bytes(data, sizeof data))
        throw std::runtime_error("Cannot generate a random identifier");
    return hex(data, sizeof data);
}

bool lower_hex(std::string_view text, size_t length)
{
    return text.size() == length && text.find_first_not_of("0123456789abcdef") == text.npos;
}

struct Reader {
    uint64_t size = 0;
    HostFile file;
    explicit Reader(const Path &path) : file(host_open_read(path.c_str(), &size))
    {
        if (file == HOST_INVALID_FILE)
            io_error(path);
    }
    ~Reader()
    {
        host_close_file(file);
    }
};

std::string read_file(const Path &path, size_t limit)
{
    if (!fs::is_regular_file(path))
        io_error(path);
    Reader stream(path);
    if (stream.size > limit)
        fail("bad_json");
    std::string data(static_cast<size_t>(stream.size), '\0');
    if (!data.empty() && !host_read_exact(stream.file, data.data(), data.size()))
        io_error(path);
    return data;
}

Json parse_json(std::string_view bytes)
{
    auto result = Json::parse(
        bytes,
        [](int depth, Json::parse_event_t, Json &) {
            if (depth > 64)
                fail("bad_json");
            return true;
        },
        false);
    if (result.is_discarded())
        fail("bad_json");
    return result;
}

Json read_json(const Path &path, size_t limit)
{
    return parse_json(read_file(path, limit));
}

void write_atomic(const Path &path, std::string_view bytes)
{
    if (!host_replace_file(path.c_str(), nullptr, 0, bytes.data(), bytes.size()))
        io_error(path);
}

void write_json(const Path &path, const Json &document)
{
    auto data = document.dump() + "\n";
    if (data.size() > mib)
        fail("bad_json");
    write_atomic(path, data);
}

void move_file(const Path &source, const Path &target, bool replace)
{
#ifdef _WIN32
    DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
    if (!MoveFileExW(source.c_str(), target.c_str(), flags))
        io_error(target);
#else
    if (!replace && fs::exists(target))
        io_error(target);
    fs::rename(source, target);
    int fd = open(target.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        io_error(target);
    int status = fsync(fd);
    close(fd);
    if (status)
        io_error(target);
#endif
}

std::string timestamp(bool utc)
{
    std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    if (utc)
        gmtime_s(&tm, &now);
    else
        localtime_s(&tm, &now);
#else
    if (utc)
        gmtime_r(&now, &tm);
    else
        localtime_r(&now, &tm);
#endif
    char text[48];
    std::strftime(text, sizeof text, utc ? "%Y-%m-%dT%H:%M:%SZ" : "%Y%m%d-%H%M%S", &tm);
    return text;
}

Lock::Lock(const Path &path, const char *busy)
{
    make_dirs(path.parent_path());
    file = host_lock_file(path.c_str(), false);
    if (file == HOST_INVALID_FILE) {
#ifdef _WIN32
        if (GetLastError() == ERROR_SHARING_VIOLATION)
            fail(busy);
#else
        if (errno == EWOULDBLOCK)
            fail(busy);
#endif
        io_error(path);
    }
}

struct Digest::State {
#ifdef _WIN32
    BCRYPT_HASH_HANDLE handle = nullptr;
    ~State()
    {
        if (handle)
            BCryptDestroyHash(handle);
    }
#else
    EVP_MD_CTX *handle = EVP_MD_CTX_new();
    ~State()
    {
        EVP_MD_CTX_free(handle);
    }
#endif
};

Digest::Digest() : state(std::make_unique<State>())
{
#ifdef _WIN32
    struct Provider {
        BCRYPT_ALG_HANDLE algorithm = nullptr;
        Provider()
        {
            BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
        }
        ~Provider()
        {
            if (algorithm)
                BCryptCloseAlgorithmProvider(algorithm, 0);
        }
    };
    static Provider sha;
    bool ok = sha.algorithm
              && BCryptCreateHash(sha.algorithm, &state->handle, nullptr, 0, nullptr, 0, 0) == 0;
#else
    bool ok = state->handle && EVP_DigestInit_ex(state->handle, EVP_sha256(), nullptr) == 1;
#endif
    if (!ok)
        throw std::runtime_error("Cannot initialize SHA-256");
}

Digest::~Digest() = default;

void Digest::update(const void *data, size_t size)
{
#ifdef _WIN32
    bool ok = size <= MAXDWORD
              && BCryptHashData(state->handle, (PUCHAR)data, static_cast<ULONG>(size), 0) == 0;
#else
    bool ok = EVP_DigestUpdate(state->handle, data, size) == 1;
#endif
    if (!ok)
        throw std::runtime_error("Cannot update SHA-256");
}

std::string Digest::finish()
{
    unsigned char bytes[32];
#ifdef _WIN32
    bool ok = BCryptFinishHash(state->handle, bytes, sizeof bytes, 0) == 0;
#else
    bool ok = EVP_DigestFinal_ex(state->handle, bytes, nullptr) == 1;
#endif
    if (!ok)
        throw std::runtime_error("Cannot finalize SHA-256");
    return hex(bytes, sizeof bytes);
}

Json fingerprint(const Path &path, const Check &check, uint64_t limit)
{
    if (is_link(path) || !fs::is_regular_file(path))
        io_error(path);
    const auto modified = fs::last_write_time(path);
    Reader stream(path);
    if (stream.size > limit)
        fail("save_limit");
    Digest digest;
    auto buffer = std::make_unique_for_overwrite<char[]>(std::min<uint64_t>(stream.size, mib));
    for (uint64_t left = stream.size; left;) {
        if (check)
            check();
        auto bytes = std::min<uint64_t>(mib, left);
        if (!host_read_exact(stream.file, buffer.get(), bytes))
            io_error(path);
        digest.update(buffer.get(), bytes);
        left -= bytes;
    }
    if (stream.size != fs::file_size(path) || modified != fs::last_write_time(path))
        fail("save_read_changed");
    return {{"size", stream.size}, {"sha256", digest.finish()}};
}

void verify_file(const Path &path, const Json &record, const Check &check, const char *error)
{
    if (!fs::is_regular_file(path) || is_link(path) || !record.contains("size")
        || !record.at("size").is_number_unsigned() || fs::file_size(path) != record.at("size")
        || fingerprint(path, check) != record)
        fail(error);
}

} // namespace launcher
