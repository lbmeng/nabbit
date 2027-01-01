#include "launcher_release.h"
#include "controller.h"

#include <thread>

using namespace launcher;
using namespace std::chrono_literals;

static void finish(Controller &app)
{
    auto deadline = std::chrono::steady_clock::now() + 15s;
    while (app.busy() && std::chrono::steady_clock::now() < deadline) {
        app.tick();
        std::this_thread::sleep_for(10ms);
    }
    CHECK(!app.busy());
}

static void sdk_errors(Controller &app)
{
    const Json start = {{"type", "stage"}, {"stage", "build-sdk"}, {"status", "running"}};
    auto output = [&](const std::string &line) { app.event({{"type", "output"}, {"text", line}}); };
    auto failure = format("failed_command", {{"code", "1"}});
    app.event(start);
    output("FAILED: shaderc/example.cpp.obj\r\n");
    output("clang++: error: cannot open output file\r\n");
    output("ninja: error: rebuilding failed\r\n");
    output("subprocess.CalledProcessError: Command returned non-zero exit status 1.\r\n");
    app.report(failure);
    CHECK(app.error.find("graphics SDK") != std::string::npos);
    CHECK(app.error.find(failure) != std::string::npos);
    CHECK(app.error.find("clang++: error: cannot open output file") != std::string::npos);
    CHECK(app.error.find("rebuilding failed") == std::string::npos);
    CHECK(app.error.find("CalledProcessError") == std::string::npos);
    CHECK(app.details.find("CalledProcessError") != std::string::npos);

    app.event(start);
    output("FAILED: sdl/other.obj\n");
    app.report(failure);
    CHECK(app.error.find("sdl/other.obj") != std::string::npos);
    CHECK(app.error.find("clang++") == std::string::npos);
    app.event(start);
    output("ninja: error: " + std::string(1009, 'x') + "目录\n");
    app.report(failure);
    CHECK(app.error.ends_with('x') && app.details.find("目录") != std::string::npos);
    app.event(start);
    output("ninja: error: build stopped\n");
    app.event({{"type", "stage"}, {"stage", "install-tools"}, {"status", "complete"}});
    app.report(failure);
    CHECK(app.error == failure);
    app.error.clear();
}

int main()
try {
    ReleaseFixture f;
    Controller app(f.root);
    CHECK(!app.can_play() && !app.can_rollback() && app.language == 0
          && setting("game.language").empty());
    auto title = std::string(tr("title"));
    for (size_t index : {2, 3, 0}) {
        app.set_language(index);
        CHECK(setting("game.language") == languages[index].code);
        CHECK(title == tr("title"));
    }
    for (auto name : {" ", "12345678901234567890123456789012"})
        rejects([&] { app.edit_profile(name, false); });
    app.edit_profile("玩家 {name}", false);
    CHECK(app.profiles.count == 2 && app.selected == app.profiles.active);
    CHECK(std::string(app.profiles.profiles[app.selected].name) == "玩家 {name}");
    app.edit_profile("新名字", true);
    CHECK(std::string(app.profiles.profiles[app.selected].name) == "新名字");
    app.selected = 0;
    app.use_profile();
    CHECK(app.saves().folder().filename() == NABBIT_DEFAULT_PROFILE);
    app.start(Work::backup);
    finish(app);
    CHECK(app.error == tr("no_save") && app.save_note == tr("save_error"));
    app.error.clear();

    auto raw = f.root / "raw";
    make_dirs(raw);
    write_atomic(raw / "save.dat", "local progress");
    app.start(Work::restore, raw);
    finish(app);
    CHECK(app.error.empty() && app.save_note == tr("imported"));
    app.start(Work::backup);
    finish(app);
    CHECK(fs::is_directory(app.saves().backups()) && app.error.empty());
    auto file = f.root / "saved.zip";
    app.start(Work::export_save, file);
    finish(app);
    CHECK(fs::file_size(file) > 0);
    app.start(Work::restore, file);
    finish(app);
    CHECK(app.error.empty() && app.save_note.find(".zip") != std::string::npos);
    app.start(Work::prune);
    finish(app);
    CHECK(app.error.empty());

    app.event({{"type", "stage"}, {"stage", "compile"}, {"status", "running"}});
    CHECK(app.status.find(tr("stage.compile")) != std::string::npos && app.progress == 0);
    for (auto op : {"check-toolchain", "verify-source"}) {
        app.event({{"type", "progress"}, {"operation", op}, {"completed", 1}, {"total", 4}});
        CHECK(app.status.find(label("stage", op)) != std::string::npos
              && app.status.find("1 / 4") != std::string::npos);
        CHECK(app.progress == .25f);
    }
    app.event({{"type", "output"}, {"text", "原始 {log}\n"}});
    CHECK(app.details.ends_with("原始 {log}\n"));
    sdk_errors(app);

    auto first = f.publish("game1"), second = f.publish("game2");
    write_json(f.current, second);
    write_json(f.previous, first);
    app.inputs.install = utf8(f.workspace);
    app.refresh_install();
    CHECK(app.can_play() && app.can_rollback());
#ifdef _WIN32
    wchar_t alias[32768];
    DWORD length = GetShortPathNameW(f.workspace.c_str(), alias, DWORD(std::size(alias)));
    CHECK(length && length < std::size(alias));
    app.inputs.install = utf8(Path(alias));
#else
    auto alias = f.root / "alias";
    fs::create_directory_symlink(f.workspace, alias);
    app.inputs.install = utf8(alias);
#endif
    app.refresh_install();
    CHECK(app.can_play() && app.can_rollback());
    app.inputs.install = utf8(f.root / "missing");
    app.install_changed();
    CHECK(!app.can_play() && !app.can_rollback() && app.status != tr("ready"));
    app.start(Work::play);
    finish(app);
    CHECK(setting("launcher.install").empty());
    app.error.clear();
    app.inputs.install = utf8(f.workspace);
    app.install_changed();
    std::this_thread::sleep_for(220ms);
    app.tick();
    CHECK(app.can_play());
    auto diagnostic = f.root / "diagnostics.zip";
    app.start(Work::diagnostic, diagnostic);
    finish(app);
    CHECK(app.status == format("diagnostics_saved", {{"path", utf8(diagnostic)}}));
    app.start(Work::rollback);
    app.cancel();
    finish(app);
    CHECK(!app.cancellable()
          && app.status == format("operation_cancelled", {{"operation", tr("rollback_action")}}));
    app.start(Work::rollback);
    finish(app);
    CHECK(app.status == tr("rolled_back")
          && read_json(f.current)["directory"] == first["directory"]);
    write_atomic(f.runtime / "hold", "test");
    app.start(Work::play);
    finish(app);
    CHECK(app.running() && app.status == tr("started") && !app.can_play() && !app.can_rollback());
    CHECK(setting("launcher.install") == utf8(f.workspace));
    fs::remove(f.runtime / "hold");
    for (int i = 0; i < 500 && app.running(); i++) {
        app.tick();
        std::this_thread::sleep_for(10ms);
    }
    CHECK(app.can_play() && app.status == format("exited", {{"code", "23"}}));
    // A failed settings write must not turn a running game into a failed start
    write_atomic(f.user / "settings.ini", "schema=2\n");
    write_atomic(f.runtime / "hold", "test");
    app.start(Work::play);
    finish(app);
    CHECK(app.running() && app.status == tr("started") && app.error.empty());
    std::string prefix = tr("install_save_error");
    CHECK(app.details.find(prefix.substr(0, prefix.find('{'))) != std::string::npos);
    fs::remove(f.runtime / "hold");
    for (int i = 0; i < 500 && app.running(); ++i) {
        app.tick();
        std::this_thread::sleep_for(10ms);
    }
    CHECK(!app.running());
    app.close();
    CHECK(app.done());
    std::cout << "Profile actions, worker events and installation changes passed\n";
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
