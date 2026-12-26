#include "download.h"
#include "archive.h"

#include <fstream>
#include <thread>

namespace launcher {

static void check_destination(const Path &path)
{
    if (is_link(path)
        || (fs::exists(path) && (!fs::is_regular_file(path) || fs::hard_link_count(path) != 1)))
        fail("package_link");
}

static void download(const Path &path, const Json &input, const Path &offline,
                     const Transfer &transfer, const std::function<void(uint64_t)> &progress,
                     const Check &check)
{
    auto size = input.at("size").get<uint64_t>();
    auto hash = input.at("sha256").get<std::string>();
    auto url = input.at("url").get<std::string>();
    Json expected = {{"size", size}, {"sha256", hash}};
    check_destination(path);
    if (fs::exists(path) && fs::file_size(path) == size && fingerprint(path, check) == expected)
        return;

    auto part = path;
    part += ".part";
    check_destination(part);
    if (!offline.empty()) {
        auto file = offline / hash;
        if (!fs::exists(file))
            file = offline / path_of(url.substr(url.rfind('/') + 1));
        if (!fs::is_regular_file(file) || is_link(file) || fs::file_size(file) != size)
            fail("cache_missing");
        fs::remove(part);
        copy_payload(file, part, expected);
        move_file(part, path, true);
        return;
    }

    // Keep interrupted transfers for a Range request, never a failed digest
    auto mirror = url;
    if (url.starts_with("https://archive.ubuntu.com/ubuntu/"))
        mirror = "https://snapshot.ubuntu.com/ubuntu/20261224T000000Z/"
                 + url.substr(std::string_view("https://archive.ubuntu.com/ubuntu/").size());
    for (unsigned attempt = 0;; ++attempt) {
        check();
        uint64_t offset = fs::exists(part) ? fs::file_size(part) : 0;
        if (offset > size) {
            fs::remove(part);
            offset = 0;
        }
        try {
            if (offset < size) {
                std::ofstream file(part, std::ios::binary | std::ios::app);
                if (!file)
                    io_error(part);
                uint64_t last = offset;
                transfer(
                    attempt < 2 ? url : mirror, offset,
                    [&](const char *data, size_t length) {
                        check();
                        if (length > size - offset)
                            throw RestartDownload{};
                        file.write(data, length);
                        if (!file)
                            io_error(part);
                        offset += length;
                        if (offset - last >= mib) {
                            progress(offset);
                            last = offset;
                        }
                    },
                    check);
                file.close();
                if (!file)
                    io_error(part);
            }
            if (offset != size)
                fail("download_failed");
            if (fingerprint(part, check) != expected) {
                fs::remove(part);
                fail("download_hash");
            }
            move_file(part, path, true);
            return;
        } catch (const RestartDownload &) {
            fs::remove(part);
            if (attempt >= 3)
                fail("download_failed");
        } catch (const Cancelled &) {
            throw;
        } catch (const std::exception &) {
            if (attempt >= 3)
                throw;
        }
        for (unsigned tick = 0; tick < 5 * (attempt + 1); ++tick) {
            check();
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

void fetch_inputs(const Json &inputs, const Path &directory, const Path &offline,
                  const Notify &notify, const Check &check, const Transfer &transfer)
{
    if (!inputs.is_object() || inputs.empty() || inputs.size() > 256)
        fail("invalid_inventory");
    uint64_t total = 0, completed = 0;
    for (const auto &input : inputs) {
        if (!lower_hex(input.value("sha256", ""), 64) || !input.at("size").is_number_unsigned()
            || !input.at("size").get<uint64_t>() || input.at("size").get<uint64_t>() > 512 * mib
            || !input.value("url", "").starts_with("https://"))
            fail("invalid_inventory");
        total += input.at("size").get<uint64_t>();
    }
    auto progress = [&](uint64_t bytes) {
        notify({{"type", "progress"},
                {"operation", "download-tools"},
                {"completed", completed + bytes},
                {"total", total}});
    };
    make_dirs(directory);
    for (const auto &[name, item] : inputs.items()) {
        check();
        notify({{"type", "output"}, {"text", name + "\n"}});
        try {
            download(directory / item.at("sha256").get<std::string>(), item, offline, transfer,
                     progress, check);
        } catch (const Cancelled &) {
            throw;
        } catch (const std::exception &error) {
            throw std::runtime_error(name + ": " + error.what());
        }
        completed += item.at("size").get<uint64_t>();
        progress(0);
    }
}

} // namespace launcher
