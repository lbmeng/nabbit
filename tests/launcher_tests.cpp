#include "launcher_test.h"

#include <set>

using namespace launcher;

static std::multiset<std::string_view> fields(std::string_view text)
{
    std::multiset<std::string_view> values;
    while (text.find('{') != text.npos) {
        text.remove_prefix(text.find('{') + 1);
        auto end = text.find('}');
        CHECK(end != text.npos);
        values.insert(text.substr(0, end));
        text.remove_prefix(end + 1);
    }
    return values;
}

static void messages()
{
    for (auto name : {"zh", "ZH_sg.UTF-8", "zh_TW@x", "zh-Hant-HK", "zh-Hans", "zh-MO"})
        CHECK(chinese_locale(name));
    for (auto name : {"", "zhx", "en_US.UTF-8", "C", "ja", "fr-FR", "POSIX"})
        CHECK(!chinese_locale(name));
    std::string_view last;
    for (auto &m : catalog()) {
        CHECK(m.key > last);
        CHECK(*m.chinese && *m.english);
        CHECK(fields(m.english) == fields(m.chinese));
        CHECK(tr(m.key, true) == m.chinese && tr(m.key, false) == m.english);
        last = m.key;
    }
    CHECK(format("next_profile", {{"name", "玩家 {name}"}}).find("玩家 {name}")
          != std::string::npos);
    CHECK(number(12345678) == "12,345,678");
    for (auto code :
         {"check-package", "import", "configure", "compile", "collect-shaders", "prepare-graphics",
          "publish", "check-game", "check-build", "check-source", "discover-shaders",
          "check-toolchain", "verify-source", "rollback-graphics", "import-system", "check-system"})
        CHECK(label("stage", code) != code);
    for (auto status : {"running", "complete", "reused", "failed", "cancelled"})
        CHECK(label("status", status) != status);
    CHECK(label("stage", "future-stage") == "future-stage");
}

static void files()
{
    Temporary temp;
    CHECK(user_root() == temp.user);
    CHECK(setting("game.language", "auto") == "auto");
    CHECK(nabbit_settings_set("game.language", "zh-Hant"));
    CHECK(setting("game.language") == "zh-Hant");
    CHECK(nabbit_create_profile("Alpha 中文"));
    NabbitProfiles profiles;
    CHECK(nabbit_load_profiles(&profiles) && profiles.count == 2);
    Path path = temp.user / path_of("测试 空格.json");
    CHECK(path_of(utf8(path)) == path);
    write_atomic(path, "abc");
    CHECK(fingerprint(path).at("sha256")
          == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    rejects([&] { read_file(path, 2); });
    rejects([&] { read_json(path); });
    rejects([&] { parse_json(std::string(100, '[') + std::string(100, ']')); });
    write_json(path, {{"value", "a\n中文"}});
    CHECK(read_json(path).at("value") == "a\n中文");
    CHECK(within(path, temp.user) && !within(temp.root / "dir2", temp.root / "dir"));
    Lock lock(temp.user / "launcher.lock", "already_running");
    rejects([&] { Lock other(temp.user / "launcher.lock", "already_running"); },
            tr("already_running"));
}

int main()
try {
    messages();
    files();
    std::cout << "Native settings, paths, locks and translated progress passed\n";
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
