#include <array>
#include <cstring>
#include <iostream>
#include <memory>
#include <vector>

#include <pietendo/hac/BKTREncryptedStream.h>
#include <pietendo/hac/BKTRSubsectionEncryptedStream.h>
#include <tc/crypto/Aes128CtrEncryptor.h>
#include <tc/io/MemoryStream.h>

static void put(std::vector<byte_t> &bytes, size_t offset, uint64_t value, size_t width)
{
    for (size_t i = 0; i < width; ++i)
        bytes[offset + i] = static_cast<byte_t>(value >> (8 * i));
}

int main()
{
    std::array<byte_t, 16> key{}, counter{};
    std::array<byte_t, 64> base{};
    for (size_t i = 0; i < base.size(); ++i)
        base[i] = static_cast<byte_t>(i * 3);
    std::vector<byte_t> table(0x8000);
    put(table, 4, 1, 4);
    put(table, 8, base.size(), 8);
    put(table, 0x4004, 1, 4);
    put(table, 0x4008, base.size(), 8);
    tc::crypto::EncryptAes128Ctr(table.data(), table.data(), table.size(), 0, key.data(),
                                 key.size(), counter.data(), counter.size());
    auto patch_stream = std::make_shared<tc::io::MemoryStream>(table.data(), table.size());
    auto base_stream = std::make_shared<tc::io::MemoryStream>(base.data(), base.size());
    pie::hac::sContentArchiveFsHeaderPatchInfo info{};
    info.indirect_bucket.size.wrap(table.size());
    info.aes_ctr_ex_bucket.offset.wrap(table.size());
    pie::hac::BKTRSubsectionEncryptedStream empty(patch_stream, key, counter,
                                                  info.aes_ctr_ex_bucket);
    byte_t byte = 0x55;
    if (empty.length() != 0 || empty.read(&byte, 1) != 0 || byte != 0x55)
        return 1;
    pie::hac::BKTREncryptedStream merged(patch_stream, key, counter, info, base_stream);
    std::array<byte_t, 64> output{};
    if (merged.length() != static_cast<int64_t>(base.size())
        || merged.read(output.data(), output.size()) != output.size() || output != base)
        return 1;
    merged.seek(17, tc::io::SeekOrigin::Begin);
    if (merged.read(output.data(), output.size()) != base.size() - 17
        || std::memcmp(output.data(), base.data() + 17, base.size() - 17))
        return 1;
    std::cout << "Empty AES-CTR-EX table preserves the complete base storage\n";
    return 0;
}
