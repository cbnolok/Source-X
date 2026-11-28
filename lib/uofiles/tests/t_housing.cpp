#include "codec_vectors.h"
#include "test_files.h"
#include <algorithm>
#include <doctest/doctest.h>
#include <iterator>
#include <map>
#include <ostream>
#include <string>
#include <tuple>
#include <uofiles/housing.h>
#include <uofiles/multi.h>
#include <vector>

// The tables of the house customization tool. housing.bin is built field by field from its layout (uosa_housing.md);
//  the uocf vector "housing" is a housing.bin encoded by uocf. The txt files are written by hand.
// Cross-checks on real client files, run only when the environment variables name a client directory:
//  UOFILES_CC_DIR (a Classic Client shipping both forms: 2024 or later), UOFILES_EC_DIR, UOFILES_KR_DIR.

using uofiles::HousingList;
using uofiles::HousingMask;
using uofiles::HousingPiece;
using uofiles::HousingSlot;
using uofiles::HousingTable;
using uofiles::HousingTables;
using uofiles::HousingTextIssue;
using uofiles::HousingTileType;
using uofiles_test::Bytes;
using uofiles_test::TempFile;

namespace
{

constexpr std::uint64_t kHashHousing = 0x126D1E99DDEDEE0Aull;   // build/multicollection/housing.bin

constexpr HousingTileType kAllTypes[] = {
    HousingTileType::stairs, HousingTileType::roof, HousingTileType::door, HousingTileType::floor,
    HousingTileType::wall, HousingTileType::teleporter, HousingTileType::misc,
};

using SlotList = std::vector<std::pair<std::uint32_t, std::uint32_t>>;

SlotList slots_of(const HousingTable& table, const HousingPiece& piece, HousingList list)
{
    SlotList out;
    for (const HousingSlot& slot : table.list(piece, list))
        out.emplace_back(slot.slot, slot.id);
    return out;
}

// A piece of housing.bin.
struct BinPiece
{
    std::uint32_t category, group, mask, cliloc;
    SlotList solid, multi, window;
};

void put_piece(Bytes& out, const BinPiece& piece)
{
    out.u32(piece.category).u32(piece.group).u32(piece.mask).u32(piece.cliloc);
    for (const SlotList* list : {&piece.solid, &piece.multi, &piece.window})
    {
        out.u32(static_cast<std::uint32_t>(list->size()));
        for (const auto& [slot, id] : *list)
            out.u32(slot).u32(id);
    }
}

void check_piece(const HousingTable& table, std::size_t index, const BinPiece& expected)
{
    REQUIRE(index < table.pieces.size());
    const HousingPiece& piece = table.pieces[index];
    CHECK(piece.category == expected.category);
    CHECK(piece.group == expected.group);
    CHECK(piece.feature_mask == expected.mask);
    CHECK(piece.tooltip_cliloc == expected.cliloc);
    CHECK(piece.mask == HousingMask::given);
    CHECK(piece.line == 0);
    CHECK(slots_of(table, piece, HousingList::solid) == expected.solid);
    CHECK(slots_of(table, piece, HousingList::multi) == expected.multi);
    CHECK(slots_of(table, piece, HousingList::window) == expected.window);
}

bool none_present(const HousingTables& tables)
{
    return std::none_of(tables.tables.begin(), tables.tables.end(), [](const HousingTable& t) {
        return t.present || !t.pieces.empty() || !t.slots.empty();
    });
}

const BinPiece kStairs{5, 2, 0x40, 1060000, {{9, 0x0738}, {1, 0x0739}}, {{1, 0x1DB0}, {4, 0x1DB3}}, {}};
const BinPiece kWall{40, 3, 0x1, 1060100, {{1, 0x0100}}, {}, {{1, 0x0200}, {6, 0x0205}}};
const BinPiece kEmptyPiece{0, 0, 0, 0, {}, {}, {}};

// Two tile types: stairs (2 pieces) and wall (1 piece), every list used.
std::vector<std::uint8_t> two_types()
{
    Bytes out;
    out.u32(2);
    out.u32(1).u32(2);
    put_piece(out, kStairs);
    put_piece(out, kEmptyPiece);
    out.u32(5).u32(1);
    put_piece(out, kWall);
    return out.data;
}

bool parse(std::string_view text, HousingTileType type, HousingTable& table, std::vector<HousingTextIssue>& issues)
{
    uofiles::Error err;
    const bool ok = uofiles::parse_housing_text(text, type, table, issues, err);
    if (!ok)
        MESSAGE(err.message);
    return ok;
}

} // namespace

TEST_CASE("uofiles: housing.bin, every list of every piece")
{
    HousingTables tables;
    uofiles::Error err;
    REQUIRE_MESSAGE(uofiles::decode_housing_bin(two_types(), tables, err), err.message);
    const HousingTable& stairs = tables[HousingTileType::stairs];
    const HousingTable& walls = tables[HousingTileType::wall];
    CHECK(stairs.present);
    CHECK(walls.present);
    REQUIRE(stairs.pieces.size() == 2);
    check_piece(stairs, 0, kStairs);
    check_piece(stairs, 1, kEmptyPiece);
    CHECK(stairs.pieces[1].first_slot == 4);
    REQUIRE(walls.pieces.size() == 1);
    check_piece(walls, 0, kWall);
    for (const HousingTileType type : {HousingTileType::roof, HousingTileType::door, HousingTileType::floor,
                                       HousingTileType::teleporter, HousingTileType::misc})
    {
        CHECK_FALSE(tables[type].present);
        CHECK(tables[type].pieces.empty());
    }

    // Decoding again replaces everything.
    Bytes one;
    one.u32(1).u32(3).u32(0);
    REQUIRE(uofiles::decode_housing_bin(one.data, tables, err));
    CHECK(tables[HousingTileType::door].present);
    CHECK(tables[HousingTileType::door].pieces.empty());
    CHECK_FALSE(tables[HousingTileType::stairs].present);
    CHECK(tables[HousingTileType::stairs].slots.empty());

    // No tile type.
    REQUIRE(uofiles::decode_housing_bin(Bytes().u32(0).data, tables, err));
    CHECK(none_present(tables));
}

TEST_CASE("uofiles: housing.bin, the uocf vector")
{
    const std::vector<std::uint8_t> plain = uofiles_test::from_hex(uofiles_test::uocf_vectors::housing_plain);
    HousingTables tables;
    uofiles::Error err;
    REQUIRE_MESSAGE(uofiles::decode_housing_bin(plain, tables, err), err.message);
    REQUIRE(tables[HousingTileType::door].pieces.size() == 1);
    check_piece(tables[HousingTileType::door], 0, {0, 0, 1, 1021826, {{1, 0x0679}, {2, 0x067B}}, {}, {}});
    REQUIRE(tables[HousingTileType::stairs].pieces.size() == 1);
    check_piece(tables[HousingTileType::stairs], 0,
                {5, 0, 0x40, 1061019, {{9, 0x0738}}, {{1, 0x1DB0}}, {{1, 0x07D0}}});
    int present = 0;
    for (const HousingTable& table : tables.tables)
        present += table.present ? 1 : 0;
    CHECK(present == 2);
}

TEST_CASE("uofiles: housing.bin, a repeated tile type and the unknown ones")
{
    Bytes out;
    out.u32(6);
    out.u32(3).u32(1);
    put_piece(out, kWall);
    out.u32(0).u32(1);              // unknown: skipped, but its pieces are read
    put_piece(out, kStairs);
    out.u32(8).u32(1);
    put_piece(out, kStairs);
    out.u32(0xFFFFFFFFu).u32(0);
    out.u32(3).u32(1);              // replaces the first door table
    put_piece(out, kStairs);
    out.u32(7).u32(0);              // present, no pieces
    HousingTables tables;
    uofiles::Error err;
    REQUIRE_MESSAGE(uofiles::decode_housing_bin(out.data, tables, err), err.message);
    const HousingTable& doors = tables[HousingTileType::door];
    REQUIRE(doors.pieces.size() == 1);
    check_piece(doors, 0, kStairs);
    CHECK(doors.slots.size() == 4);
    CHECK(tables[HousingTileType::misc].present);
    CHECK(tables[HousingTileType::misc].pieces.empty());
    CHECK_FALSE(tables[HousingTileType::stairs].present);
    CHECK_FALSE(tables[HousingTileType::wall].present);
}

TEST_CASE("uofiles: housing.bin, every truncation, trailing bytes and huge counts")
{
    const std::vector<std::uint8_t> full = two_types();
    HousingTables tables;
    uofiles::Error err;
    for (std::size_t length = 0; length < full.size(); ++length)
    {
        CAPTURE(length);
        REQUIRE(uofiles::decode_housing_bin(full, tables, err));
        err.clear();
        CHECK_FALSE(uofiles::decode_housing_bin(std::span<const std::uint8_t>(full.data(), length), tables, err));
        CHECK(err.code == uofiles::Errc::bad_format);
        CHECK(none_present(tables));
    }

    std::vector<std::uint8_t> longer = full;
    longer.push_back(0);
    CHECK_FALSE(uofiles::decode_housing_bin(longer, tables, err));
    CHECK(err.message.find("1 bytes after") != std::string::npos);
    CHECK(none_present(tables));

    // Counts far beyond the data fail before anything is allocated for them.
    CHECK_FALSE(uofiles::decode_housing_bin(Bytes().u32(0xFFFFFFFFu).data, tables, err));
    CHECK_FALSE(uofiles::decode_housing_bin(Bytes().u32(1).u32(1).u32(0xFFFFFFFFu).zeros(28).data, tables, err));
    CHECK(err.message.find("4294967295 pieces") != std::string::npos);
    CHECK_FALSE(uofiles::decode_housing_bin(
        Bytes().u32(1).u32(1).u32(1).zeros(16).u32(0xFFFFFFFFu).zeros(16).data, tables, err));
    CHECK(err.message.find("4294967295 slots") != std::string::npos);
    CHECK(none_present(tables));
}

TEST_CASE("uofiles: housing.bin in MultiCollection.uop, with every codec")
{
    namespace vectors = uofiles_test::uocf_vectors;
    const std::vector<std::uint8_t> plain = uofiles_test::from_hex(vectors::housing_plain);
    HousingTables expected;
    uofiles::Error err;
    REQUIRE(uofiles::decode_housing_bin(plain, expected, err));

    struct Stored
    {
        const char* name;
        std::uint16_t compression;
        std::vector<std::uint8_t> bytes;
    };
    const Stored stored[] = {
        {"none", 0, plain},
        {"zlib", 1, uofiles_test::zlib_compress(plain)},
        {"mythic", 2, uofiles_test::from_hex(vectors::housing_mythic)},
        {"zlib_bwt", 3, uofiles_test::from_hex(vectors::housing_zlib_bwt)},
    };
    for (const Stored& s : stored)
    {
        CAPTURE(s.name);
        uofiles_test::UopSlot slot;
        slot.hash = kHashHousing;
        slot.stored = s.bytes;
        slot.size = static_cast<std::uint32_t>(plain.size());
        slot.compression = s.compression;
        TempFile file(uofiles_test::make_uop(5, {slot}, 4));
        uofiles::MultiCollectionFile collection;
        REQUIRE_MESSAGE(collection.open(file.path(), err), err.message);
        HousingTables tables;
        REQUIRE_MESSAGE(collection.read_housing(tables, err) == uofiles::ReadStatus::found, err.message);
        for (const HousingTileType type : kAllTypes)
        {
            CAPTURE(static_cast<int>(type));
            const HousingTable& got = tables[type];
            const HousingTable& want = expected[type];
            CHECK(got.present == want.present);
            REQUIRE(got.pieces.size() == want.pieces.size());
            for (std::size_t i = 0; i < want.pieces.size(); ++i)
            {
                for (const HousingList list : {HousingList::solid, HousingList::multi, HousingList::window})
                    CHECK(slots_of(got, got.pieces[i], list) == slots_of(want, want.pieces[i], list));
                CHECK(got.pieces[i].feature_mask == want.pieces[i].feature_mask);
            }
        }
    }

    // A housing.bin that does not decode, and a package without one.
    uofiles_test::UopSlot bad;
    bad.hash = kHashHousing;
    bad.stored = Bytes().u32(1).u32(3).data;
    bad.size = 8;
    TempFile bad_file(uofiles_test::make_uop(5, {bad}, 4));
    uofiles::MultiCollectionFile collection;
    REQUIRE(collection.open(bad_file.path(), err));
    HousingTables tables = expected;
    CHECK(collection.read_housing(tables, err) == uofiles::ReadStatus::failed);
    CHECK(err.message.find(bad_file.path()) != std::string::npos);
    CHECK(err.message.find("housing.bin") != std::string::npos);
    CHECK(none_present(tables));

    uofiles_test::UopSlot other;
    other.hash = 0x1234;
    other.stored = plain;
    other.size = static_cast<std::uint32_t>(plain.size());
    TempFile no_housing(uofiles_test::make_uop(5, {other}, 4));
    REQUIRE(collection.open(no_housing.path(), err));
    tables = expected;
    CHECK(collection.read_housing(tables, err) == uofiles::ReadStatus::missing);
    CHECK(none_present(tables));
}

TEST_CASE("uofiles: housing feature masks, file names and columns")
{
    static_assert(uofiles::housing_text_feature_mask(0x1) == 0);
    static_assert(uofiles::housing_text_feature_mask(0x41) == 0);
    static_assert(uofiles::housing_text_feature_mask(0x40) == 0x40);
    static_assert(uofiles::housing_text_feature_mask(0) == 0);
    static_assert(uofiles::housing_text_feature_mask(0x400000) == 0x400000);

    CHECK(uofiles::housing_text_file_name(HousingTileType::door) == "doors.txt");
    CHECK(uofiles::housing_text_file_name(HousingTileType::misc) == "misc.txt");
    CHECK(uofiles::housing_text_file_name(HousingTileType::floor) == "floors.txt");
    CHECK(uofiles::housing_text_file_name(HousingTileType::teleporter) == "teleprts.txt");
    CHECK(uofiles::housing_text_file_name(HousingTileType::roof) == "roof.txt");
    CHECK(uofiles::housing_text_file_name(HousingTileType::wall) == "walls.txt");
    CHECK(uofiles::housing_text_file_name(HousingTileType::stairs) == "stairs.txt");

    // Every table: no column twice, no slot of a list twice.
    for (const HousingTileType type : kAllTypes)
    {
        CAPTURE(static_cast<int>(type));
        const auto columns = uofiles::housing_text_columns(type);
        CHECK_FALSE(columns.empty());
        std::map<std::string_view, int> names;
        std::map<std::pair<HousingList, std::uint32_t>, int> slots;
        for (const auto& column : columns)
        {
            CHECK(++names[column.name] == 1);
            CHECK(++slots[{column.list, column.slot}] == 1);
            CHECK(column.slot >= 1);
        }
    }
    CHECK(uofiles::housing_text_columns(HousingTileType::door).size() == 8);
    CHECK(uofiles::housing_text_columns(HousingTileType::misc).size() == 8);
    CHECK(uofiles::housing_text_columns(HousingTileType::floor).size() == 16);
    CHECK(uofiles::housing_text_columns(HousingTileType::teleporter).size() == 16);
    CHECK(uofiles::housing_text_columns(HousingTileType::roof).size() == 16);
    CHECK(uofiles::housing_text_columns(HousingTileType::wall).size() == 14);
    CHECK(uofiles::housing_text_columns(HousingTileType::stairs).size() == 13);
}

TEST_CASE("uofiles: housing txt, lines, cells and slots")
{
    // A BOM, CRLF, blank and whitespace-only lines, padded cells, a last line without LF.
    const std::string text =
        "\xEF\xBB\xBF" "Int\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\r\n"
        "Category\tStyle\tTID\tPiece1\tPiece2\tPiece3\tPiece4\tPiece5\tPiece6\tPiece7\tPiece8\tFeatureMask\r\n"
        "\r\n"
        "  \t \r\n"
        "1\t0\t1021890\t1657\t1659\t0\t0\t0\t0\t0\t0\t0\r\n"
        "\n"
        "2\t1\t1021891\t 1661 \t0\t1663\t0\t0\t0\t0\t1700\t64";
    HousingTable table;
    std::vector<HousingTextIssue> issues;
    REQUIRE(parse(text, HousingTileType::door, table, issues));
    CHECK(issues.empty());
    CHECK(table.present);
    REQUIRE(table.pieces.size() == 2);
    const HousingPiece& first = table.pieces[0];
    CHECK(first.line == 5);
    CHECK(first.category == 1);
    CHECK(first.group == 0);
    CHECK(first.tooltip_cliloc == 1021890);
    CHECK(first.feature_mask == 0);
    CHECK(first.mask == HousingMask::given);
    CHECK(slots_of(table, first, HousingList::solid) == SlotList{{1, 1657}, {2, 1659}});
    CHECK(slots_of(table, first, HousingList::multi).empty());
    CHECK(slots_of(table, first, HousingList::window).empty());
    const HousingPiece& second = table.pieces[1];
    CHECK(second.line == 7);
    CHECK(second.category == 2);
    CHECK(second.group == 1);
    CHECK(second.feature_mask == 64);
    CHECK(slots_of(table, second, HousingList::solid) == SlotList{{1, 1661}, {3, 1663}, {8, 1700}});

    // The header alone: a table with no pieces.
    REQUIRE(parse("Int\tInt\nCategory\tPiece1\n", HousingTileType::misc, table, issues));
    CHECK(table.present);
    CHECK(table.pieces.empty());
}

TEST_CASE("uofiles: housing txt, the header")
{
    HousingTable table;
    std::vector<HousingTextIssue> issues;
    uofiles::Error err;
    CHECK_FALSE(uofiles::parse_housing_text("", HousingTileType::door, table, issues, err));
    CHECK(err.code == uofiles::Errc::bad_format);
    CHECK_FALSE(uofiles::parse_housing_text(" \r\n\n", HousingTileType::door, table, issues, err));
    CHECK_FALSE(uofiles::parse_housing_text("Int\tInt\n", HousingTileType::door, table, issues, err));
    CHECK_FALSE(uofiles::parse_housing_text("Int\tInt\nCategory\tStyle\tPiece1\n1\t2\t3\n", HousingTileType::door,
                                            table, issues, err));
    CHECK(err.message.find("line 2") != std::string::npos);
    CHECK_FALSE(table.present);
    CHECK(table.pieces.empty());
}

TEST_CASE("uofiles: housing txt, a line with another number of cells ends the table")
{
    // An empty cell is a cell: the second line has 4 cells, as the header. The third has 3 (spaces in place of a
    //  tab), and ends the table.
    const char* text =
        "Int\tInt\tInt\tInt\n"
        "Category\tPiece1\tPiece2\tFeatureMask\n"
        "1\t\t100\t0\n"
        "2\t200\t\t\n"
        "3\t300  301\t0\n"
        "4\t400\t401\t0\n";
    HousingTable table;
    std::vector<HousingTextIssue> issues;
    REQUIRE(parse(text, HousingTileType::misc, table, issues));
    REQUIRE(table.pieces.size() == 2);
    CHECK(slots_of(table, table.pieces[0], HousingList::solid) == SlotList{{2, 100}});
    CHECK(slots_of(table, table.pieces[1], HousingList::solid) == SlotList{{1, 200}});
    CHECK(table.pieces[1].mask == HousingMask::empty);
    REQUIRE(issues.size() == 1);
    CHECK(issues[0].kind == HousingTextIssue::Kind::column_count);
    CHECK(issues[0].line == 5);
    CHECK(issues[0].cells == 3);
    CHECK(issues[0].columns == 4);
}

TEST_CASE("uofiles: housing txt, numbers")
{
    const char* text =
        "Int\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\n"
        "Category\tStyle\tTID\tPiece1\tPiece2\tPiece3\tPiece4\tPiece5\tPiece6\tFeatureMask\n"
        "1x\t2\t3\t12a\t0x1F\t1.5\t-3\t4294967296\t4294967295\t65536\n"
        "\"7\"\t0\t0\t(8)\t+9\t\xA0" "10\t0\t007\t\t 1 \n";
    HousingTable table;
    std::vector<HousingTextIssue> issues;
    REQUIRE(parse(text, HousingTileType::misc, table, issues));
    REQUIRE(table.pieces.size() == 2);
    const HousingPiece& first = table.pieces[0];
    CHECK(first.category == 0);
    CHECK(first.group == 2);
    CHECK(first.tooltip_cliloc == 3);
    CHECK(first.feature_mask == 65536);
    CHECK(slots_of(table, first, HousingList::solid) == SlotList{{6, 4294967295u}});
    const HousingPiece& second = table.pieces[1];
    CHECK(second.category == 0);
    CHECK(second.feature_mask == 1);
    CHECK(slots_of(table, second, HousingList::solid) == SlotList{{5, 7}});

    std::vector<std::pair<std::uint32_t, std::string>> got;
    for (const HousingTextIssue& issue : issues)
    {
        CHECK(issue.kind == HousingTextIssue::Kind::not_a_number);
        got.emplace_back(issue.line, issue.column);
    }
    const std::vector<std::pair<std::uint32_t, std::string>> want = {
        {3, "Category"}, {3, "Piece1"}, {3, "Piece2"}, {3, "Piece3"}, {3, "Piece4"}, {3, "Piece5"},
        {4, "Category"}, {4, "Piece1"}, {4, "Piece2"}, {4, "Piece3"},
    };
    CHECK(got == want);
}

TEST_CASE("uofiles: housing txt, the feature mask")
{
    const char* text =
        "Int\tInt\tInt\n"
        "Category\tPiece1\tFeatureMask\n"
        "1\t10\t\n"
        "2\t20\t128\n"
        "3\t30\tall\n"
        "4\t40\t0\n";
    HousingTable table;
    std::vector<HousingTextIssue> issues;
    REQUIRE(parse(text, HousingTileType::door, table, issues));
    REQUIRE(table.pieces.size() == 4);
    CHECK(table.pieces[0].mask == HousingMask::empty);
    CHECK(table.pieces[0].feature_mask == 0);
    CHECK(table.pieces[1].mask == HousingMask::given);
    CHECK(table.pieces[1].feature_mask == 128);
    CHECK(table.pieces[2].mask == HousingMask::invalid);
    CHECK(table.pieces[2].feature_mask == 0);
    CHECK(slots_of(table, table.pieces[2], HousingList::solid) == SlotList{{1, 30}});
    CHECK(table.pieces[3].mask == HousingMask::given);
    REQUIRE(issues.size() == 1);
    CHECK(issues[0].line == 5);
    CHECK(issues[0].column == "FeatureMask");

    // No FeatureMask column: every mask is empty.
    REQUIRE(parse("Int\tInt\nCategory\tPiece1\n1\t10\n", HousingTileType::door, table, issues));
    REQUIRE(table.pieces.size() == 1);
    CHECK(table.pieces[0].mask == HousingMask::empty);
    CHECK(issues.empty());
}

TEST_CASE("uofiles: housing txt, columns by name")
{
    // Columns in any order, unknown ones ignored, a missing one empty, the last of a repeated one counting.
    const char* text =
        "Int\tInt\tInt\tInt\tInt\tInt\n"
        "Piece2\tNote\tPiece1\tCategory\tPiece2\tFeatureMask\n"
        "5\tx\t6\t9\t7\t0\n";
    HousingTable table;
    std::vector<HousingTextIssue> issues;
    REQUIRE(parse(text, HousingTileType::door, table, issues));
    CHECK(issues.empty());
    REQUIRE(table.pieces.size() == 1);
    CHECK(table.pieces[0].category == 9);
    CHECK(table.pieces[0].group == 0);
    CHECK(slots_of(table, table.pieces[0], HousingList::solid) == SlotList{{1, 6}, {2, 7}});

    // The stairs: Block in slot 9 and the multis in their own list.
    const char* stairs =
        "Int\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\n"
        "Category\tStyle\tTID\tBlock\tNorth\tEast\tSouth\tWest\tSquared1\tSquared2\tRounded1\tRounded2\t"
        "MultiNorth\tMultiEast\tMultiSouth\tMultiWest\tFeatureMask\n"
        "1\t0\t1\t1848\t1849\t1850\t1851\t1852\t1853\t1854\t1855\t1856\t7600\t7601\t7602\t7603\t64\n";
    REQUIRE(parse(stairs, HousingTileType::stairs, table, issues));
    REQUIRE(table.pieces.size() == 1);
    CHECK(slots_of(table, table.pieces[0], HousingList::solid) ==
          SlotList{{9, 1848}, {1, 1849}, {2, 1850}, {3, 1851}, {4, 1852}, {5, 1853}, {6, 1854}, {7, 1855}, {8, 1856}});
    CHECK(slots_of(table, table.pieces[0], HousingList::multi) == SlotList{{1, 7600}, {2, 7601}, {3, 7602}, {4, 7603}});
    CHECK(slots_of(table, table.pieces[0], HousingList::window).empty());

    // The walls: the windows in their own list.
    const char* walls =
        "Int\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\n"
        "Category\tStyle\tSouth1\tSouth2\tSouth3\tCorner\tEast1\tEast2\tEast3\tPost\tWindowS\tAltWindowS\tWindowE\t"
        "AltWindowE\tSecondAltWindowS\tSecondAltWindowE\n"
        "1\t0\t1\t2\t3\t4\t5\t6\t7\t8\t11\t12\t13\t14\t15\t16\n";
    REQUIRE(parse(walls, HousingTileType::wall, table, issues));
    REQUIRE(table.pieces.size() == 1);
    CHECK(slots_of(table, table.pieces[0], HousingList::solid) ==
          SlotList{{1, 1}, {2, 2}, {3, 3}, {4, 4}, {5, 5}, {6, 6}, {7, 7}, {8, 8}});
    CHECK(slots_of(table, table.pieces[0], HousingList::window) ==
          SlotList{{1, 11}, {2, 12}, {3, 13}, {4, 14}, {5, 15}, {6, 16}});
    CHECK(table.pieces[0].mask == HousingMask::empty);

    // The roof: "Extra Piece", with its space.
    REQUIRE(parse("Int\tInt\nCategory\tExtra Piece\n1\t42\n", HousingTileType::roof, table, issues));
    REQUIRE(table.pieces.size() == 1);
    CHECK(slots_of(table, table.pieces[0], HousingList::solid) == SlotList{{16, 42}});
}

TEST_CASE("uofiles: housing txt files")
{
    const char* text = "Int\tInt\tInt\nCategory\tF1\tF16\n3\t1200\t1215\n";
    TempFile file(Bytes().text(text).data, ".txt");
    HousingTable table;
    std::vector<HousingTextIssue> issues;
    uofiles::Error err;
    REQUIRE_MESSAGE(uofiles::read_housing_text(file.path(), HousingTileType::floor, table, issues, err), err.message);
    REQUIRE(table.pieces.size() == 1);
    CHECK(slots_of(table, table.pieces[0], HousingList::solid) == SlotList{{1, 1200}, {16, 1215}});

    TempFile empty(std::vector<std::uint8_t>{}, ".txt");
    CHECK_FALSE(uofiles::read_housing_text(empty.path(), HousingTileType::floor, table, issues, err));
    CHECK(err.message.find(empty.path()) != std::string::npos);
    CHECK_FALSE(table.present);

    const std::string missing = file.path() + ".missing";
    CHECK_FALSE(uofiles::read_housing_text(missing, HousingTileType::floor, table, issues, err));
    CHECK(err.code == uofiles::Errc::open_failed);
    CHECK_FALSE(table.present);
}

namespace
{

// A piece, comparable across the two forms: the txt mask of the housing.bin one, the slots of each list sorted, the
//  cliloc only when the txt file has a TID column (doors, floors, teleprts and stairs.txt have none).
using PieceKey = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, SlotList, SlotList, SlotList>;

std::vector<PieceKey> piece_keys(const HousingTable& table, bool from_bin, bool with_cliloc)
{
    std::vector<PieceKey> out;
    for (const HousingPiece& piece : table.pieces)
    {
        SlotList lists[3] = {slots_of(table, piece, HousingList::solid), slots_of(table, piece, HousingList::multi),
                             slots_of(table, piece, HousingList::window)};
        for (SlotList& list : lists)
            std::sort(list.begin(), list.end());
        const std::uint32_t mask =
            from_bin ? uofiles::housing_text_feature_mask(piece.feature_mask) : piece.feature_mask;
        out.emplace_back(piece.category, piece.group, mask, with_cliloc ? piece.tooltip_cliloc : 0u, lists[0], lists[1],
                         lists[2]);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::size_t real_housing_bin(const char* env, uofiles::MultiCollectionDialect dialect, HousingTables& tables)
{
    const std::string path = uofiles_test::client_file(env, "MultiCollection.uop");
    if (path.empty())
        return 0;
    uofiles::MultiCollectionFile collection;
    uofiles::Error err;
    REQUIRE_MESSAGE(collection.open(path, err, dialect), err.message);
    REQUIRE_MESSAGE(collection.read_housing(tables, err) == uofiles::ReadStatus::found, err.message);
    std::size_t pieces = 0;
    for (const HousingTable& table : tables.tables)
    {
        CHECK(table.present);
        pieces += table.pieces.size();
        for (const HousingSlot& slot : table.slots)
            CHECK(slot.id != 0);
        for (const HousingPiece& piece : table.pieces)
        {
            // One bit each, 0x1 for the pieces that need no expansion.
            CHECK(piece.feature_mask != 0);
            CHECK((piece.feature_mask & (piece.feature_mask - 1)) == 0);
        }
    }
    return pieces;
}

} // namespace

TEST_CASE("uofiles: real housing.bin and txt files of a Classic Client")
{
    HousingTables bin;
    const std::size_t pieces = real_housing_bin("UOFILES_CC_DIR", uofiles::MultiCollectionDialect::standard, bin);
    if (pieces == 0)
        return;   // UOFILES_CC_DIR unset
    MESSAGE("housing.bin pieces: ", pieces);
    CHECK(pieces >= 424);

    // The two forms are independent: the tables the 2024 and 2026 clients have alike must decode alike. For the
    //  others the pieces alike are counted (the comparison of the two forms is in the uofiles DESIGN.md).
    for (const HousingTileType type : kAllTypes)
    {
        const std::string_view name = uofiles::housing_text_file_name(type);
        CAPTURE(name);
        const std::string path = uofiles_test::client_file("UOFILES_CC_DIR", std::string(name).c_str());
        REQUIRE_FALSE(path.empty());
        HousingTable txt;
        std::vector<HousingTextIssue> issues;
        uofiles::Error err;
        REQUIRE_MESSAGE(uofiles::read_housing_text(path, type, txt, issues, err), err.message);
        CHECK(issues.empty());
        for (const HousingPiece& piece : txt.pieces)
            CHECK(piece.mask == HousingMask::given);

        const bool with_cliloc = std::any_of(txt.pieces.begin(), txt.pieces.end(),
                                             [](const HousingPiece& piece) { return piece.tooltip_cliloc != 0; });
        const std::vector<PieceKey> from_txt = piece_keys(txt, false, with_cliloc);
        const std::vector<PieceKey> from_bin = piece_keys(bin[type], true, with_cliloc);
        std::vector<PieceKey> both;
        std::set_intersection(from_txt.begin(), from_txt.end(), from_bin.begin(), from_bin.end(),
                              std::back_inserter(both));
        MESSAGE(name, ": txt pieces ", from_txt.size(), ", housing.bin pieces ", from_bin.size(), ", alike ",
                both.size(), std::string(with_cliloc ? "" : " (no TID column)"));
        if ((type == HousingTileType::stairs) || (type == HousingTileType::roof) || (type == HousingTileType::door) ||
            (type == HousingTileType::teleporter))
            CHECK(from_txt == from_bin);
    }
}

TEST_CASE("uofiles: real housing.bin of the Enhanced Client and Kingdom Reborn")
{
    HousingTables tables;
    const std::size_t ec = real_housing_bin("UOFILES_EC_DIR", uofiles::MultiCollectionDialect::standard, tables);
    if (ec != 0)
    {
        MESSAGE("Enhanced Client housing.bin pieces: ", ec);
        CHECK(ec >= 424);
    }
    const std::size_t kr = real_housing_bin("UOFILES_KR_DIR", uofiles::MultiCollectionDialect::kingdom_reborn, tables);
    if (kr != 0)
    {
        MESSAGE("Kingdom Reborn housing.bin pieces: ", kr);
        CHECK(kr == 312);
    }
}
