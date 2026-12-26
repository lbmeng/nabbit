#include "archive.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <miniz.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace launcher {

struct CloseFile {
    void operator()(FILE *file) const
    {
        fclose(file);
    }
};
using Stream = std::unique_ptr<FILE, CloseFile>;

static Stream open_file(const Path &path, bool create)
{
#ifdef _WIN32
    FILE *file = _wfopen(path.c_str(), create ? L"wbx" : L"rb");
#else
    FILE *file = fopen(path.c_str(), create ? "wbxe" : "rbe");
#endif
    if (!file)
        io_error(path);
    return Stream(file);
}

static void flush(Stream &file)
{
    if (fflush(file.get()))
        fail("not_writable");
#ifdef _WIN32
    if (_commit(_fileno(file.get())))
        fail("not_writable");
#else
    if (fsync(fileno(file.get())))
        fail("not_writable");
#endif
    if (fclose(file.release()))
        fail("not_writable");
}

void copy_payload(const Path &source, const Path &target, const Json &record)
{
    auto input = open_file(source, false);
    auto output = open_file(target, true);
    uint64_t left = record.at("size").get<uint64_t>();
    Digest digest;
    char block[32768];
    while (left) {
        size_t bytes = std::min<uint64_t>(sizeof block, left);
        if (fread(block, 1, bytes, input.get()) != bytes)
            io_error(source);
        digest.update(block, bytes);
        if (fwrite(block, 1, bytes, output.get()) != bytes)
            io_error(target);
        left -= bytes;
    }
    if (fgetc(input.get()) != EOF || ferror(input.get())
        || digest.finish() != record.at("sha256").get<std::string>())
        fail("save_copy_changed");
    flush(output);
}

struct ZipWriter::State {
    Path target, temporary;
    Stream stream;
    mz_zip_archive zip{};
    ~State()
    {
        if (zip.m_pState)
            mz_zip_writer_end(&zip);
        stream.reset();
        std::error_code ignored;
        if (!temporary.empty())
            fs::remove(temporary, ignored);
    }
};

ZipWriter::ZipWriter(const Path &destination) : state(std::make_unique<State>())
{
    make_dirs(destination.parent_path());
    state->target = destination;
    auto path = destination;
    path += "." + random_id() + ".tmp";
    state->stream = open_file(path, true);
    state->temporary = path;
    if (!mz_zip_writer_init_cfile(&state->zip, state->stream.get(), 0))
        fail("not_writable");
}

ZipWriter::~ZipWriter() = default;

void ZipWriter::add(const std::string &name, std::string_view data)
{
    if (!mz_zip_writer_add_mem(&state->zip, name.c_str(), data.data(), data.size(),
                               MZ_DEFAULT_LEVEL))
        fail("not_writable");
}

void ZipWriter::add_file(const std::string &name, const Path &path, const Json &record)
{
    // Hash exactly the bytes handed to the compressor. Never unwind a C callback.
    struct Payload {
        Stream stream;
        uint64_t size, offset = 0;
        Digest digest{};
        bool failed = false;
    } payload{open_file(path, false), record.at("size").get<uint64_t>()};
    auto read = [](void *opaque, mz_uint64 offset, void *buffer, size_t n) -> size_t {
        auto &p = *static_cast<Payload *>(opaque);
        if (offset != p.offset || p.offset > p.size) {
            p.failed = true;
            return 0;
        }
        n = std::min<uint64_t>(n, p.size - p.offset);
        if (!n)
            return 0;
        size_t got = fread(buffer, 1, n, p.stream.get());
        try {
            p.digest.update(buffer, got);
        } catch (...) {
            p.failed = true;
            return 0;
        }
        p.offset += got;
        return got;
    };
    if (!mz_zip_writer_add_read_buf_callback(&state->zip, name.c_str(), read, &payload,
                                             payload.size, nullptr, nullptr, 0, MZ_DEFAULT_LEVEL,
                                             nullptr, 0, nullptr, 0))
        fail("not_writable");
    if (payload.failed || payload.offset != payload.size || ferror(payload.stream.get())
        || payload.digest.finish() != record.at("sha256").get<std::string>())
        fail("save_export_changed");
}

void ZipWriter::publish()
{
    if (!mz_zip_writer_finalize_archive(&state->zip) || !mz_zip_writer_end(&state->zip))
        fail("not_writable");
    flush(state->stream);
    move_file(state->temporary, state->target, true);
    state->temporary.clear();
}

struct ZipReader::State {
    Stream stream;
    mz_zip_archive zip{};
    struct Entry {
        unsigned index;
        uint64_t size;
    };
    std::map<std::string, Entry> entries;
    ~State()
    {
        if (zip.m_pState)
            mz_zip_reader_end(&zip);
    }
};

ZipReader::ZipReader(const Path &source, size_t max_entries) : state(std::make_unique<State>())
{
    state->stream = open_file(source, false);
    auto &zip = state->zip;
    if (!mz_zip_reader_init_cfile(&zip, state->stream.get(), 0,
                                  MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY))
        fail("archive_format");
    index(max_entries);
}

ZipReader::ZipReader(std::span<const char> bytes, size_t max_entries)
    : state(std::make_unique<State>())
{
    if (!mz_zip_reader_init_mem(&state->zip, bytes.data(), bytes.size(),
                                MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY))
        fail("archive_format");
    index(max_entries);
}

void ZipReader::index(size_t max_entries)
{
    auto &zip = state->zip;
    if (zip.m_total_files > max_entries)
        fail("archive_entries");
    for (unsigned i = 0; i < zip.m_total_files; i++) {
        mz_zip_archive_file_stat info{};
        if (!mz_zip_reader_file_stat(&zip, i, &info)
            || mz_zip_reader_get_filename(&zip, i, nullptr, 0) != std::strlen(info.m_filename) + 1)
            fail("archive_entries");
        std::string name = info.m_filename;
        bool directory = name.ends_with('/');
        auto mode = (info.m_external_attr >> 16) & 0170000;
        if (info.m_is_encrypted || !info.m_is_supported || directory != bool(info.m_is_directory)
            || (mode && mode != (directory ? 0040000 : 0100000))
            || (directory && info.m_uncomp_size))
            fail("archive_link");
        if (!state->entries.emplace(name, State::Entry{i, info.m_uncomp_size}).second)
            fail("archive_entries");
    }
}

ZipReader::~ZipReader() = default;
size_t ZipReader::count() const
{
    return state->entries.size();
}
bool ZipReader::contains(const std::string &name) const
{
    return state->entries.contains(name);
}

std::vector<std::pair<std::string, uint64_t>> ZipReader::entries() const
{
    std::vector<std::pair<std::string, uint64_t>> result;
    for (const auto &[name, entry] : state->entries)
        result.emplace_back(name, entry.size);
    return result;
}

std::string ZipReader::read(const std::string &name, size_t limit)
{
    if (!contains(name))
        fail("archive_inventory");
    auto entry = state->entries.at(name);
    if (entry.size > limit)
        fail("manifest_size");
    std::string text(entry.size, '\0');
    if (!mz_zip_reader_extract_to_mem(&state->zip, entry.index, text.data(), text.size(), 0))
        fail("archive_format");
    return text;
}

void ZipReader::extract(const std::string &name, const Path &destination, uint64_t size)
{
    if (!contains(name))
        fail("archive_inventory");
    auto entry = state->entries.at(name);
    if (entry.size != size)
        fail("archive_file_size");
    struct Payload {
        Stream file;
        uint64_t limit, offset = 0;
    } data{open_file(destination, true), size};
    auto write = [](void *opaque, mz_uint64 offset, const void *buffer, size_t bytes) -> size_t {
        auto &out = *static_cast<Payload *>(opaque);
        if (out.offset != offset || bytes > out.limit - out.offset)
            return 0;
        out.offset += bytes;
        return fwrite(buffer, 1, bytes, out.file.get());
    };
    if (!mz_zip_reader_extract_to_callback(&state->zip, entry.index, write, &data, 0)
        || data.offset != size)
        fail("save_checksum");
    flush(data.file);
}

} // namespace launcher
