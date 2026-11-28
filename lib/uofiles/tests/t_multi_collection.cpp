#include "codec_vectors.h"
#include "test_files.h"
#include <doctest/doctest.h>
#include <ostream>
#include <string>
#include <uofiles/multi.h>

// The entries are laid out from the references of MultiCollection.uop: UODynamapper's uocf
//  (classic/multis/multi_collection.rs) and the 2024 Classic Client file, whose parts match its multi.mul records
//  (not_drawn 0 <-> flags 1, flag2 <-> the second dword). The hashes are the ones in that file's entry table.

using uofiles::MultiCollectionDialect;
using uofiles::MultiComponent;
using uofiles::MultiStringRef;
using uofiles::ReadStatus;
using uofiles_test::Bytes;
using uofiles_test::TempFile;
using uofiles_test::UopSlot;

namespace
{

constexpr std::uint64_t kHash0 = 0x665FF35AC79D382Bull;         // build/multicollection/000000.bin
constexpr std::uint64_t kHash1 = 0xC0F9572E70EE2C15ull;         // build/multicollection/000001.bin
constexpr std::uint64_t kHash7 = 0x934E3B8FAAACA546ull;         // build/multicollection/000007.bin
constexpr std::uint64_t kHash126 = 0xCA56456DE56F3D20ull;       // build/multicollection/000126.bin
constexpr std::uint64_t kHashHousing = 0x126D1E99DDEDEE0Aull;   // build/multicollection/housing.bin

struct Part
{
    std::uint16_t tile;
    std::int16_t x, y, z;
    std::uint8_t not_drawn, flag2;
    std::vector<std::uint32_t> strings;
};

// An entry: u32 id, u32 part count, then the parts (flag2 left out for Kingdom Reborn).
Bytes entry(std::uint32_t id, const std::vector<Part>& parts, bool kr = false)
{
    Bytes b;
    b.u32(id).u32(static_cast<std::uint32_t>(parts.size()));
    for (const Part& p : parts)
    {
        b.u16(p.tile).i16(p.x).i16(p.y).i16(p.z).u8(p.not_drawn);
        if (!kr)
            b.u8(p.flag2);
        b.u32(static_cast<std::uint32_t>(p.strings.size()));
        for (std::uint32_t s : p.strings)
            b.u32(s);
    }
    return b;
}

const std::vector<Part> kParts = {
    {0x0064, 0, 0, 0, 0, 0, {}},
    {0x3FFF, -5, 7, -20, 1, 1, {0x00100001u, 0x00100002u}},
    {0x0001, 32767, -32768, 127, 2, 0, {}},
    {0x0410, 1, 1, 1, 0, 1, {0xDEADBEEFu}},
};

void check_component(const MultiComponent& c, unsigned tile, int x, int y, int z, std::uint32_t flags, std::uint32_t flags2)
{
    CHECK(c.tile == tile);
    CHECK(c.x == x);
    CHECK(c.y == y);
    CHECK(c.z == z);
    CHECK(c.flags == flags);
    CHECK(c.flags2 == flags2);
}

void check_kparts(const std::vector<MultiComponent>& out, bool kr)
{
    REQUIRE(out.size() == 4);
    check_component(out[0], 0x0064, 0, 0, 0, 1, 0);
    check_component(out[1], 0x3FFF, -5, 7, -20, 0, kr ? 0 : 1);
    check_component(out[2], 0x0001, 32767, -32768, 127, 0, 0);   // any nonzero not_drawn
    check_component(out[3], 0x0410, 1, 1, 1, 1, kr ? 0 : 1);
}

UopSlot slot_of(std::uint64_t hash, const std::vector<std::uint8_t>& plain, bool zlib)
{
    UopSlot slot;
    slot.hash = hash;
    slot.stored = zlib ? uofiles_test::zlib_compress(plain) : plain;
    slot.size = static_cast<std::uint32_t>(plain.size());
    slot.compression = zlib ? 1 : 0;
    return slot;
}

} // namespace

TEST_CASE("uofiles: MultiCollection entry names")
{
    CHECK(uofiles::multi_collection_entry_name(0) == "build/multicollection/000000.bin");
    CHECK(uofiles::multi_collection_entry_name(126) == "build/multicollection/000126.bin");
    CHECK(uofiles::multi_collection_entry_name(8490) == "build/multicollection/008490.bin");
    CHECK(uofiles::multi_collection_entry_name(1234567) == "build/multicollection/1234567.bin");
    CHECK(uofiles::multi_collection_entry_hash(0) == kHash0);
    CHECK(uofiles::multi_collection_entry_hash(1) == kHash1);
    CHECK(uofiles::multi_collection_entry_hash(7) == kHash7);
    CHECK(uofiles::multi_collection_entry_hash(126) == kHash126);
}

TEST_CASE("uofiles: MultiCollection entries")
{
    std::vector<MultiComponent> out;
    std::vector<MultiStringRef> strings;
    std::uint32_t stored_id = 0;
    uofiles::Error err;

    SUBCASE("standard parts")
    {
        const Bytes bytes = entry(126, kParts);
        REQUIRE(bytes.size() == 8 + 4 * 14 + 3 * 4);
        REQUIRE_MESSAGE(uofiles::decode_multi_collection(bytes.data, MultiCollectionDialect::standard, out, err,
                                                         &stored_id, &strings), err.message);
        check_kparts(out, false);
        CHECK(stored_id == 126);
        REQUIRE(strings.size() == 3);
        CHECK(strings[0].component == 1);
        CHECK(strings[0].string_id == 0x00100001u);
        CHECK(strings[1].component == 1);
        CHECK(strings[1].string_id == 0x00100002u);
        CHECK(strings[2].component == 3);
        CHECK(strings[2].string_id == 0xDEADBEEFu);
    }
    SUBCASE("Kingdom Reborn parts")
    {
        const Bytes bytes = entry(5, kParts, true);
        REQUIRE(bytes.size() == 8 + 4 * 13 + 3 * 4);
        REQUIRE_MESSAGE(uofiles::decode_multi_collection(bytes.data, MultiCollectionDialect::kingdom_reborn, out,
                                                         err, &stored_id), err.message);
        check_kparts(out, true);
        CHECK(stored_id == 5);
        // Read with the wrong dialect, the bytes do not end after the last part.
        CHECK_FALSE(uofiles::decode_multi_collection(bytes.data, MultiCollectionDialect::standard, out, err));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK(out.empty());
    }
    SUBCASE("no parts")
    {
        REQUIRE(uofiles::decode_multi_collection(entry(9, {}).data, MultiCollectionDialect::standard, out, err,
                                                 &stored_id, &strings));
        CHECK(out.empty());
        CHECK(strings.empty());
        CHECK(stored_id == 9);
    }
    SUBCASE("the stored id is returned, not checked")
    {
        REQUIRE(uofiles::decode_multi_collection(entry(77, {kParts[0]}).data, MultiCollectionDialect::standard, out,
                                                 err, &stored_id));
        CHECK(stored_id == 77);
        CHECK(out.size() == 1);
    }
}

TEST_CASE("uofiles: malformed MultiCollection entries")
{
    std::vector<MultiComponent> out(3);
    uofiles::Error err;
    const auto fails = [&](const std::vector<std::uint8_t>& bytes) {
        out.assign(3, MultiComponent{});
        err.clear();
        const bool decoded = uofiles::decode_multi_collection(bytes, MultiCollectionDialect::standard, out, err);
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK(out.empty());
        return !decoded;
    };

    CHECK(fails({}));
    CHECK(fails(Bytes().u32(1).u8(0).u8(0).u8(0).data));                    // 7 bytes: no part count

    Bytes truncated_part = entry(1, {kParts[0], kParts[0]});
    truncated_part.data.resize(truncated_part.size() - 1);
    CHECK(fails(truncated_part.data));

    Bytes truncated_strings = entry(1, {kParts[1]});
    truncated_strings.data.resize(truncated_strings.size() - 4);
    CHECK(fails(truncated_strings.data));

    Bytes huge_count = Bytes().u32(1).u32(0xFFFFFFFFu);                     // no allocation for the count
    huge_count.raw(entry(0, {kParts[0]}).data);
    CHECK(fails(huge_count.data));

    Bytes huge_strings = Bytes().u32(1).u32(1).u16(1).i16(0).i16(0).i16(0).u8(0).u8(0).u32(0xFFFFFFFFu);
    CHECK(fails(huge_strings.data));

    Bytes trailing = entry(1, {kParts[0]});
    trailing.u8(0);
    CHECK(fails(trailing.data));

    Bytes fewer_parts = entry(1, {kParts[0], kParts[0]});
    fewer_parts.put_u32_at(4, 1);                                           // count 1, two parts of bytes
    CHECK(fails(fewer_parts.data));
}

TEST_CASE("uofiles: MultiCollectionFile")
{
    const std::vector<std::uint8_t> housing = Bytes().u32(7).u32(1).u32(0x13).zeros(64).data;
    Bytes bad = entry(7, {kParts[0]});
    bad.u8(0xFF);
    std::vector<UopSlot> slots = {
        slot_of(kHash126, entry(126, kParts).data, true),
        slot_of(kHash0, entry(0, {kParts[0]}).data, false),
        slot_of(kHashHousing, housing, true),
        slot_of(kHash7, bad.data, true),
    };
    slots.push_back(slot_of(kHash1, entry(1, {kParts[3], kParts[2]}).data, true));
    TempFile file(uofiles_test::make_uop(5, slots, 3));

    uofiles::MultiCollectionFile collection;
    uofiles::Error err;
    REQUIRE_MESSAGE(collection.open(file.path(), err), err.message);
    CHECK(collection.is_open());
    CHECK(collection.dialect() == MultiCollectionDialect::standard);
    CHECK(collection.package().entries().size() == 5);
    CHECK(collection.has(0));
    CHECK(collection.has(1));
    CHECK(collection.has(7));
    CHECK(collection.has(126));
    CHECK_FALSE(collection.has(2));
    CHECK_FALSE(collection.has(127));

    std::vector<MultiComponent> out;
    std::vector<MultiStringRef> strings;
    uofiles::ReadScratch scratch;
    REQUIRE(collection.read(126, out, err, &scratch, &strings) == ReadStatus::found);
    check_kparts(out, false);
    CHECK(strings.size() == 3);
    REQUIRE(collection.read(0, out, err, &scratch) == ReadStatus::found);
    REQUIRE(out.size() == 1);
    check_component(out[0], 0x0064, 0, 0, 0, 1, 0);
    REQUIRE(collection.read(1, out, err) == ReadStatus::found);
    REQUIRE(out.size() == 2);
    check_component(out[0], 0x0410, 1, 1, 1, 1, 1);
    check_component(out[1], 0x0001, 32767, -32768, 127, 0, 0);

    CHECK(collection.read(2, out, err, &scratch) == ReadStatus::missing);
    CHECK(out.empty());

    err.clear();
    CHECK(collection.read(7, out, err, &scratch, &strings) == ReadStatus::failed);
    CHECK(err.code == uofiles::Errc::bad_format);
    CHECK(err.message.find("multi 7") != std::string::npos);
    CHECK(out.empty());
    CHECK(strings.empty());

    std::vector<std::uint8_t> housing_read;
    REQUIRE(collection.read_housing(housing_read, err) == ReadStatus::found);
    CHECK(housing_read == housing);

    // A package without housing.bin.
    TempFile no_housing(uofiles_test::make_uop(4, {slot_of(kHash0, entry(0, {}).data, false)}, 10));
    REQUIRE(collection.open(no_housing.path(), err, MultiCollectionDialect::kingdom_reborn));
    CHECK(collection.dialect() == MultiCollectionDialect::kingdom_reborn);
    CHECK(collection.read_housing(housing_read, err) == ReadStatus::missing);
    CHECK(housing_read.empty());
    REQUIRE(collection.read(0, out, err) == ReadStatus::found);
    CHECK(out.empty());

    collection.close();
    CHECK_FALSE(collection.is_open());
    CHECK_FALSE(collection.has(0));
    CHECK(collection.read(0, out, err) == ReadStatus::missing);
}

TEST_CASE("uofiles: MultiFiles reads multi.mul and MultiCollection.uop")
{
    // multi.mul (16-byte records): multi 0 and 1; multi 3 runs past the end of the file.
    Bytes mul;
    mul.u16(0x0A00).i16(0).i16(0).i16(0).u32(1).u32(0);
    mul.u16(0x0A01).i16(0).i16(0).i16(0).u32(1).u32(0);
    mul.u16(0x0A02).i16(0).i16(0).i16(0).u32(1).u32(0);
    Bytes idx;
    idx.u32(0).u32(16).u32(0);
    idx.u32(16).u32(32).u32(0);
    idx.u32(0xFFFFFFFFu).u32(0).u32(0);
    idx.u32(32).u32(64).u32(0);
    TempFile idx_file(idx.data, ".idx");
    TempFile mul_file(mul.data, ".mul");
    // MultiCollection.uop: multi 1 and 7, and a malformed multi 0 (never read: multi.mul has it first).
    Bytes bad = entry(0, {kParts[0]});
    bad.u8(0);
    TempFile uop_file(uofiles_test::make_uop(5, {slot_of(kHash1, entry(1, {kParts[0]}).data, true),
                                                 slot_of(kHash7, entry(7, {kParts[1], kParts[2]}).data, true),
                                                 slot_of(kHash0, bad.data, false)},
                                             8));

    uofiles::MultiFiles files;
    uofiles::Error err;
    CHECK_FALSE(files.is_open());
    REQUIRE_MESSAGE(files.mul().open(idx_file.path(), mul_file.path(), uofiles::MulMultiLayout::automatic, err),
                    err.message);
    REQUIRE_MESSAGE(files.multi_collection().open(uop_file.path(), err), err.message);
    CHECK(files.is_open());
    CHECK(files.priority() == uofiles::MultiPriority::mul_first);

    std::vector<MultiComponent> out;
    uofiles::ReadScratch scratch;
    uofiles::MultiSource source = uofiles::MultiSource::none;

    CHECK(files.source_of(0) == uofiles::MultiSource::mul);
    CHECK(files.source_of(1) == uofiles::MultiSource::mul);
    CHECK(files.source_of(2) == uofiles::MultiSource::none);
    CHECK(files.source_of(7) == uofiles::MultiSource::multi_collection);
    CHECK(files.source_of(100) == uofiles::MultiSource::none);

    REQUIRE(files.read(1, out, err, &scratch, &source) == ReadStatus::found);
    CHECK(source == uofiles::MultiSource::mul);
    REQUIRE(out.size() == 2);
    CHECK(out[0].tile == 0x0A01);
    REQUIRE(files.read(7, out, err, &scratch, &source) == ReadStatus::found);
    CHECK(source == uofiles::MultiSource::multi_collection);
    CHECK(out.size() == 2);
    CHECK(files.read(2, out, err, &scratch, &source) == ReadStatus::missing);
    CHECK(source == uofiles::MultiSource::none);
    // A failure of the first source is not covered by the other one.
    err.clear();
    CHECK(files.read(3, out, err, &scratch, &source) == ReadStatus::failed);
    CHECK(source == uofiles::MultiSource::mul);
    CHECK(err.code == uofiles::Errc::read_failed);

    files.set_priority(uofiles::MultiPriority::multi_collection_first);
    CHECK(files.source_of(0) == uofiles::MultiSource::multi_collection);
    CHECK(files.source_of(1) == uofiles::MultiSource::multi_collection);
    CHECK(files.source_of(3) == uofiles::MultiSource::mul);
    REQUIRE(files.read(1, out, err, &scratch, &source) == ReadStatus::found);
    CHECK(source == uofiles::MultiSource::multi_collection);
    REQUIRE(out.size() == 1);
    CHECK(out[0].tile == 0x0064);
    err.clear();
    CHECK(files.read(0, out, err, &scratch, &source) == ReadStatus::failed);
    CHECK(source == uofiles::MultiSource::multi_collection);
    CHECK(err.code == uofiles::Errc::bad_format);

    // Only one source open.
    files.mul().close();
    CHECK(files.is_open());
    CHECK(files.source_of(3) == uofiles::MultiSource::none);
    files.set_priority(uofiles::MultiPriority::mul_first);
    CHECK(files.source_of(1) == uofiles::MultiSource::multi_collection);
    files.close();
    CHECK_FALSE(files.is_open());
    CHECK(files.read(1, out, err, &scratch, &source) == ReadStatus::missing);
}

TEST_CASE("uofiles: MultiCollection entries stored with the Mythic and zlib+BWT codecs")
{
    // uocf's encodings of entry 126 with kParts (codec_vectors.h).
    namespace v = uofiles_test::uocf_vectors;
    const std::vector<std::uint8_t> plain = uofiles_test::from_hex(v::multi_entry_plain);
    REQUIRE(plain == entry(126, kParts).data);
    const std::vector<std::uint8_t> bwt = uofiles_test::from_hex(v::multi_entry_zlib_bwt);

    std::vector<UopSlot> slots(3);
    slots[0].hash = kHash126;
    slots[0].stored = uofiles_test::from_hex(v::multi_entry_mythic);
    slots[0].size = static_cast<std::uint32_t>(plain.size());
    slots[0].compression = 2;
    slots[1].hash = kHash1;                                         // uocf's size field: the payload length.
    slots[1].stored = bwt;
    slots[1].size = static_cast<std::uint32_t>(plain.size());
    slots[1].compression = 3;
    slots[2].hash = kHash7;                                         // The clients': the length of the stage.
    slots[2].stored = bwt;
    slots[2].size = static_cast<std::uint32_t>(uofiles_test::zlib_inflate(bwt).size());
    slots[2].compression = 3;
    TempFile file(uofiles_test::make_uop(4, slots, 10));

    uofiles::MultiCollectionFile collection;
    uofiles::Error err;
    REQUIRE_MESSAGE(collection.open(file.path(), err), err.message);
    std::vector<MultiComponent> out;
    uofiles::ReadScratch scratch;
    for (std::uint32_t id : {126u, 1u, 7u})
    {
        CAPTURE(id);
        REQUIRE_MESSAGE(collection.read(id, out, err, &scratch) == ReadStatus::found, err.message);
        check_kparts(out, false);
    }
}
