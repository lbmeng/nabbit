#include "cache.h"
#include "launcher_test.h"

using namespace launcher;

static void check_default_cache(const Temporary &tmp)
{
    auto base = tmp.root / path_of("默认 cache");
#ifdef _WIN32
    CHECK(SetEnvironmentVariableW(L"NABBIT_CACHE_DIR", L""));
    CHECK(SetEnvironmentVariableW(L"NABBIT_USER_DIR", nullptr));
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", base.c_str()));
    auto expected = base / "Nabbit" / "Cache" / "launcher-v1";
    CHECK(cache_path().native() == expected.native());
    CHECK(!fs::exists(base));
    // Opening the window takes the user lock before the first cache operation
    Lock instance(user_root() / "launcher.lock", "already_running");
    CHECK(SetEnvironmentVariableW(L"NABBIT_USER_DIR", tmp.user.c_str()));
#else
    CHECK(!unsetenv("NABBIT_CACHE_DIR"));
    CHECK(!setenv("HOME", tmp.root.c_str(), 1));
    CHECK(!unsetenv("XDG_CACHE_HOME"));
    auto fallback = tmp.root / ".cache" / "Nabbit" / "launcher-v1";
    CHECK(cache_path() == fallback);
    CHECK(!setenv("XDG_CACHE_HOME", "relative", 1));
    CHECK(cache_path() == fallback);
    CHECK(!setenv("XDG_CACHE_HOME", base.c_str(), 1));
    auto expected = base / "Nabbit" / "launcher-v1";
#endif
    Cache cache;
    CHECK(cache_path().native() == expected.native());
    CHECK(fs::is_regular_file(expected / "owner"));
    // Directory enumeration checks the stored spelling even on case-insensitive volumes
    CHECK(fs::directory_iterator(base)->path().filename().native() == HOST_PATH("Nabbit"));

    auto existing = tmp.root / "existing";
#ifdef _WIN32
    make_dirs(existing / "nabbit" / "Cache");
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", existing.c_str()));
    CHECK(cache_path().native() == (existing / "Nabbit" / "Cache" / "launcher-v1").native());
#else
    make_dirs(existing);
    fs::create_directory_symlink(base / "Nabbit", existing / "Nabbit");
    CHECK(!setenv("XDG_CACHE_HOME", existing.c_str(), 1));
    CHECK(cache_path() == expected);
#endif
}

int main()
try {
    Temporary tmp;
    check_default_cache(tmp);
    auto parent = tmp.root / path_of("工具 cache");
#ifdef _WIN32
    CHECK(SetEnvironmentVariableW(L"NABBIT_CACHE_DIR", parent.c_str()));
#else
    CHECK(!setenv("NABBIT_CACHE_DIR", parent.c_str(), 1));
#endif
    auto root = cache_path();
    CHECK(root == parent / "launcher-v1");
    make_dirs(root);
    write_atomic(root / "unrelated", "keep");
    rejects([] { Cache cache; }, tr("cache_foreign"));
    CHECK(read_file(root / "unrelated", 10) == "keep");
    fs::remove(root / "unrelated");
    {
        Cache cache;
        rejects([] { Cache other; }, tr("cache_busy"));
        make_dirs(tmp.user);
        write_atomic(tmp.user / "settings.ini", "user");
        for (auto name : {"sources", "tools", "downloads"}) {
            make_dirs(root / name);
            write_atomic(root / name / "input", "cached");
        }
#ifdef _WIN32
        // A leftover SDK build sorts before the installed runtime on NTFS
        auto build = root / "tools/.tmp-sdk";
        while (build.native().size() < 180)
            build /= "shaderc";
        make_dirs(build);
        auto object = build / (std::string(100, 'x') + ".cpp.obj");
        auto native = object.make_preferred().native();
        CHECK(native.size() > MAX_PATH);
        Path extended =
            native.starts_with(LR"(\\)") ? LR"(\\?\UNC\)" + native.substr(2) : LR"(\\?\)" + native;
        write_atomic(extended, "object");
        CHECK(fs::exists(extended));
#endif
        write_atomic(root / "unrelated", "keep");
        cache.clear();
        for (auto name : {"sources", "tools", "downloads"})
            CHECK(!fs::exists(root / name));
        CHECK(read_file(tmp.user / "settings.ini", 10) == "user");
        CHECK(read_file(root / "unrelated", 10) == "keep");
#ifndef _WIN32
        fs::create_directory_symlink(tmp.user, root / "tools");
        rejects([&] { cache.clear(); }, tr("package_link"));
        CHECK(read_file(tmp.user / "settings.ini", 10) == "user");
        fs::remove(root / "tools");
#endif
    }
    Cache reopened;
    reopened.clear();
    std::cout << "Cache ownership, lock and data separation passed\n";
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
