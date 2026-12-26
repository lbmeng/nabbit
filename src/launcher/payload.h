#pragma once

#include "archive.h"

namespace launcher {

class Payload {
public:
    // Unpackaged developer builds and older offline bundles have no trailer
    static std::shared_ptr<Payload> open(const Path &program);
    const Json &manifest() const
    {
        return metadata;
    }
    const std::string &id() const
    {
        return identifier;
    }
    std::string licenses() const;
    void verify(const Check &check = {}) const;
    void extract(const Path &root, const Check &check) const;

private:
    Payload() = default;
    std::string image;
    std::string identifier;
    std::unique_ptr<ZipReader> archive;
    Json metadata;

    std::string contents(const std::string &name) const;
};

} // namespace launcher
