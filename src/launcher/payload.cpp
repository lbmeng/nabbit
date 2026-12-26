#include "payload.h"

#include <cstring>
#include <fstream>

namespace launcher {

static std::string digest_of(std::string_view bytes)
{
    Digest digest;
    digest.update(bytes.data(), bytes.size());
    return digest.finish();
}

std::shared_ptr<Payload> Payload::open(const Path &program)
{
    constexpr std::string_view magic = "NABBIT01";
    constexpr size_t footer = 64 + sizeof(uint64_t) + magic.size();
    std::ifstream input(program, std::ios::binary);
    char signature[magic.size()];
    if (!input.seekg(-std::streamoff(magic.size()), std::ios::end).read(signature, sizeof signature)
        || std::string_view(signature, sizeof signature) != magic)
        return {};

    auto result = std::shared_ptr<Payload>(new Payload);
    result->image = read_file(program, 96 * mib);
    std::string_view bytes = result->image;
    if (bytes.size() <= footer)
        fail("unsupported_manifest");
    auto body = bytes.substr(0, bytes.size() - footer);
    uint64_t length;
    std::memcpy(&length, bytes.data() + body.size() + 64, sizeof length);
    if (!length || length >= body.size() || digest_of(body) != bytes.substr(body.size(), 64))
        fail("unsupported_manifest");
    result->identifier = bytes.substr(body.size(), 64);
    result->archive =
        std::make_unique<ZipReader>(std::span(body.data() + body.size() - length, length), 10000);
    auto &doc = result->metadata;
    doc = parse_json(result->archive->read("bundle.json", 4 * mib));
#ifdef _WIN32
    constexpr auto platform = "windows";
#else
    constexpr auto platform = "linux";
#endif
    if (doc.value("schema", 0) != 2 || doc.value("platform", "") != platform
        || !lower_hex(doc.value("runtime", ""), 64) || !lower_hex(doc.value("revision", ""), 40)
        || !doc["downloads"].is_object() || doc["downloads"].empty() || !doc["files"].is_object()
        || doc["files"].size() + 1 != result->archive->count())
        fail("unsupported_manifest");
    for (auto path :
         {"source/tools/prepare_game.py", "source/tools/setup_launcher.py", "source/CMakeLists.txt",
          "source/tools/launcher_dependencies.json", "THIRD-PARTY.txt"})
        if (!doc["files"].contains(path))
            fail("missing_inputs");
    if (!doc["files"].contains(nstool_path))
        fail("missing_inputs");
    if (doc.contains("legacy_runtimes")) {
        const auto &keys = doc.at("legacy_runtimes");
        if (!keys.is_array())
            fail("unsupported_manifest");
        for (const auto &key : keys)
            if (!key.is_string() || !lower_hex(key.get_ref<const std::string &>(), 64))
                fail("unsupported_manifest");
    }
    return result;
}

std::string Payload::contents(const std::string &name) const
{
    auto bytes = archive->read(name, 32 * mib);
    const auto &entry = metadata.at("files").at(name);
    if (entry.at("size") != bytes.size() || entry.at("sha256") != digest_of(bytes))
        fail("invalid_inventory");
    return bytes;
}

std::string Payload::licenses() const
{
    return contents("THIRD-PARTY.txt");
}

void Payload::verify(const Check &check) const
{
    for (const auto &[name, info] : metadata.at("files").items()) {
        if (check)
            check();
        contents(name);
    }
}

void Payload::extract(const Path &root, const Check &check) const
{
    for (const auto &[name, info] : metadata.at("files").items()) {
        if (check)
            check();
        auto relative = path_of(name);
        if (relative.empty() || relative.has_root_path() || name.find_first_of("\\:") != name.npos
            || relative.lexically_normal() != relative)
            fail("invalid_inventory");
        for (const auto &part : relative)
            if (part.empty() || part == "." || part == "..")
                fail("invalid_inventory");
        auto target = root / relative;
        make_dirs(target.parent_path());
        std::ofstream output(target, std::ios::binary);
        auto bytes = contents(name);
        output.write(bytes.data(), bytes.size());
        output.close();
        if (!output)
            io_error(target);
#ifndef _WIN32
        if (name == nstool_path)
            fs::permissions(target, fs::perms::owner_exec, fs::perm_options::add);
#endif
    }
}

} // namespace launcher
