#include "test_files.h"
#include <doctest/doctest.h>
#include <ostream>
#include <uofiles/multi.h>

// The records are laid out from the references of multi.mul: Sphere's CUOMultiItemRec / CUOMultiItemRec_HS
//  (src/game/uo_files/CUOMultiItemRec.h) and UODynamapper's uocf (classic/multis/multi.rs).

using uofiles::MulIndexEntry;
using uofiles::MulMultiLayout;
using uofiles::MultiComponent;
using uofiles_test::Bytes;
using uofiles_test::TempFile;

namespace
{

void check_component(const MultiComponent& c, unsigned tile, int x, int y, int z, std::uint32_t flags, std::uint32_t flags2)
{
    CHECK(c.tile == tile);
    CHECK(c.x == x);
    CHECK(c.y == y);
    CHECK(c.z == z);
    CHECK(c.flags == flags);
    CHECK(c.flags2 == flags2);
}

} // namespace

TEST_CASE("uofiles: 12-byte multi.mul records")
{
    Bytes bytes;
    bytes.u16(0x0064).i16(-3).i16(4).i16(-5).u32(1);
    bytes.u16(0xFFFF).i16(32767).i16(-32768).i16(0).u32(0);
    bytes.u8(0xEE).u8(0xEE).u8(0xEE).u8(0xEE).u8(0xEE);   // 5 trailing bytes: no record
    std::vector<MultiComponent> out;
    uofiles::decode_mul_multi(bytes.data, MulMultiLayout::classic12, out);
    REQUIRE(out.size() == 2);
    check_component(out[0], 0x64, -3, 4, -5, 1, 0);
    check_component(out[1], 0xFFFF, 32767, -32768, 0, 0, 0);
}

TEST_CASE("uofiles: 16-byte multi.mul records")
{
    Bytes bytes;
    bytes.u16(0x1234).i16(1).i16(-2).i16(30).u32(1).u32(0);
    bytes.u16(0x3FFF).i16(-7).i16(8).i16(-9).u32(0).u32(1);
    bytes.u16(0x0002).i16(0).i16(0).i16(0).u32(0x800).u32(0xDEADBEEFu);
    bytes.u8(1).u8(2).u8(3);
    std::vector<MultiComponent> out;
    uofiles::decode_mul_multi(bytes.data, MulMultiLayout::highseas16, out);
    REQUIRE(out.size() == 3);
    check_component(out[0], 0x1234, 1, -2, 30, 1, 0);
    check_component(out[1], 0x3FFF, -7, 8, -9, 0, 1);
    check_component(out[2], 0x0002, 0, 0, 0, 0x800, 0xDEADBEEFu);

    uofiles::decode_mul_multi(std::vector<std::uint8_t>(15, 0), MulMultiLayout::highseas16, out);
    CHECK(out.empty());
}

TEST_CASE("uofiles: multi.mul record layout from the index lengths")
{
    const auto entry = [](std::uint32_t length) { return MulIndexEntry{0, length}; };
    const MulIndexEntry none{0xFFFFFFFFu, 0};

    // As UO Gold and Mondain's Legacy: all multiples of 12, some also of 16.
    CHECK(uofiles::detect_mul_multi_layout(std::vector<MulIndexEntry>{entry(48), entry(36), none, entry(96)}) ==
          MulMultiLayout::classic12);
    // As the High Seas files: all multiples of 16, some also of 12.
    CHECK(uofiles::detect_mul_multi_layout(std::vector<MulIndexEntry>{entry(48), entry(32), entry(96), none}) ==
          MulMultiLayout::highseas16);
    // Undecided.
    CHECK(uofiles::detect_mul_multi_layout(std::vector<MulIndexEntry>{entry(48), entry(96)}) == MulMultiLayout::automatic);
    CHECK(uofiles::detect_mul_multi_layout(std::vector<MulIndexEntry>{entry(36), entry(32)}) == MulMultiLayout::automatic);
    CHECK(uofiles::detect_mul_multi_layout(std::vector<MulIndexEntry>{entry(20)}) == MulMultiLayout::automatic);
    CHECK(uofiles::detect_mul_multi_layout(std::vector<MulIndexEntry>{none}) == MulMultiLayout::automatic);
    CHECK(uofiles::detect_mul_multi_layout({}) == MulMultiLayout::automatic);
    // A zero length has no data; bit 31 is not part of the length.
    CHECK(uofiles::detect_mul_multi_layout(std::vector<MulIndexEntry>{entry(0), entry(32), entry(0x80000000u | 48)}) ==
          MulMultiLayout::highseas16);
}

TEST_CASE("uofiles: multi.idx and multi.mul")
{
    // multi.mul: multi 1 at 0 (two 16-byte records), multi 4 at 32 (one record), multi 5 runs past the file.
    Bytes mul;
    mul.u16(0x0400).i16(0).i16(0).i16(0).u32(1).u32(0);
    mul.u16(0x0401).i16(1).i16(-1).i16(5).u32(0).u32(1);
    mul.u16(0x0402).i16(2).i16(2).i16(2).u32(1).u32(0);
    REQUIRE(mul.size() == 48);

    Bytes idx;
    idx.u32(0xFFFFFFFFu).u32(0).u32(0);          // 0: none
    idx.u32(0).u32(32).u32(0);                   // 1
    idx.u32(16).u32(0).u32(0);                   // 2: zero length
    idx.u32(0xFFFFFFFFu).u32(16).u32(0);         // 3: no offset
    idx.u32(32).u32(16).u32(0);                  // 4
    idx.u32(32).u32(32).u32(0);                  // 5: past the end of multi.mul
    idx.u8(9).u8(9);                             // a partial record: ignored
    TempFile idx_file(idx.data, ".idx");
    TempFile mul_file(mul.data, ".mul");

    uofiles::MulMultiFile file;
    uofiles::Error err;
    REQUIRE_MESSAGE(file.open(idx_file.path(), mul_file.path(), MulMultiLayout::automatic, err), err.message);
    CHECK(file.layout() == MulMultiLayout::highseas16);
    CHECK(file.index().size() == 6);
    CHECK(file.index_entry(6) == nullptr);
    REQUIRE(file.index_entry(4) != nullptr);
    CHECK(file.index_entry(4)->offset == 32);
    CHECK(file.index_entry(4)->length == 16);

    CHECK_FALSE(file.has(0));
    CHECK(file.has(1));
    CHECK_FALSE(file.has(2));
    CHECK_FALSE(file.has(3));
    CHECK(file.has(4));
    CHECK_FALSE(file.has(6));

    std::vector<MultiComponent> out;
    uofiles::ReadScratch scratch;
    REQUIRE(file.read(1, out, err, &scratch) == uofiles::ReadStatus::found);
    REQUIRE(out.size() == 2);
    check_component(out[0], 0x400, 0, 0, 0, 1, 0);
    check_component(out[1], 0x401, 1, -1, 5, 0, 1);
    REQUIRE(file.read(4, out, err) == uofiles::ReadStatus::found);
    REQUIRE(out.size() == 1);
    check_component(out[0], 0x402, 2, 2, 2, 1, 0);

    CHECK(file.read(0, out, err) == uofiles::ReadStatus::missing);
    CHECK(out.empty());
    CHECK(file.read(2, out, err) == uofiles::ReadStatus::missing);
    CHECK(file.read(3, out, err) == uofiles::ReadStatus::missing);
    CHECK(file.read(1000, out, err) == uofiles::ReadStatus::missing);

    err.clear();
    CHECK(file.read(5, out, err) == uofiles::ReadStatus::failed);
    CHECK(err.code == uofiles::Errc::read_failed);
    CHECK(out.empty());

    std::vector<std::uint8_t> raw;
    REQUIRE(file.read_data(16, 16, raw, err));
    CHECK(raw == std::vector<std::uint8_t>(mul.data.begin() + 16, mul.data.end() - 16));

    // The same files read as 12-byte records, when the caller says so.
    REQUIRE(file.open(idx_file.path(), mul_file.path(), MulMultiLayout::classic12, err));
    REQUIRE(file.read(1, out, err) == uofiles::ReadStatus::found);
    CHECK(out.size() == 2);   // 32 / 12
    CHECK(out[1].tile == 0);  // bytes 12..13: the first record's second dword
}

TEST_CASE("uofiles: multi.idx with an undecided layout, and missing files")
{
    Bytes idx;
    idx.u32(0).u32(48).u32(0);
    Bytes mul;
    mul.zeros(48);
    TempFile idx_file(idx.data, ".idx");
    TempFile mul_file(mul.data, ".mul");

    uofiles::MulMultiFile file;
    uofiles::Error err;
    CHECK_FALSE(file.open(idx_file.path(), mul_file.path(), MulMultiLayout::automatic, err));
    CHECK(err.code == uofiles::Errc::bad_format);
    CHECK_FALSE(file.is_open());
    CHECK(file.open(idx_file.path(), mul_file.path(), MulMultiLayout::classic12, err));
    CHECK(file.layout() == MulMultiLayout::classic12);

    CHECK_FALSE(file.open("uofiles_no_such_multi.idx", mul_file.path(), MulMultiLayout::classic12, err));
    CHECK(err.code == uofiles::Errc::open_failed);
    CHECK_FALSE(file.is_open());
    CHECK(file.index().empty());
    CHECK_FALSE(file.open(idx_file.path(), "uofiles_no_such_multi.mul", MulMultiLayout::classic12, err));
    CHECK(err.code == uofiles::Errc::open_failed);
    CHECK(file.index().empty());
}

TEST_CASE("uofiles: read_mul_index")
{
    Bytes idx;
    idx.u32(0xFFFFFFFFu).u32(0).u32(7);
    idx.u32(0).u32(0x80000030u).u32(0);
    idx.u32(48).u32(16).u32(0);
    idx.u8(1).u8(2).u8(3);                       // a partial record: ignored
    TempFile idx_file(idx.data, ".idx");

    std::vector<MulIndexEntry> index{MulIndexEntry{}};
    uofiles::Error err;
    REQUIRE_MESSAGE(uofiles::read_mul_index(idx_file.path(), index, err), err.message);
    REQUIRE(index.size() == 3);
    CHECK_FALSE(index[0].has_data());
    CHECK(index[1].offset == 0);
    CHECK(index[1].length == 0x80000030u);
    CHECK(index[1].data_length() == 0x30u);
    CHECK(index[2].offset == 48);
    CHECK(index[2].length == 16);
    CHECK(uofiles::detect_mul_multi_layout(index) == MulMultiLayout::highseas16);

    TempFile empty_file(Bytes().data, ".idx");
    REQUIRE(uofiles::read_mul_index(empty_file.path(), index, err));
    CHECK(index.empty());

    index.resize(2);
    CHECK_FALSE(uofiles::read_mul_index("uofiles_no_such_multi.idx", index, err));
    CHECK(err.code == uofiles::Errc::open_failed);
    CHECK(index.empty());
}
