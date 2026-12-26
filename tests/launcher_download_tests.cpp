#include "download.h"
#include "launcher_test.h"

using namespace launcher;

int main()
try {
    Temporary tmp;
    auto directory = tmp.root / "downloads";
    auto offline = tmp.root / "offline";
    make_dirs(offline);
    auto source = offline / "tool";
    write_atomic(source, "abcdef");
    auto item = fingerprint(source);
    auto path = directory / item.at("sha256").get<std::string>();
    auto part = path;
    part += ".part";
    item["url"] = "https://example.org/tool";
    Json inputs = {{"example", item}};
    auto check = [] {};
    auto report = [](const Json &value) {
        if (value.at("type") == "progress")
            CHECK(value.at("completed") <= value.at("total"));
    };
    unsigned calls = 0;
    Transfer interrupted = [&](auto &, uint64_t offset, auto &write, auto &) {
        ++calls;
        CHECK(offset == 0);
        write("abc", 3);
        throw Cancelled();
    };
    rejects([&] { fetch_inputs(inputs, directory, {}, report, check, interrupted); },
            tr("cancelled"));
    CHECK(calls == 1 && read_file(part, 10) == "abc" && !fs::exists(path));
    Transfer resume = [&](auto &, uint64_t offset, auto &write, auto &) {
        ++calls;
        CHECK(offset == 3);
        write("def", 3);
    };
    fetch_inputs(inputs, directory, {}, report, check, resume);
    CHECK(read_file(path, 10) == "abcdef" && !fs::exists(part));
    fetch_inputs(inputs, directory, {}, report, check, interrupted);
    CHECK(calls == 2);

    write_atomic(path, "xxxxxx");
    write_atomic(part, "ab");
    Transfer restart = [&](auto &, uint64_t offset, auto &write, auto &) {
        ++calls;
        if (offset)
            throw RestartDownload{};
        write("abcdef", 6);
    };
    fetch_inputs(inputs, directory, {}, report, check, restart);
    CHECK(calls == 4 && read_file(path, 10) == "abcdef");
    fs::remove(path);
    write_atomic(source, "123456");
    rejects([&] { fetch_inputs(inputs, directory, offline, report, check, interrupted); });
    CHECK(!fs::exists(path));
    write_atomic(source, "abcdef");
    fetch_inputs(inputs, directory, offline, report, check, interrupted);
    CHECK(calls == 4 && read_file(path, 10) == "abcdef");

    for (auto bad : {"file:///tool", "http://example.org/tool"}) {
        inputs["example"]["url"] = bad;
        rejects([&] { fetch_inputs(inputs, directory, {}, report, check, resume); },
                tr("invalid_inventory"));
    }
    inputs["example"] = item;
    inputs["example"]["sha256"] = "../outside";
    rejects([&] { fetch_inputs(inputs, directory, {}, report, check, resume); },
            tr("invalid_inventory"));
    CHECK(calls == 4);
    std::cout << "Verified downloads, cancellation, resume, offline import and repair passed\n";
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
