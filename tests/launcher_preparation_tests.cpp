#include "launcher_release.h"
#include "preparation.h"
#include "cache.h"

using namespace launcher;

static void protocol()
{
    std::vector<Json> seen;
    Events events([&](auto e) { seen.push_back(e); });
    std::string id(32, 'f');
    Json event = {{"protocol", 1}, {"type", "output"}, {"text", "a\n分段"}, {"run_id", id}};
    for (char ch : event.dump() + "\n")
        events.append({&ch, 1});
    CHECK(seen.size() == 1 && seen[0] == event && events.id() == id);
    rejects([&] { events.finish(); }, tr("unfinished_install"));
    event["type"] = "task";
    event["status"] = "complete";
    events.append(event.dump() + "\r\n");
    events.finish();
    event["run_id"] = std::string(32, 'e');
    rejects([&] { events.append(event.dump() + "\n"); }, tr("changed_task"));
    for (std::string data :
         {"broken\n", "{}\n", "{\"protocol\":2,\"type\":\"task\"}\n",
          "{\"protocol\":1,\"type\":\"task\",\"run_id\":\"\"}\n", "{\"protocol\":1}"}) {
        Events bad([](auto) {});
        rejects([&] {
            bad.append(data);
            bad.finish();
        });
    }
    rejects([] { Events([](auto) {}).append(std::string(mib + 1, 'a')); }, tr("event_too_large"));
}

static void inventory()
{
    Temporary tmp;
    auto package = tmp.root / path_of("离线 Nabbit");
    make_dirs(package);
    Bundle bundle(package);
    auto discard = [](auto) {};
    auto check = [] {};
    rejects([&] { bundle.verify(discard, check); }, tr("unreadable_manifest"));
    auto file = package / "bundle.json";
    auto paths = Bundle::paths();
    for (auto &[key, path] : paths.items()) {
        if (key == "toolchain" || key == "source_root" || key == "graphics_sdk")
            continue;
        auto dest = package / path_of(path.get<std::string>());
        make_dirs(dest.parent_path());
        write_atomic(dest, "test");
    }
    for (auto name : {"source/CMakeLists.txt", "source/src/common/assets/nabbit.ico",
                      "runtime/graphics-sdk/graphics-sdk.json",
#ifdef _WIN32
                      "runtime/toolchain/bin/x86_64-w64-mingw32-clang.exe",
                      "runtime/toolchain/bin/x86_64-w64-mingw32-clang++.exe"
#else
                      "runtime/toolchain/sysroot/usr/include/stdlib.h",
                      "runtime/toolchain/bin/clang", "runtime/toolchain/bin/clang++",
                      "runtime/toolchain/bin/ld.lld", "runtime/toolchain/bin/ar",
                      "runtime/toolchain/bin/ranlib"
#endif
         }) {
        auto dest = package / name;
        make_dirs(dest.parent_path());
        write_atomic(dest, "test");
    }
    Json files;
    for (auto &entry : fs::recursive_directory_iterator(package)) {
        if (entry.is_directory())
            continue;
#ifndef _WIN32
        fs::permissions(entry.path(), fs::perms::owner_all);
#endif
        files[relative_name(entry.path(), package)] = fingerprint(entry.path());
    }
    Json manifest = {{"schema", 1}, {"paths", paths}, {"files", files}, {"version", "test"}};
    write_json(file, manifest);
    CHECK(bundle.version() == "test");
    CHECK(bundle.release_tag().empty());
    manifest["release"] = "v1.0.2";
    write_json(file, manifest);
    CHECK(bundle.release_tag() == "v1.0.2" && bundle.version() == "test");
    manifest["release"] = "invalid\ntag";
    write_json(file, manifest);
    CHECK(bundle.release_tag().empty());
    manifest.erase("release");
    write_json(file, manifest);
    size_t count = 0;
    bundle.verify([&](auto e) { count = e.at("completed"); }, check);
    CHECK(count == files.size());
    rejects([&] { bundle.verify(discard, [] { throw Cancelled(); }); }, tr("cancelled"));
    write_atomic(package / "extra", "unexpected");
    rejects([&] { bundle.verify(discard, check); }, tr("unexpected_files"));
    fs::remove(package / "extra");
    manifest["paths"]["worker"] = "../outside";
    write_json(file, manifest);
    rejects([&] { bundle.verify(discard, check); }, tr("unsupported_manifest"));
    manifest["paths"] = paths;
    write_json(file, manifest);
#ifndef _WIN32
    fs::permissions(bundle.component("python"), fs::perms::owner_read);
    rejects([&] { bundle.verify(discard, check); });
    fs::permissions(bundle.component("python"), fs::perms::owner_all);
    fs::create_directory_symlink(tmp.user, package / "link");
    rejects([&] { bundle.verify(discard, check); }, tr("package_link"));
    fs::remove(package / "link");
#endif
    write_atomic(bundle.component("worker"), "fail");
    rejects([&] { bundle.verify(discard, check); });
}

static void preparation()
{
    ReleaseFixture f;
    auto root = f.root / "tools & compiler";
    make_dirs(root / "source/tools");
    Bundle bundle(root);
    Inputs in = Inputs::load(f.user);
    CHECK(path_of(in.install) == f.user / "installation" && !in.imported);
    rejects([&] { bundle.request(in); }, tr("select_package"));
    in.source = utf8(f.root / "test.nsp");
    in.keys = utf8(f.root / "prod.keys");
    in.update = utf8(f.root / "update.nsp");
    CHECK(bundle.request(in)["update"] == in.update);
    in.imported = true;
    in.game = utf8(f.root / "imported");
    CHECK(!bundle.request(in).contains("keys") && !bundle.request(in).contains("nstool"));
    in.firmware = utf8(f.root / "firmware.zip");
    CHECK(bundle.request(in)["keys"] == in.keys && !bundle.request(in).contains("update"));
    CHECK(bundle.request(in)["nstool"] == utf8(bundle.component("nstool")));
    in.remember();
    CHECK(Inputs::load(f.user).firmware == in.firmware);
    in.keys.clear();
    rejects([&] { bundle.request(in); }, tr("firmware_keys"));
    std::atomic_bool cancel = false;
    in.install = utf8(root / "bad");
    rejects([&] { prepare(bundle, in, [](auto) {}, cancel); }, tr("outside_package"));
    auto exe = bundle.component("python");
    make_dirs(exe.parent_path());
    fs::copy_file(fixture_path(), exe);
    write_json(f.current, f.publish("native"));
    Json request = {{"schema", 1}};
    cancel = true;
    rejects([&] { run_worker(bundle, f.workspace, request, [](auto) {}, cancel); },
            tr("cancelled"));
    cancel = false;
    auto stale = f.workspace / ("request-" + random_id() + ".json");
    auto other = f.workspace / ("request-" + random_id() + ".json");
    auto custom = f.workspace / "request-manual.json";
    in.firmware.clear();
    write_json(stale, bundle.request(in));
    write_json(other, request);
    write_json(custom, bundle.request(in));
    for (auto name : {"request.lock", "prepare.lock"}) {
        Lock active(f.workspace / name, "installation_busy");
        rejects([&] { run_worker(bundle, f.workspace, request, [](auto) {}, cancel); },
                tr("installation_busy"));
        CHECK(fs::exists(stale));
    }
    run_worker(
        bundle, f.workspace, request,
        [&](const Json &event) {
            if (event.value("status", "") != "running")
                return;
            for (const auto &entry : fs::directory_iterator(f.workspace)) {
                if (utf8(entry.path().filename()).starts_with("request-"))
                    CHECK(entry.path() == other || entry.path() == custom);
            }
        },
        cancel);
    CHECK(!fs::exists(stale) && read_json(other) == request
          && read_json(custom) == bundle.request(in));
    fs::remove(other);
    fs::remove(custom);
    // Cancel at the completion event, before the headless integrity check
    auto late = [&](const Json &event) {
        if (event.value("status", "") == "complete")
            cancel = true;
    };
    run_worker(bundle, f.workspace, request, late, cancel, PreparationMode::Headless);
    CHECK(cancel && !fs::exists(f.workspace / "cancel.json"));
    cancel = false;
    write_atomic(f.workspace / "releases/native/generated/main.bin", "damaged");
    rejects(
        [&] { run_worker(bundle, f.workspace, request, late, cancel, PreparationMode::Headless); },
        tr("release_damaged"));
    CHECK(cancel && !fs::exists(f.workspace / "cancel.json"));
    cancel = false;
    request["cancel"] = true;
    rejects([&] { run_worker(bundle, f.workspace, request, [&](auto) { cancel = true; }, cancel); },
            tr("cancelled"));
    CHECK(read_json(f.workspace / "cancel.json")["run_id"] == std::string(32, 'a'));
    for (auto &entry : fs::directory_iterator(f.workspace))
        CHECK(!utf8(entry.path().filename()).starts_with("request-"));
}

static void packaged_worker(bool single)
{
    Temporary temp;
    std::optional<Cache> cache;
    auto payload = single ? Payload::open("launcher.bin") : nullptr;
    CHECK(!single || payload);
    auto bundle = single ? cache.emplace().resolve(
                               *payload, [](auto &) {}, [] {}, {}, true)
                         : Bundle(fs::current_path());
    Inputs inputs;
    inputs.imported = true;
    auto game = temp.root / path_of("故意不完整的游戏");
    make_dirs(game);
    inputs.game = utf8(game);
    auto workspace = temp.root / path_of("安装 目录");
    bool started = false, failed = false, error = false;
    auto notify = [&](const Json &event) {
        if (event.at("type") == "task") {
            if (event.at("status") == "running")
                started = true;
            if (event.at("status") == "failed")
                failed = true;
        }
        if (event.at("type") == "error" && !event.at("message").get<std::string>().empty())
            error = true;
    };
    std::atomic_bool cancel = false;
    rejects([&] { run_worker(bundle, workspace, bundle.request(inputs), notify, cancel); });
    CHECK(started && failed && error);
    CHECK(read_json(workspace / "prepare.json")["status"] == "failed");
    CHECK(!fs::exists(workspace / "current-build.json"));
    std::cout
        << "Native client received the offline worker's failure without publishing a release\n";
}

int main(int argc, char **argv)
try {
    if (argc == 2
        && (std::string_view(argv[1]) == "--package" || std::string_view(argv[1]) == "--single")) {
        packaged_worker(std::string_view(argv[1]) == "--single");
        return 0;
    }
    protocol();
    inventory();
    preparation();
    std::cout << "Native inputs, package checks, events and worker cancellation passed\n";
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
