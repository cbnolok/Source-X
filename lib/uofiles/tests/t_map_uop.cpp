#include "test_files.h"
#include <array>
#include <doctest/doctest.h>
#include <ostream>
#include <string>
#include <utility>
#include <uofiles/map.h>

using uofiles::MapUopFile;
using uofiles::ReadStatus;
using uofiles_test::Bytes;
using uofiles_test::TempFile;
using uofiles_test::UopSlot;

namespace
{

// The hashes of the chunk names, by an independent hashlittle2; each is in the table of the 2024 Classic Client's
//  map0LegacyMUL.uop, map1LegacyMUL.uop or map2LegacyMUL.uop.
constexpr std::uint64_t kMap0Chunk0 = 0xDBB7AFA433A3764Bull;     // build/map0legacymul/00000000.dat
constexpr std::uint64_t kMap0Chunk1 = 0xAB25A3A10840B756ull;     // build/map0legacymul/00000001.dat
constexpr std::uint64_t kMap0Chunk2 = 0xED50467774AF75E7ull;     // build/map0legacymul/00000002.dat
constexpr std::uint64_t kMap0Chunk112 = 0xA847E68128E451F6ull;   // build/map0legacymul/00000112.dat
constexpr std::uint64_t kMap1Chunk0 = 0x2D7E135A72908CB9ull;     // build/map1legacymul/00000000.dat
constexpr std::uint64_t kMap2Chunk0 = 0xC236273A0E75CAD6ull;     // build/map2legacymul/00000000.dat

// count terrain blocks numbered from first: each a u32 header holding its number, then 64 cells of (u16 tile, i8 z),
//  the tile being the number's low 16 bits plus the cell, z the cell.
std::vector<std::uint8_t> blocks(std::uint32_t first, std::uint32_t count)
{
    Bytes out;
    for (std::uint32_t b = first; b < first + count; ++b)
    {
        out.u32(b);
        for (std::uint32_t cell = 0; cell < 64; ++cell)
            out.u16((b + cell) & 0xFFFFu).u8(cell);
    }
    return out.data;
}

UopSlot chunk_slot(std::uint64_t hash, std::vector<std::uint8_t> payload, std::uint32_t header_size = 12)
{
    UopSlot slot;
    slot.hash = hash;
    slot.size = static_cast<std::uint32_t>(payload.size());
    slot.stored = std::move(payload);
    slot.header_size = header_size;
    return slot;
}

UopSlot empty_slot()
{
    UopSlot slot;
    slot.empty = true;
    return slot;
}

std::uint32_t u32_at(const std::array<std::uint8_t, uofiles::kMapBlockSize>& block, std::size_t pos)
{
    return std::uint32_t{block[pos]} | (std::uint32_t{block[pos + 1]} << 8u) | (std::uint32_t{block[pos + 2]} << 16u) |
           (std::uint32_t{block[pos + 3]} << 24u);
}

} // namespace

TEST_CASE("uofiles: map UOP chunk names and hashes")
{
    CHECK(uofiles::map_uop_chunk_name(0, 0) == "build/map0legacymul/00000000.dat");
    CHECK(uofiles::map_uop_chunk_name(5, 112) == "build/map5legacymul/00000112.dat");
    CHECK(uofiles::map_uop_chunk_hash(0, 0) == kMap0Chunk0);
    CHECK(uofiles::map_uop_chunk_hash(0, 1) == kMap0Chunk1);
    CHECK(uofiles::map_uop_chunk_hash(0, 2) == kMap0Chunk2);
    CHECK(uofiles::map_uop_chunk_hash(0, 112) == kMap0Chunk112);
    CHECK(uofiles::map_uop_chunk_hash(1, 0) == kMap1Chunk0);
    CHECK(uofiles::map_uop_chunk_hash(2, 0) == kMap2Chunk0);
}

TEST_CASE("uofiles: a version 5 map package with empty slots between the chunks")
{
    // The table, in 3-slot blocks: [empty, chunk 1 (2 blocks), empty], [empty, chunk 0 (4096 blocks)]. The 2026
    //  Classic Client's map0 and map1 have such empty slots; a parser counting down the entry count on every slot
    //  stops before the last chunks. Version 5 lays out the data blocks after the 512-byte header, in slot order,
    //  each a 12-byte header then the payload: chunk 1's payload at 512 + 12, chunk 0's at 524 + 392 + 12.
    const std::vector<UopSlot> slots = {empty_slot(), chunk_slot(kMap0Chunk1, blocks(4096, 2)), empty_slot(),
                                        empty_slot(), chunk_slot(kMap0Chunk0, blocks(0, 4096))};
    TempFile file(uofiles_test::make_uop(5, slots, 3));
    MapUopFile map;
    uofiles::Error err;
    REQUIRE_MESSAGE(map.open(file.path(), 0, err), err.message);
    CHECK(map.package().version() == 5);
    CHECK(map.map() == 0);
    REQUIRE(map.chunks().size() == 2);
    CHECK(map.chunks()[0].offset == 928);
    CHECK(map.chunks()[0].block_count == 4096);
    CHECK(map.chunks()[1].offset == 524);
    CHECK(map.chunks()[1].block_count == 2);
    CHECK(map.block_count() == 4098);

    std::uint64_t offset = 0;
    CHECK(map.block_offset(0, offset));
    CHECK(offset == 928);
    CHECK(map.block_offset(4095, offset));
    CHECK(offset == 928 + 4095 * 196);
    CHECK(map.block_offset(4096, offset));
    CHECK(offset == 524);
    CHECK(map.block_offset(4097, offset));
    CHECK(offset == 524 + 196);
    CHECK_FALSE(map.block_offset(4098, offset));
    CHECK_FALSE(map.block_offset(0xFFFFFFFFu, offset));

    std::array<std::uint8_t, uofiles::kMapBlockSize> block{};
    for (std::uint32_t b : {0u, 1u, 4095u, 4096u, 4097u})
    {
        REQUIRE_MESSAGE(map.read_block(b, block, err) == ReadStatus::found, err.message);
        CHECK(u32_at(block, 0) == b);
        CHECK(block[4] == (b & 0xFFu));                 // cell 0: the tile's low byte
        CHECK(block[4 + 63 * 3 + 2] == 63);             // cell 63: z
    }
    CHECK(map.read_block(4098, block, err) == ReadStatus::missing);

    map.close();
    CHECK_FALSE(map.is_open());
    CHECK(map.chunks().empty());
    CHECK(map.block_count() == 0);
}

TEST_CASE("uofiles: a version 4 map package, and the chunk sizes of the real files")
{
    // Version 4: the 40-byte header, then each table block followed by its data blocks. Chunk 0 full, chunk 1 with
    //  257 blocks (the last chunk of the 2024 map2), chunk 2 with one (the last of map0, map1, map3 and map5).
    const std::vector<UopSlot> slots = {chunk_slot(kMap0Chunk2, blocks(8192, 1), 8),
                                        chunk_slot(kMap0Chunk0, blocks(0, 4096), 8),
                                        chunk_slot(kMap0Chunk1, blocks(4096, 257), 8)};
    TempFile file(uofiles_test::make_uop(4, slots, 100));
    MapUopFile map;
    uofiles::Error err;
    REQUIRE_MESSAGE(map.open(file.path(), 0, err), err.message);
    REQUIRE(map.chunks().size() == 3);
    CHECK(map.chunks()[0].block_count == 4096);
    CHECK(map.chunks()[1].block_count == 257);
    CHECK(map.chunks()[2].block_count == 1);
    // 40 header + 12 table block header + 3 slots of 34; then the data blocks, each 8 + payload.
    CHECK(map.chunks()[2].offset == 40 + 12 + 3 * 34 + 8);
    CHECK(map.chunks()[0].offset == 162 + 196 + 8);
    CHECK(map.chunks()[1].offset == 366 + 4096 * 196 + 8);
    CHECK(map.block_count() == 8193);

    std::array<std::uint8_t, uofiles::kMapBlockSize> block{};
    for (std::uint32_t b : {0u, 4096u, 4352u, 8192u})
    {
        REQUIRE_MESSAGE(map.read_block(b, block, err) == ReadStatus::found, err.message);
        CHECK(u32_at(block, 0) == b);
    }
    // Blocks 4353 to 8191: chunk 1 is short, no block there.
    CHECK(map.read_block(4353, block, err) == ReadStatus::missing);
    CHECK(map.read_block(8191, block, err) == ReadStatus::missing);
    CHECK(map.read_block(8193, block, err) == ReadStatus::missing);
}

TEST_CASE("uofiles: map packages that are not the chunks of the map")
{
    uofiles::Error err;
    MapUopFile map;

    SUBCASE("the chunks of another map")
    {
        TempFile file(uofiles_test::make_uop(5, {chunk_slot(kMap1Chunk0, blocks(0, 4))}, 10));
        CHECK_FALSE(map.open(file.path(), 0, err));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK(err.message.find("build/map0legacymul/00000000.dat is missing") != std::string::npos);
        err.clear();
        CHECK(map.open(file.path(), 1, err));
        map.close();
    }
    SUBCASE("a gap: chunks 0 and 2")
    {
        TempFile file(uofiles_test::make_uop(5, {chunk_slot(kMap0Chunk0, blocks(0, 4)),
                                                 chunk_slot(kMap0Chunk2, blocks(8192, 4))}, 10));
        CHECK_FALSE(map.open(file.path(), 0, err));
        CHECK(err.message.find("00000001.dat is missing") != std::string::npos);
    }
    SUBCASE("a compressed chunk")
    {
        UopSlot slot = chunk_slot(kMap0Chunk0, uofiles_test::zlib_compress(blocks(0, 2)));
        slot.size = 2 * 196;
        slot.compression = 1;
        TempFile file(uofiles_test::make_uop(5, {slot}, 10));
        CHECK_FALSE(map.open(file.path(), 0, err));
        CHECK(err.code == uofiles::Errc::unsupported);
    }
    SUBCASE("a chunk of partial blocks")
    {
        std::vector<std::uint8_t> payload = blocks(0, 2);
        payload.pop_back();
        TempFile file(uofiles_test::make_uop(5, {chunk_slot(kMap0Chunk0, payload)}, 10));
        CHECK_FALSE(map.open(file.path(), 0, err));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK(err.message.find("391 bytes") != std::string::npos);
    }
    SUBCASE("a chunk of more than 4096 blocks")
    {
        TempFile file(uofiles_test::make_uop(5, {chunk_slot(kMap0Chunk0, blocks(0, 4097))}, 10));
        CHECK_FALSE(map.open(file.path(), 0, err));
        CHECK(err.code == uofiles::Errc::bad_format);
    }
    SUBCASE("an empty chunk")
    {
        TempFile file(uofiles_test::make_uop(5, {chunk_slot(kMap0Chunk0, {})}, 10));
        CHECK_FALSE(map.open(file.path(), 0, err));
        CHECK(err.code == uofiles::Errc::bad_format);
    }
    CHECK_FALSE(map.is_open());
    CHECK(map.chunks().empty());
}

TEST_CASE("uofiles: the map packages of a real Classic Client")
{
    // Gated by UOFILES_CC_DIR. Every mapNLegacyMUL.uop of the client opens, with as many chunks as the header
    //  declares, all full but the last. The block offsets are cross-checked against Sphere's parser in Sphere's
    //  tests (t_UOFiles.cpp).
    if (uofiles_test::env("UOFILES_CC_DIR").empty())
        return;
    unsigned maps = 0;
    for (std::uint32_t m = 0; m < 6; ++m)
    {
        const std::string path = uofiles_test::client_file("UOFILES_CC_DIR", ("map" + std::to_string(m) + "LegacyMUL.uop").c_str());
        if (!std::filesystem::exists(path))
            continue;
        ++maps;
        MapUopFile map;
        uofiles::Error err;
        REQUIRE_MESSAGE(map.open(path, m, err), err.message);
        CHECK(map.chunks().size() == map.package().declared_entry_count());
        for (std::size_t c = 0; c + 1 < map.chunks().size(); ++c)
            CHECK(map.chunks()[c].block_count == uofiles::kMapUopChunkBlocks);
        std::array<std::uint8_t, uofiles::kMapBlockSize> block{};
        const std::uint32_t last = static_cast<std::uint32_t>(map.block_count() - 1);
        CHECK(map.read_block(last, block, err) == ReadStatus::found);
        CHECK(map.read_block(last + 1, block, err) == ReadStatus::missing);
        MESSAGE("map", m, ": version ", map.package().version(), ", ", map.chunks().size(), " chunks, ",
                map.block_count(), " blocks");
    }
    CHECK(maps > 0);
}
