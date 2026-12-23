#pragma once

#include "files.h"

namespace launcher {

void copy_payload(const Path &source, const Path &target, const Json &record);

class ZipWriter {
public:
    explicit ZipWriter(const Path &destination);
    ~ZipWriter();
    void add(const std::string &name, std::string_view data);
    void add_file(const std::string &name, const Path &path, const Json &record);
    void publish();

private:
    struct State;
    std::unique_ptr<State> state;
};

class ZipReader {
public:
    explicit ZipReader(const Path &source, size_t max_entries);
    ~ZipReader();
    std::string read(const std::string &name, size_t limit);
    void extract(const std::string &name, const Path &destination, uint64_t size);
    size_t count() const;
    bool contains(const std::string &name) const;

private:
    struct State;
    std::unique_ptr<State> state;
};

} // namespace launcher
