#include "launcher_release.h"

#include <thread>

using namespace launcher;
using namespace std::chrono_literals;

static void check_relocation()
{
    ReleaseFixture f;
    auto old = f.publish("old"), current = f.publish("current");
    auto moved = f.root / path_of("新位置 & moved");
    current["directory"] = "releases/current";
    current["graphics"]["runtime"] = "runtime";
    write_json(f.current, current);
    write_json(f.previous, old);
    fs::rename(f.workspace, moved);

    auto local = installed_release(moved, true);
    CHECK(path_of(local["directory"].get<std::string>()) == moved / "releases/current");
    CHECK(path_of(local["graphics"]["runtime"].get<std::string>()) == moved / "runtime");
    auto game = start_game(moved, f.user);
    std::optional<int> code;
    for (int n = 0; n < 500 && !(code = game.poll()); ++n)
        std::this_thread::sleep_for(10ms);
    CHECK(code == 23 && fs::is_regular_file(moved / "runtime/started.json"));

    rollback(moved, [](auto) {}, [] {});
    CHECK(path_of(installed_release(moved, true)["directory"].get<std::string>())
          == moved / "releases/old");
    rollback(moved, [](auto) {}, [] {});
    CHECK(read_json(moved / "current-build.json")["directory"] == "releases/current");

    auto bad = old;
    bad["graphics"]["runtime"] = utf8(moved / "runtime");
    write_json(moved / "current-build.json", bad);
    rejects([&] { installed_release(moved, true); }, tr("release_outside"));
    for (auto name :
         {"../releases/current", "other/current", "releases/../current", "releases/sub/current"}) {
        current["directory"] = name;
        write_json(moved / "current-build.json", current);
        rejects([&] { installed_release(moved, true); }, tr("release_outside"));
    }
    CHECK(!fs::exists(f.workspace));
}

int main()
try {
    check_relocation();
    ReleaseFixture f;
    auto a = f.publish("first"), b = f.publish("second");
    write_json(f.current, b);
    write_json(f.previous, a);
    CHECK(installed_release(f.workspace, true) == b);
    rejects([&] { installed_release(f.workspace, true, [] { throw Cancelled(); }); },
            tr("cancelled"));

    bool finished = false;
    auto revert = [&](Check check = [] {}) {
        finished = false;
        rollback(
            f.workspace,
            [&](auto event) {
                if (event["type"] == "stage" && event["status"] == "complete")
                    finished = true;
            },
            check);
    };
    {
        Lock lock(f.workspace / "prepare.lock", "installation_busy");
        rejects([&] { revert(); }, tr("installation_busy"));
        rejects([&] { start_game(f.workspace, f.user); }, tr("installation_busy"));
    }
    rejects([&] { revert([] { throw Cancelled(); }); }, tr("cancelled"));
    write_atomic(f.runtime / "fail-graphics", "test");
    rejects([&] { revert(); }, tr("rollback_graphics_failed"));
    fs::remove(f.runtime / "fail-graphics");
    rejects(
        [&] {
            revert([&] {
                if (finished)
                    throw Cancelled();
            });
        },
        tr("cancelled"));
    CHECK(read_json(f.current) == b && read_json(f.previous) == a);
    write_atomic(f.catalog, "changed");
    rejects([&] { revert(); }, tr("missing_catalog"));
    write_atomic(f.catalog, "catalog");

    auto outside = a;
    outside["directory"] = utf8(f.root);
    write_json(f.previous, outside);
    rejects([&] { revert(); }, tr("release_outside"));
    write_json(f.previous, b);
    rejects([&] { revert(); }, tr("no_previous"));
    write_json(f.previous, a);
    auto journal = f.workspace / "release-transition.json";
    write_json(journal, {{"schema", 99}});
    rejects([&] { recover_activation(f.workspace); }, tr("invalid_transition"));
    Json transaction = {{"schema", 1}, {"before", b}, {"after", a}, {"previous", a}};
    write_json(journal, transaction);
    write_json(f.previous, b);
    recover_activation(f.workspace);
    CHECK(read_json(f.previous) == a && !fs::exists(journal));
    write_json(journal, transaction);
    write_json(f.current, a);
    recover_activation(f.workspace);
    CHECK(read_json(f.previous) == b && !fs::exists(journal));

    write_atomic(f.runtime / "hold", "test");
    Child game = start_game(f.workspace, f.user);
    auto marker = f.runtime / "started.json";
    for (int i = 0; i < 500 && !fs::exists(marker); ++i)
        std::this_thread::sleep_for(10ms);
    CHECK(read_json(marker)["user"] == utf8(f.user));
    rejects([&] { revert(); }, tr("close_before_rollback"));
    fs::remove(f.runtime / "hold");
    std::optional<int> code;
    for (int i = 0; i < 500 && !(code = game.poll()); ++i)
        std::this_thread::sleep_for(10ms);
    CHECK(code == 23);
    revert();
    CHECK(finished && read_json(f.current)["directory"] == b["directory"]);
    CHECK(read_json(f.current)["graphics"]["renderer"] == std::string(64, 'a'));
    CHECK(read_json(f.previous) == a);
    revert();
    CHECK(read_json(f.current)["directory"] == a["directory"]);
    auto directory = path_of(a["directory"].get<std::string>());
#ifndef _WIN32
    fs::permissions(directory / game_file, fs::perms::owner_read);
    rejects([&] { start_game(f.workspace, f.user); }, tr("unusable_program"));
    fs::permissions(directory / game_file, fs::perms::owner_all);
#endif
    write_atomic(directory / "generated/main.bin", "corrupt");
    rejects([&] { start_game(f.workspace, f.user); }, tr("release_damaged"));
    write_json(f.current, {{"schema", 1}, {"graphics_prepared", false}});
    rejects([&] { installed_release(f.workspace, false); }, tr("incomplete_release"));
    std::cout << "Verified native startup, cancellation, rollback and journal recovery passed\n";
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
