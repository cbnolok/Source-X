/**
* @file test_files.h
* @brief Test plumbing: little-endian byte building, temporary files, a hand layout of UOP packages, the gated
*  real-client directories.
*
* The bytes are laid out from the format references (uop_package.h's header comment, UODynamapper's uocf
*  uop_container, the map UOP parser Sphere's CUOInstall had), never with code of the library: the tests compare
*  what the library reads with values written here by hand.
*/

#ifndef UOFILES_TEST_FILES_H
#define UOFILES_TEST_FILES_H

#include <algorithm>
#include <doctest/doctest.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#if defined(UOFILES_ZLIB_SUBDIR_HEADER)
#   include <zlib/zlib.h>
#else
#   include <zlib.h>
#endif

namespace uofiles_test
{

/// A byte buffer built field by field, little-endian.
class Bytes
{
public:
    std::vector<std::uint8_t> data;

    std::size_t size() const noexcept { return data.size(); }

    Bytes& u8(std::uint32_t value)
    {
        data.push_back(static_cast<std::uint8_t>(value & 0xFFu));
        return *this;
    }
    Bytes& u16(std::uint32_t value) { return u8(value).u8(value >> 8u); }
    Bytes& i16(int value) { return u16(static_cast<std::uint32_t>(static_cast<std::uint16_t>(static_cast<std::int16_t>(value)))); }
    Bytes& u32(std::uint32_t value) { return u16(value & 0xFFFFu).u16(value >> 16u); }
    Bytes& u64(std::uint64_t value)
    {
        return u32(static_cast<std::uint32_t>(value & 0xFFFFFFFFu)).u32(static_cast<std::uint32_t>(value >> 32u));
    }
    Bytes& zeros(std::size_t count)
    {
        data.insert(data.end(), count, std::uint8_t{0});
        return *this;
    }
    Bytes& raw(const std::vector<std::uint8_t>& bytes)
    {
        data.insert(data.end(), bytes.begin(), bytes.end());
        return *this;
    }
    Bytes& text(const char* chars)
    {
        for (; *chars != '\0'; ++chars)
            data.push_back(static_cast<std::uint8_t>(*chars));
        return *this;
    }
    void put_u32_at(std::size_t pos, std::uint32_t value)
    {
        for (unsigned i = 0; i < 4; ++i)
            data.at(pos + i) = static_cast<std::uint8_t>((value >> (8u * i)) & 0xFFu);
    }
    void put_u64_at(std::size_t pos, std::uint64_t value)
    {
        for (unsigned i = 0; i < 8; ++i)
            data.at(pos + i) = static_cast<std::uint8_t>((value >> (8u * i)) & 0xFFu);
    }
};

/// A file in the temporary directory with the given bytes, removed when the object goes.
class TempFile
{
public:
    explicit TempFile(const std::vector<std::uint8_t>& bytes, const char* suffix = ".bin")
    {
        static std::atomic<unsigned> counter{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const std::filesystem::path file = std::filesystem::temp_directory_path() /
            ("uofiles_test_" + std::to_string(stamp) + "_" + std::to_string(counter.fetch_add(1)) + suffix);
        m_path = file.string();
        std::FILE* out = std::fopen(m_path.c_str(), "wb");
        if (out != nullptr)
        {
            if (!bytes.empty())
                std::fwrite(bytes.data(), 1, bytes.size(), out);
            std::fclose(out);
        }
    }
    ~TempFile()
    {
        std::error_code ignored;
        std::filesystem::remove(m_path, ignored);
    }
    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;

    const std::string& path() const noexcept { return m_path; }

private:
    std::string m_path;
};

/// The bytes compressed by zlib (compress(): a zlib stream, as the clients' UOP payloads).
inline std::vector<std::uint8_t> zlib_compress(const std::vector<std::uint8_t>& plain)
{
    uLongf packed_size = compressBound(static_cast<uLong>(plain.size()));
    std::vector<std::uint8_t> packed(packed_size);
    const int result = compress(packed.data(), &packed_size, plain.data(), static_cast<uLong>(plain.size()));
    REQUIRE(result == Z_OK);
    packed.resize(packed_size);
    return packed;
}

/// The bytes of a zlib stream (the whole of packed), inflated by zlib.
inline std::vector<std::uint8_t> zlib_inflate(const std::vector<std::uint8_t>& packed)
{
    z_stream stream{};
    REQUIRE(inflateInit(&stream) == Z_OK);
    stream.next_in = const_cast<Bytef*>(packed.data());
    stream.avail_in = static_cast<uInt>(packed.size());
    std::vector<std::uint8_t> plain;
    std::uint8_t chunk[4096];
    int result = Z_OK;
    while (result == Z_OK)
    {
        stream.next_out = chunk;
        stream.avail_out = static_cast<uInt>(sizeof(chunk));
        result = inflate(&stream, Z_NO_FLUSH);
        plain.insert(plain.end(), chunk, chunk + (sizeof(chunk) - stream.avail_out));
    }
    inflateEnd(&stream);
    REQUIRE(result == Z_STREAM_END);
    return plain;
}

/// The bytes of a string of hex digits, two per byte (the form of codec_vectors.h).
inline std::vector<std::uint8_t> from_hex(const char* hex)
{
    auto digit = [](char c) -> std::uint8_t {
        if (c >= '0' && c <= '9')
            return static_cast<std::uint8_t>(c - '0');
        if (c >= 'a' && c <= 'f')
            return static_cast<std::uint8_t>(c - 'a' + 10);
        REQUIRE((c >= 'A' && c <= 'F'));
        return static_cast<std::uint8_t>(c - 'A' + 10);
    };
    std::vector<std::uint8_t> out;
    for (; hex[0] != '\0'; hex += 2)
    {
        REQUIRE(hex[1] != '\0');
        out.push_back(static_cast<std::uint8_t>((digit(hex[0]) << 4u) | digit(hex[1])));
    }
    return out;
}

/// One entry to lay out in a hand-made UOP package. A slot with no payload is laid out as an empty (all-zero) slot.
struct UopSlot
{
    bool empty = false;
    std::uint64_t hash = 0;
    std::vector<std::uint8_t> stored;   // The payload bytes as they go in the file.
    std::uint32_t size = 0;             // The decompressed size written in the slot.
    std::uint16_t compression = 0;
    std::uint32_t header_size = 12;     // The data block header before the payload (filled with 0xAB bytes).
};

/// The layout of a UOP package, as the clients ship it:
///  version 4: 40-byte header, then each block of the entry table followed by the data blocks of its slots;
///  version 5: 512-byte header, the data blocks, then the entry table (the 2024 and 2026 Classic Client packages).
/// slots_per_block splits the slots into blocks; the header's entry count is the number of used slots, unless
///  declared_count is set.
inline std::vector<std::uint8_t> make_uop(std::uint32_t version, const std::vector<UopSlot>& slots,
                                          std::size_t slots_per_block, std::int64_t declared_count = -1)
{
    std::uint32_t used = 0;
    for (const UopSlot& slot : slots)
        used += slot.empty ? 0u : 1u;

    Bytes out;
    out.text("MYP").u8(0).u32(version).u32(0xFD23EC43u).u64(0).u32(static_cast<std::uint32_t>(slots_per_block))
        .u32(declared_count >= 0 ? static_cast<std::uint32_t>(declared_count) : used);
    out.zeros((version == 4 ? 40u : 512u) - out.size());

    std::vector<std::uint64_t> data_offsets(slots.size(), 0);
    auto write_data = [&](std::size_t first, std::size_t last) {
        for (std::size_t i = first; i < last; ++i)
        {
            if (slots[i].empty)
                continue;
            data_offsets[i] = out.size();
            for (std::uint32_t k = 0; k < slots[i].header_size; ++k)
                out.u8(0xABu);
            out.raw(slots[i].stored);
        }
    };
    auto write_slot = [&](std::size_t pos, std::size_t i) {
        Bytes slot;
        if (!slots[i].empty)
        {
            slot.u64(data_offsets[i]).u32(slots[i].header_size).u32(static_cast<std::uint32_t>(slots[i].stored.size()))
                .u32(slots[i].size).u64(slots[i].hash).u32(0x12345678u).u16(slots[i].compression);
        }
        else
        {
            slot.zeros(34);
        }
        for (std::size_t k = 0; k < 34; ++k)
            out.data.at(pos + k) = slot.data[k];
    };

    std::size_t previous_block_next = 12;   // The header's table offset field.
    if (version == 5)
        write_data(0, slots.size());
    for (std::size_t first = 0; first < slots.size() || first == 0; first += slots_per_block)
    {
        const std::size_t last = std::min(slots.size(), first + slots_per_block);
        const std::size_t block = out.size();
        out.put_u64_at(previous_block_next, block);
        out.u32(static_cast<std::uint32_t>(last - first)).u64(0);
        previous_block_next = block + 4;
        const std::size_t first_slot_pos = out.size();
        out.zeros((last - first) * 34);
        if (version == 4)
            write_data(first, last);
        for (std::size_t i = first; i < last; ++i)
            write_slot(first_slot_pos + (i - first) * 34, i);
        if (slots.empty())
            break;
    }
    return out.data;
}

/// The value of an environment variable, empty when unset.
inline std::string env(const char* name)
{
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) != 0 || value == nullptr)
        return {};
    std::string result(value);
    std::free(value);
    return result;
#else
    const char* value = std::getenv(name);
    return (value != nullptr) ? std::string(value) : std::string();
#endif
}

/// The real-client directories of the gated tests, empty when unset (the tests are then skipped):
///  UOFILES_CC_DIR: a Classic Client with both multi.idx/multi.mul and MultiCollection.uop (2024 or later);
///  UOFILES_EC_DIR: an Enhanced Client; UOFILES_KR_DIR: the Kingdom Reborn client;
///  UOFILES_CODEC_CC_DIR: a Classic Client whose gumpartLegacyMUL.uop is stored with zlib+BWT (the 2026 one), and
///  UOFILES_CODEC_PLAIN_CC_DIR: an older Classic Client, whose gumpartLegacyMUL.uop is stored plain (the 2024 one);
///  UOFILES_CODEC_EC_DIR: an Enhanced Client whose Interface.uop and LocalizedStrings.uop use zlib+BWT (2026).
inline std::string client_file(const char* env_name, const char* file_name)
{
    const std::string dir = env(env_name);
    if (dir.empty())
        return {};
    return (std::filesystem::path(dir) / file_name).string();
}

} // namespace uofiles_test

#endif // UOFILES_TEST_FILES_H
