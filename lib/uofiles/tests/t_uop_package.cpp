#include "test_files.h"
#include <doctest/doctest.h>
#include <ostream>
#include <string>
#include <uofiles/uop_package.h>

#if defined(UOFILES_ZLIB_SUBDIR_HEADER)
#   include <zlib/zlib.h>
#else
#   include <zlib.h>
#endif

using uofiles_test::Bytes;
using uofiles_test::TempFile;
using uofiles_test::UopSlot;

namespace
{

constexpr std::uint64_t kHash0 = 0x665FF35AC79D382Bull;     // build/multicollection/000000.bin
constexpr std::uint64_t kHash1 = 0xC0F9572E70EE2C15ull;     // build/multicollection/000001.bin
constexpr std::uint64_t kHash126 = 0xCA56456DE56F3D20ull;   // build/multicollection/000126.bin

std::vector<std::uint8_t> bytes_of(const char* text)
{
    return Bytes().text(text).data;
}

std::vector<std::uint8_t> zlib_compress(const std::vector<std::uint8_t>& plain)
{
    uLongf packed_size = compressBound(static_cast<uLong>(plain.size()));
    std::vector<std::uint8_t> packed(packed_size);
    const int result = compress(packed.data(), &packed_size, plain.data(), static_cast<uLong>(plain.size()));
    REQUIRE(result == Z_OK);
    packed.resize(packed_size);
    return packed;
}

UopSlot plain_slot(std::uint64_t hash, const char* text)
{
    UopSlot slot;
    slot.hash = hash;
    slot.stored = bytes_of(text);
    slot.size = static_cast<std::uint32_t>(slot.stored.size());
    return slot;
}

UopSlot empty_slot()
{
    UopSlot slot;
    slot.empty = true;
    return slot;
}

} // namespace

TEST_CASE("uofiles: a version 4 package laid out byte by byte")
{
    // 0: header (40 bytes); 40: table block (12 + 34 bytes); 86: data block header (12 bytes); 98: payload "hello".
    Bytes file;
    file.text("MYP").u8(0).u32(4).u32(0xFD23EC43u).u64(40).u32(100).u32(1).zeros(12);
    REQUIRE(file.size() == 40);
    file.u32(1).u64(0);                                                   // one slot, no next block
    file.u64(86).u32(12).u32(5).u32(5).u64(kHash126).u32(0xCAFEBABEu).u16(0);
    REQUIRE(file.size() == 86);
    file.zeros(12).text("hello");
    TempFile temp(file.data, ".uop");

    uofiles::UopPackage package;
    uofiles::Error err;
    REQUIRE_MESSAGE(package.open(temp.path(), err), err.message);
    CHECK(package.version() == 4);
    CHECK(package.declared_entry_count() == 1);
    REQUIRE(package.entries().size() == 1);

    const uofiles::UopEntry& entry = package.entries()[0];
    CHECK(entry.hash == kHash126);
    CHECK(entry.header_offset == 86);
    CHECK(entry.header_size == 12);
    CHECK(entry.payload_offset() == 98);
    CHECK(entry.stored_size == 5);
    CHECK(entry.size == 5);
    CHECK(entry.data_hash == 0xCAFEBABEu);
    CHECK(entry.compression == 0);
    CHECK(entry.slot == 0);

    CHECK(package.find("build/multicollection/000126.bin") == &entry);
    CHECK(package.find(kHash126) == &entry);
    CHECK(package.find("build/multicollection/000001.bin") == nullptr);

    std::vector<std::uint8_t> payload;
    REQUIRE_MESSAGE(package.read(entry, payload, err), err.message);
    CHECK(payload == bytes_of("hello"));

    package.close();
    CHECK_FALSE(package.is_open());
    CHECK(package.entries().empty());
}

TEST_CASE("uofiles: a version 5 package with empty slots between used ones and a table after the payloads")
{
    // As the 2026 Classic Client map packages: the header counts the used slots, the table has empty slots in
    //  between, and the used slots continue after the first "count" ones.
    const std::vector<UopSlot> slots = {
        plain_slot(kHash0, "zero"), empty_slot(), empty_slot(), plain_slot(kHash1, "one"),
        empty_slot(), plain_slot(kHash126, "one hundred twenty-six"),
    };
    const std::vector<std::uint8_t> bytes = uofiles_test::make_uop(5, slots, 4);   // two blocks: 4 slots, 2 slots
    TempFile temp(bytes, ".uop");

    uofiles::UopPackage package;
    uofiles::Error err;
    REQUIRE_MESSAGE(package.open(temp.path(), err), err.message);
    CHECK(package.version() == 5);
    CHECK(package.declared_entry_count() == 3);
    REQUIRE(package.entries().size() == 3);

    const uofiles::UopEntry* e0 = package.find("build/multicollection/000000.bin");
    const uofiles::UopEntry* e1 = package.find("build/multicollection/000001.bin");
    const uofiles::UopEntry* e126 = package.find("build/multicollection/000126.bin");
    REQUIRE(e0 != nullptr);
    REQUIRE(e1 != nullptr);
    REQUIRE(e126 != nullptr);
    CHECK(e0->slot == 0);
    CHECK(e1->slot == 3);
    CHECK(e126->slot == 5);
    CHECK(e0->header_offset == 512);   // the first data block follows the 512-byte header

    std::vector<std::uint8_t> payload;
    REQUIRE(package.read(*e126, payload, err));
    CHECK(payload == bytes_of("one hundred twenty-six"));
    REQUIRE(package.read(*e0, payload, err));
    CHECK(payload == bytes_of("zero"));

    // The entries come sorted by hash.
    for (std::size_t i = 1; i < package.entries().size(); ++i)
        CHECK(package.entries()[i - 1].hash < package.entries()[i].hash);
}

TEST_CASE("uofiles: a version 4 package of several blocks")
{
    std::vector<UopSlot> slots = {plain_slot(kHash0, "a"), plain_slot(kHash1, "bb"), plain_slot(kHash126, "ccc")};
    TempFile temp(uofiles_test::make_uop(4, slots, 1), ".uop");   // one slot per block, three blocks
    uofiles::UopPackage package;
    uofiles::Error err;
    REQUIRE_MESSAGE(package.open(temp.path(), err), err.message);
    REQUIRE(package.entries().size() == 3);
    std::vector<std::uint8_t> payload;
    REQUIRE(package.read(*package.find(kHash1), payload, err));
    CHECK(payload == bytes_of("bb"));
    CHECK(package.find(kHash126)->slot == 2);
}

TEST_CASE("uofiles: zlib payloads")
{
    std::vector<std::uint8_t> plain;
    for (int i = 0; i < 3000; ++i)
        plain.push_back(static_cast<std::uint8_t>((i * 7) % 251));

    UopSlot slot;
    slot.hash = kHash126;
    slot.stored = zlib_compress(plain);
    slot.size = static_cast<std::uint32_t>(plain.size());
    slot.compression = 1;

    SUBCASE("inflate to the declared size")
    {
        TempFile temp(uofiles_test::make_uop(5, {slot}, 1000), ".uop");
        uofiles::UopPackage package;
        uofiles::Error err;
        REQUIRE_MESSAGE(package.open(temp.path(), err), err.message);
        const uofiles::UopEntry* entry = package.find(kHash126);
        REQUIRE(entry != nullptr);

        std::vector<std::uint8_t> payload;
        std::vector<std::uint8_t> scratch;
        REQUIRE_MESSAGE(package.read(*entry, payload, err, &scratch), err.message);
        CHECK(payload == plain);
        CHECK(scratch == slot.stored);
        REQUIRE(package.read(*entry, payload, err));   // without scratch
        CHECK(payload == plain);

        std::vector<std::uint8_t> stored;
        REQUIRE(package.read_stored(*entry, stored, err));
        CHECK(stored == slot.stored);
    }
    SUBCASE("a declared size the stream does not inflate to")
    {
        slot.size += 1;
        TempFile temp(uofiles_test::make_uop(5, {slot}, 1000), ".uop");
        uofiles::UopPackage package;
        uofiles::Error err;
        REQUIRE(package.open(temp.path(), err));
        std::vector<std::uint8_t> payload;
        CHECK_FALSE(package.read(*package.find(kHash126), payload, err));
        CHECK(err.code == uofiles::Errc::decompress_failed);
    }
    SUBCASE("a corrupt stream")
    {
        slot.stored[slot.stored.size() / 2] ^= 0x5Au;
        slot.stored[2] ^= 0xFFu;
        TempFile temp(uofiles_test::make_uop(5, {slot}, 1000), ".uop");
        uofiles::UopPackage package;
        uofiles::Error err;
        REQUIRE(package.open(temp.path(), err));
        std::vector<std::uint8_t> payload;
        CHECK_FALSE(package.read(*package.find(kHash126), payload, err));
        CHECK(err.code == uofiles::Errc::decompress_failed);
    }
}

TEST_CASE("uofiles: compressions the library does not read")
{
    for (std::uint16_t compression : {std::uint16_t{2}, std::uint16_t{3}, std::uint16_t{9}})
    {
        UopSlot slot = plain_slot(kHash0, "xyz");
        slot.compression = compression;
        TempFile temp(uofiles_test::make_uop(5, {slot}, 1000), ".uop");
        uofiles::UopPackage package;
        uofiles::Error err;
        REQUIRE(package.open(temp.path(), err));   // the table still opens
        std::vector<std::uint8_t> payload;
        CHECK_FALSE(package.read(*package.find(kHash0), payload, err));
        CHECK(err.code == uofiles::Errc::unsupported);
        REQUIRE(package.read_stored(*package.find(kHash0), payload, err));
        CHECK(payload == bytes_of("xyz"));
    }
}

TEST_CASE("uofiles: malformed packages")
{
    uofiles::UopPackage package;
    uofiles::Error err;

    SUBCASE("missing file")
    {
        CHECK_FALSE(package.open("uofiles_no_such_file.uop", err));
        CHECK(err.code == uofiles::Errc::open_failed);
    }
    SUBCASE("too small")
    {
        TempFile temp(Bytes().text("MYP").u8(0).u32(5).data, ".uop");
        CHECK_FALSE(package.open(temp.path(), err));
        CHECK(err.code == uofiles::Errc::bad_format);
    }
    SUBCASE("no MYP signature")
    {
        std::vector<std::uint8_t> bytes = uofiles_test::make_uop(5, {plain_slot(kHash0, "a")}, 10);
        bytes[0] = 'X';
        TempFile temp(bytes, ".uop");
        CHECK_FALSE(package.open(temp.path(), err));
        CHECK(err.code == uofiles::Errc::bad_format);
    }
    SUBCASE("unknown version")
    {
        TempFile temp(uofiles_test::make_uop(3, {plain_slot(kHash0, "a")}, 10), ".uop");
        CHECK_FALSE(package.open(temp.path(), err));
        CHECK(err.code == uofiles::Errc::unsupported);
    }
    SUBCASE("table block past the end of the file")
    {
        Bytes bytes;
        bytes.data = uofiles_test::make_uop(5, {plain_slot(kHash0, "a")}, 10);
        bytes.put_u64_at(12, bytes.size() + 100);
        TempFile temp(bytes.data, ".uop");
        CHECK_FALSE(package.open(temp.path(), err));
        CHECK(err.code == uofiles::Errc::bad_format);
    }
    SUBCASE("table block with more slots than the file holds")
    {
        Bytes bytes;
        bytes.data = uofiles_test::make_uop(5, {plain_slot(kHash0, "a")}, 10);
        const std::size_t table = bytes.size() - (12 + 34);
        bytes.put_u32_at(table, 2);
        TempFile temp(bytes.data, ".uop");
        CHECK_FALSE(package.open(temp.path(), err));
        CHECK(err.code == uofiles::Errc::bad_format);
    }
    SUBCASE("table that loops")
    {
        Bytes bytes;
        bytes.data = uofiles_test::make_uop(5, {plain_slot(kHash0, "a")}, 10);
        const std::size_t table = bytes.size() - (12 + 34);
        bytes.put_u64_at(table + 4, table);   // the block's next is itself
        TempFile temp(bytes.data, ".uop");
        CHECK_FALSE(package.open(temp.path(), err));
        CHECK(err.code == uofiles::Errc::bad_format);
    }
    SUBCASE("payload past the end of the file")
    {
        Bytes bytes;
        bytes.data = uofiles_test::make_uop(5, {plain_slot(kHash0, "a")}, 10);
        const std::size_t slot = bytes.size() - 34;
        bytes.put_u32_at(slot + 12, 1000);   // stored size
        TempFile temp(bytes.data, ".uop");
        CHECK_FALSE(package.open(temp.path(), err));
        CHECK(err.code == uofiles::Errc::bad_format);
    }
    SUBCASE("two entries with the same hash")
    {
        TempFile temp(uofiles_test::make_uop(4, {plain_slot(kHash0, "a"), plain_slot(kHash0, "b")}, 10), ".uop");
        CHECK_FALSE(package.open(temp.path(), err));
        CHECK(err.code == uofiles::Errc::bad_format);
    }
    CHECK_FALSE(package.is_open());
    CHECK_FALSE(err.message.empty());
}

TEST_CASE("uofiles: an empty package")
{
    TempFile temp(uofiles_test::make_uop(5, {}, 1000), ".uop");
    uofiles::UopPackage package;
    uofiles::Error err;
    REQUIRE_MESSAGE(package.open(temp.path(), err), err.message);
    CHECK(package.entries().empty());
    CHECK(package.find(kHash0) == nullptr);
}
