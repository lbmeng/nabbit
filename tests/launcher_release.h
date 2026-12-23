#pragma once

#include "launcher_test.h"
#include "releases.h"

namespace launcher {

inline Path fixture_path()
{
    auto path = executable_path();
    return path.parent_path() / ("nabbit-launcher-fixture" + path.extension().string());
}

struct ReleaseFixture : Temporary {
    Path workspace = root / path_of("安装 & games");
    Path runtime = workspace / "runtime";
    Path catalog = workspace / "graphics/shaders.bin";
    Path current = workspace / "current-build.json";
    Path previous = workspace / "previous-build.json";

    ReleaseFixture()
    {
        make_dirs(runtime);
        make_dirs(catalog.parent_path());
        write_atomic(catalog, "catalog");
    }

    Json publish(const std::string &name)
    {
        Path directory = workspace / "releases" / name;
        make_dirs(directory / "licenses");
        make_dirs(directory / "generated");
        fs::copy_file(fixture_path(), directory / game_file);
        Json files;
        for (auto file : {game_file, decoder_file, "generated/main.bin", "generated/sdk.bin",
                          "generated/romfs.bin", "generated/mii_fallback.bin",
                          "MHGURecomp-LICENSE.txt", "licenses/test.txt"}) {
            Path path = directory / file;
            if (file != std::string_view(game_file))
                write_atomic(path, name);
            files[file] = fingerprint(path);
        }
        return {{"schema", 1},
                {"graphics_prepared", true},
                {"directory", utf8(directory)},
                {"files", files},
                {"graphics",
                 {{"runtime", utf8(runtime)},
                  {"programs", 2},
                  {"catalog_sha256", fingerprint(catalog)["sha256"]}}}};
    }
};

} // namespace launcher
