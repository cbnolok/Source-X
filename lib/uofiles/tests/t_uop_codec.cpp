#include "codec_vectors.h"
#include "test_files.h"
#include <doctest/doctest.h>
#include <algorithm>
#include <initializer_list>
#include <ostream>
#include <string>
#include <utility>
#include <uofiles/uop_codec.h>
#include <uofiles/uop_package.h>

// The expected payloads come from uocf (codec_vectors.h: its encoders made the encodings, its decoders checked them)
//  and from blocks coded here by hand. The real-file checks compare with uocf's digests of the same files, and with
//  the same gumps stored plain by an older client.

using uofiles_test::Bytes;
using uofiles_test::from_hex;
using uofiles_test::TempFile;
using uofiles_test::UopSlot;
using uofiles_test::zlib_compress;
using uofiles_test::zlib_inflate;

namespace
{

constexpr std::uint16_t kNone = 0;
constexpr std::uint16_t kZlib = 1;
constexpr std::uint16_t kMythic = 2;
constexpr std::uint16_t kZlibBwt = 3;

std::uint32_t size32(const std::vector<std::uint8_t>& bytes)
{
    return static_cast<std::uint32_t>(bytes.size());
}

// A move-to-front coded block made by hand: the 1024 bytes of the coded table of counts (zero but at the given
//  positions), then the coded bytes.
std::vector<std::uint8_t> coded_block(std::initializer_list<std::pair<std::size_t, std::uint8_t>> table,
                                      std::initializer_list<std::uint8_t> coded)
{
    std::vector<std::uint8_t> block(1024, 0);
    for (const auto& [pos, value] : table)
        block.at(pos) = value;
    block.insert(block.end(), coded.begin(), coded.end());
    return block;
}

// "A": the count of 0x41 is 1 (bytes 0x104..0x107 = 01 00 00 00). Move-to-front, from the list 0, 1, 2...: the 1 at
//  0x104 is index 1 (the list becomes 1, 0, 2...), the 0 at 0x105 is index 1 (back to 0, 1, 2...), the other zeros
//  index 0. One byte value, so its first coded byte puts 0x41 at the front of the decoder's symbols: index 0.
std::vector<std::uint8_t> block_a()
{
    return coded_block({{0x104, 1}, {0x105, 1}}, {0});
}

// "ABA": the counts of 0x41 and 0x42 are 2 and 1 (bytes 0x104 = 02, 0x108 = 01). Move-to-front: 0x104 is index 2
//  (list 2, 0, 1, 3...), 0x105 index 1 (0, 2, 1, 3...), 0x108 index 2 (1, 0, 2, 3...), 0x109 index 1 (0, 1, 2...).
//  The coded bytes, before move-to-front: 0 (0x41 to the front of the symbols), 1 (after the first 0x41, 0x42 moves
//  ahead of it), 1 (0x42's first byte, which puts it at index 1); after it: 0, 1, 0.
std::vector<std::uint8_t> block_aba()
{
    return coded_block({{0x104, 2}, {0x105, 1}, {0x108, 2}, {0x109, 1}}, {0, 1, 0});
}

std::vector<std::uint8_t> mythic_payload(std::uint32_t length, const std::vector<std::uint8_t>& block)
{
    Bytes b;
    b.u32(length ^ uofiles::kUopLengthKey).raw(block);
    return b.data;
}

// A zlib+BWT stage: u32 header, the coded block, padding (the clients' stages carry 15368 bytes there), and the last
//  byte, never decoded.
std::vector<std::uint8_t> bwt_stage(std::uint32_t header, const std::vector<std::uint8_t>& block,
                                    std::size_t padding = 0, std::uint8_t last = 0)
{
    Bytes b;
    b.u32(header).raw(block).zeros(padding).u8(last);
    return b.data;
}

std::vector<std::uint8_t> text(const char* chars)
{
    return Bytes().text(chars).data;
}

bool decode(std::uint16_t codec, const std::vector<std::uint8_t>& stored, std::uint32_t size,
            std::vector<std::uint8_t>& out, uofiles::Error& err)
{
    err.clear();
    return uofiles::decode_uop_payload(codec, stored, size, out, err);
}

std::uint64_t fnv1a64(const std::uint8_t* data, std::size_t size)
{
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (std::size_t i = 0; i < size; ++i)
    {
        h ^= data[i];
        h *= 0x100000001b3ull;
    }
    return h;
}

} // namespace

TEST_CASE("uofiles: uocf's Mythic and zlib+BWT vectors")
{
    std::vector<std::uint8_t> out;
    std::vector<std::uint8_t> stage;
    uofiles::Error err;
    for (const auto& sample : uofiles_test::uocf_vectors::all)
    {
        CAPTURE(sample.name);
        const std::vector<std::uint8_t> plain = from_hex(sample.plain);
        const std::vector<std::uint8_t> mythic = from_hex(sample.mythic);
        const std::vector<std::uint8_t> bwt = from_hex(sample.zlib_bwt);
        const std::vector<std::uint8_t> bwt_stage_bytes = zlib_inflate(bwt);

        // Mythic, as uocf writes it (the coded block as stored), and inside a zlib stream; the size field is not used.
        REQUIRE_MESSAGE(decode(kMythic, mythic, size32(plain), out, err), err.message);
        CHECK(out == plain);
        REQUIRE_MESSAGE(decode(kMythic, mythic, 0xDEADu, out, err), err.message);
        CHECK(out == plain);
        REQUIRE_MESSAGE(decode(kMythic, zlib_compress(mythic), size32(plain), out, err), err.message);
        CHECK(out == plain);

        // zlib+BWT with uocf's size field (the payload length) and the clients' (the stage length); the stage stored
        //  without the zlib layer; a stage buffer kept between calls.
        REQUIRE_MESSAGE(decode(kZlibBwt, bwt, size32(plain), out, err), err.message);
        CHECK(out == plain);
        REQUIRE_MESSAGE(decode(kZlibBwt, bwt, size32(bwt_stage_bytes), out, err), err.message);
        CHECK(out == plain);
        REQUIRE_MESSAGE(decode(kZlibBwt, bwt_stage_bytes, size32(plain), out, err), err.message);
        CHECK(out == plain);
        REQUIRE(uofiles::decode_uop_payload(kZlibBwt, bwt, size32(plain), out, err, &stage));
        CHECK(out == plain);
        CHECK(stage.size() == bwt_stage_bytes.size());

        // Any other size field.
        CHECK_FALSE(decode(kZlibBwt, bwt, size32(plain) + 1, out, err));
        CHECK(err.code == uofiles::Errc::bad_format);
    }
}

TEST_CASE("uofiles: coded blocks made by hand")
{
    std::vector<std::uint8_t> out;
    uofiles::Error err;

    SUBCASE("Mythic")
    {
        REQUIRE_MESSAGE(decode(kMythic, mythic_payload(1, block_a()), 1, out, err), err.message);
        CHECK(out == text("A"));
        REQUIRE_MESSAGE(decode(kMythic, mythic_payload(3, block_aba()), 3, out, err), err.message);
        CHECK(out == text("ABA"));
        REQUIRE_MESSAGE(decode(kMythic, zlib_compress(mythic_payload(3, block_aba())), 3, out, err), err.message);
        CHECK(out == text("ABA"));

        // The header declares another length.
        CHECK_FALSE(decode(kMythic, mythic_payload(2, block_aba()), 3, out, err));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK(err.message.find("declares 2") != std::string::npos);
    }
    SUBCASE("zlib+BWT")
    {
        // The stage as uocf writes it: header 0, nothing between the coded bytes and the last byte.
        REQUIRE_MESSAGE(decode(kZlibBwt, zlib_compress(bwt_stage(0, block_aba())), 3, out, err), err.message);
        CHECK(out == text("ABA"));
        // As the clients write it: the header is the length ^ key, padding, and the size field is the stage length.
        const std::vector<std::uint8_t> client_stage = bwt_stage(3 ^ uofiles::kUopLengthKey, block_aba(), 200, 0x77);
        REQUIRE_MESSAGE(decode(kZlibBwt, zlib_compress(client_stage), size32(client_stage), out, err), err.message);
        CHECK(out == text("ABA"));
        REQUIRE_MESSAGE(decode(kZlibBwt, zlib_compress(client_stage), 3, out, err), err.message);
        CHECK(out == text("ABA"));
        // The stage without zlib.
        REQUIRE_MESSAGE(decode(kZlibBwt, client_stage, size32(client_stage), out, err), err.message);
        CHECK(out == text("ABA"));
        REQUIRE_MESSAGE(decode(kZlibBwt, bwt_stage(0, block_a()), 1, out, err), err.message);
        CHECK(out == text("A"));

        // A header that declares another length; a size field that is neither length.
        CHECK_FALSE(decode(kZlibBwt, zlib_compress(bwt_stage(4 ^ uofiles::kUopLengthKey, block_aba())), 3, out, err));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK(err.message.find("declares 4") != std::string::npos);
        CHECK_FALSE(decode(kZlibBwt, zlib_compress(client_stage), size32(client_stage) - 1, out, err));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK(err.message.find("the entry's size is") != std::string::npos);
    }
    SUBCASE("no bytes")
    {
        // All counts zero: an empty payload.
        REQUIRE_MESSAGE(decode(kMythic, mythic_payload(0, coded_block({}, {})), 0, out, err), err.message);
        CHECK(out.empty());
        REQUIRE_MESSAGE(decode(kZlibBwt, zlib_compress(bwt_stage(0, coded_block({}, {}))), 0, out, err), err.message);
        CHECK(out.empty());
    }
}

TEST_CASE("uofiles: malformed Mythic and zlib+BWT payloads")
{
    std::vector<std::uint8_t> out;
    uofiles::Error err;

    // The count of byte 0 is -1: move-to-front, 0xFF at 0 is byte 0xFF (list 0xFF, 0, 1...), the next three zeros
    //  are 0xFF too, then index 1 is byte 0 (list 0, 0xFF, 1...).
    const std::vector<std::uint8_t> negative = coded_block({{0, 0xFF}, {4, 1}}, {0, 0, 0});
    // The count of 0x41 is 5 (as block_a, with 05 at 0x104), but one coded byte follows the table.
    const std::vector<std::uint8_t> beyond = coded_block({{0x104, 5}, {0x105, 1}}, {0});
    // The table of counts cut short.
    const std::vector<std::uint8_t> short_table(1000, 0);

    struct Case
    {
        const char* name;
        std::vector<std::uint8_t> block;
        const char* message;
    };
    const Case cases[] = {
        {"negative count", negative, "is negative"},
        {"counts beyond the coded bytes", beyond, "add up to 5 bytes"},
        {"short table", short_table, "table of counts"},
    };
    for (const Case& c : cases)
    {
        CAPTURE(c.name);
        CHECK_FALSE(decode(kMythic, mythic_payload(1, c.block), 1, out, err));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK(err.message.find(c.message) != std::string::npos);
        CHECK_FALSE(decode(kMythic, zlib_compress(mythic_payload(1, c.block)), 1, out, err));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK(err.message.find("as a zlib stream") != std::string::npos);
        CHECK(err.message.find(c.message) != std::string::npos);
        CHECK_FALSE(decode(kZlibBwt, zlib_compress(bwt_stage(0, c.block)), 1, out, err));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK(err.message.find(c.message) != std::string::npos);
    }

    SUBCASE("too short for a header")
    {
        CHECK_FALSE(decode(kMythic, {1, 2, 3}, 0, out, err));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK_FALSE(decode(kZlibBwt, {1, 2, 3, 4}, 0, out, err));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK_FALSE(decode(kZlibBwt, {}, 0, out, err));
        CHECK_FALSE(decode(kMythic, {}, 0, out, err));
    }
    SUBCASE("a zlib stream cut short")
    {
        std::vector<std::uint8_t> packed = zlib_compress(bwt_stage(0, block_aba(), 3000));
        packed.resize(packed.size() / 2);
        CHECK_FALSE(decode(kZlibBwt, packed, 3, out, err));
        CHECK(err.message.find("as a zlib stream, the zlib stream is truncated") != std::string::npos);
        CHECK(err.message.find("as stored, ") != std::string::npos);
    }
    SUBCASE("an unknown codec")
    {
        CHECK_FALSE(decode(4, text("xyz"), 3, out, err));
        CHECK(err.code == uofiles::Errc::unsupported);
        CHECK(uofiles::uop_compression_name(4) == nullptr);
        CHECK(std::string(uofiles::uop_compression_name(kNone)) == "none");
        CHECK(std::string(uofiles::uop_compression_name(kZlib)) == "zlib");
        CHECK(std::string(uofiles::uop_compression_name(kMythic)) == "Mythic");
        CHECK(std::string(uofiles::uop_compression_name(kZlibBwt)) == "zlib+BWT");
    }
}

TEST_CASE("uofiles: UopPackage reads Mythic and zlib+BWT entries")
{
    namespace v = uofiles_test::uocf_vectors;
    const std::vector<std::uint8_t> records = from_hex(v::records_plain);
    const std::vector<std::uint8_t> blocks = from_hex(v::map_blocks_plain);
    const std::vector<std::uint8_t> bwt_blocks = from_hex(v::map_blocks_zlib_bwt);

    std::vector<UopSlot> slots(3);
    slots[0].hash = 0x10;
    slots[0].stored = from_hex(v::records_mythic);
    slots[0].size = size32(records);
    slots[0].compression = kMythic;
    slots[1].hash = 0x20;
    slots[1].stored = bwt_blocks;
    slots[1].size = size32(blocks);
    slots[1].compression = kZlibBwt;
    slots[2].hash = 0x30;                                   // The clients' size field.
    slots[2].stored = bwt_blocks;
    slots[2].size = size32(zlib_inflate(bwt_blocks));
    slots[2].compression = kZlibBwt;
    UopSlot broken = slots[1];
    broken.hash = 0x40;
    broken.size += 7;
    slots.push_back(broken);

    for (std::uint32_t version : {4u, 5u})
    {
        CAPTURE(version);
        TempFile file(uofiles_test::make_uop(version, slots, 2), ".uop");
        uofiles::UopPackage package;
        uofiles::Error err;
        REQUIRE_MESSAGE(package.open(file.path(), err), err.message);
        std::vector<std::uint8_t> out;
        uofiles::UopReadBuffers scratch;
        REQUIRE_MESSAGE(package.read(*package.find(0x10), out, err, &scratch), err.message);
        CHECK(out == records);
        REQUIRE_MESSAGE(package.read(*package.find(0x20), out, err, &scratch), err.message);
        CHECK(out == blocks);
        REQUIRE_MESSAGE(package.read(*package.find(0x30), out, err), err.message);
        CHECK(out == blocks);
        CHECK_FALSE(package.read(*package.find(0x40), out, err, &scratch));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK(err.message.find("(zlib+BWT)") != std::string::npos);
        CHECK(err.message.find(file.path()) != std::string::npos);
    }
}

namespace
{

// What uocf's tool (tests/tools/uocf_vectors, `digests`) printed for the client files: the entries stored with codec 2
//  or 3, their stored and decoded bytes, and the FNV-1a 64 of the (hash, FNV-1a 64 of the decoded payload) pairs, in
//  hash order, each u64 little-endian.
struct Digest
{
    const char* file;
    std::size_t entries;
    std::uint64_t stored_bytes;
    std::uint64_t decoded_bytes;
    std::uint64_t combined;
};

struct Decoded
{
    std::size_t entries = 0;
    std::uint64_t stored_bytes = 0;
    std::uint64_t decoded_bytes = 0;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> by_hash;   // hash, FNV-1a 64 of the payload

    std::uint64_t combined() const
    {
        std::vector<std::pair<std::uint64_t, std::uint64_t>> sorted = by_hash;
        std::sort(sorted.begin(), sorted.end());
        Bytes pairs;
        for (const auto& [h, f] : sorted)
            pairs.u64(h).u64(f);
        return fnv1a64(pairs.data.data(), pairs.data.size());
    }
};

// Decodes every Mythic and zlib+BWT entry of the package.
Decoded decode_all(const uofiles::UopPackage& package)
{
    Decoded result;
    std::vector<std::uint8_t> out;
    uofiles::UopReadBuffers scratch;
    uofiles::Error err;
    for (const uofiles::UopEntry& entry : package.entries())
    {
        if (entry.compression != kMythic && entry.compression != kZlibBwt)
            continue;
        if (!package.read(entry, out, err, &scratch))
        {
            FAIL_CHECK(err.message);
            continue;
        }
        ++result.entries;
        result.stored_bytes += entry.stored_size;
        result.decoded_bytes += out.size();
        result.by_hash.emplace_back(entry.hash, fnv1a64(out.data(), out.size()));
    }
    return result;
}

void check_against_uocf(const std::string& dir_env, const Digest& digest)
{
    const std::string path = uofiles_test::client_file(dir_env.c_str(), digest.file);
    if (path.empty())
        return;
    CAPTURE(path);
    uofiles::UopPackage package;
    uofiles::Error err;
    REQUIRE_MESSAGE(package.open(path, err), err.message);
    const Decoded decoded = decode_all(package);
    CHECK(decoded.entries > 0);
    if (decoded.entries != digest.entries || decoded.stored_bytes != digest.stored_bytes)
    {
        MESSAGE("not the version of the file uocf digested (" << decoded.entries << " entries, " << decoded.stored_bytes
                << " bytes stored): only checked that every entry decodes");
        return;
    }
    CHECK(decoded.decoded_bytes == digest.decoded_bytes);
    CHECK(decoded.combined() == digest.combined);
}

} // namespace

TEST_CASE("uofiles: real zlib+BWT packages against uocf")
{
    // The 2026 Classic Client; uocf took about 34 s in release for the three files.
    check_against_uocf("UOFILES_CODEC_CC_DIR",
                       {"gumpartLegacyMUL.uop", 5556, 80262233u, 174676184u, 0x848cef3602ea599bull});
    // The 2026 Enhanced Client.
    check_against_uocf("UOFILES_CODEC_EC_DIR",
                       {"LocalizedStrings.uop", 8, 12483835u, 19577476u, 0x05f04c2839d46c12ull});
    check_against_uocf("UOFILES_CODEC_EC_DIR",
                       {"Interface.uop", 5580, 163335494u, 696944779u, 0xe2e8a4b1579ba8e7ull});
}

TEST_CASE("uofiles: real zlib+BWT gumps against the same gumps stored plain")
{
    // An oracle that is not uocf: the gumps the 2024 Classic Client stores plain, by the same name, are mostly the
    //  same as the 2026 client's (4443 of the 4456 they share, for the two clients this was written with).
    const std::string coded_path = uofiles_test::client_file("UOFILES_CODEC_CC_DIR", "gumpartLegacyMUL.uop");
    const std::string plain_path = uofiles_test::client_file("UOFILES_CODEC_PLAIN_CC_DIR", "gumpartLegacyMUL.uop");
    if (coded_path.empty() || plain_path.empty())
        return;
    uofiles::UopPackage coded;
    uofiles::UopPackage plain;
    uofiles::Error err;
    REQUIRE_MESSAGE(coded.open(coded_path, err), err.message);
    REQUIRE_MESSAGE(plain.open(plain_path, err), err.message);

    std::size_t same = 0;
    std::size_t differ = 0;
    std::vector<std::uint8_t> coded_out;
    std::vector<std::uint8_t> plain_out;
    uofiles::UopReadBuffers scratch;
    for (const uofiles::UopEntry& entry : coded.entries())
    {
        const uofiles::UopEntry* other = plain.find(entry.hash);
        if (entry.compression != kZlibBwt || other == nullptr || other->compression != kNone)
            continue;
        REQUIRE_MESSAGE(coded.read(entry, coded_out, err, &scratch), err.message);
        REQUIRE_MESSAGE(plain.read(*other, plain_out, err), err.message);
        ++((coded_out == plain_out) ? same : differ);
    }
    MESSAGE(same << " gumps identical, " << differ << " different");
    REQUIRE(same + differ > 0);
    CHECK(same * 100 >= (same + differ) * 99);
}
