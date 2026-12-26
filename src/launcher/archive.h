#pragma once

#include "files.h"

#include <span>
#include <vector>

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
    // The caller keeps the compressed bytes alive for the life of the reader
    explicit ZipReader(std::span<const char> bytes, size_t max_entries);
    ~ZipReader();
    std::string read(const std::string &name, size_t limit);
    void extract(const std::string &name, const Path &destination, uint64_t size);
    size_t count() const;
    bool contains(const std::string &name) const;
    std::vector<std::pair<std::string, uint64_t>> entries() const;

private:
    void index(size_t max_entries);
    struct State;
    std::unique_ptr<State> state;
};

} // namespace launcher
