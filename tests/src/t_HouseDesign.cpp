// The items players can place with the house design tool (CItemMultiCustom::IsValidItem): the tables read by
//  uofiles (CUOInstall::ReadHouseDesignTables, CItemMultiCustom::ReadValidItems) against the reader they replace.
// Gated on real files: UOFILES_CC_DIR (a Classic Client with the txt files and MultiCollection.uop, 2024 or later)
//  and UOFILES_HOUSING_DIRS (more client directories with the txt files, separated by ';').
#include <doctest/doctest.h>
#include "../../src/common/CSVFile.h"
#include "../../src/common/CUOInstall.h"
#include "../../src/common/CUOMultiSource.h"
#include "../../src/common/CLog.h"
#include "../../src/common/sphere_library/sstring.h"
#include "../../src/game/items/CItemMultiCustom.h"
#include "test_files.h"     // lib/uofiles/tests: the byte building and the temporary files, no reader
#include <algorithm>
#include <filesystem>
#include <iterator>
#include <map>
#include <memory>
#include <ostream>
#include <string>
#include <vector>
#include <uofiles/housing.h>

using uofiles_test::Bytes;
using uofiles_test::TempFile;
using ValidItems = CItemMultiCustom::ValidItemsContainer;

namespace
{

// The txt files by name: the path of each one there is.
using TextFiles = std::map<std::string, std::string>;

// CItemMultiCustom::LoadValidItems as it was before uofiles (28-11-2026), copied as is but for the files: the given
//  ones instead of g_Install's (and no iFileIndex, the index of g_Install.m_CsvFiles), read into the returned
//  container instead of sm_mapValidItems, no EXC_TRY. It is the oracle of the items read from the txt files.
ValidItems OldLoadValidItems(const TextFiles& files)
{
    ValidItems sm_mapValidItems;
    static constexpr const char * sm_szItemFiles[][32] =
    {
        // list of files containing valid items
        { "doors.txt", "Piece1", "Piece2", "Piece3", "Piece4", "Piece5", "Piece6", "Piece7", "Piece8", nullptr },
        { "misc.txt", "Piece1", "Piece2", "Piece3", "Piece4", "Piece5", "Piece6", "Piece7", "Piece8", nullptr },
        { "floors.txt", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12", "F13", "F14", "F15", "F16", nullptr },
        { "teleprts.txt", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12", "F13", "F14", "F15", "F16", nullptr },
        { "roof.txt", "North", "East", "South", "West", "NSCrosspiece", "EWCrosspiece", "NDent", "EDent", "SDent", "WDent", "NTPiece", "ETPiece", "STPiece", "WTPiece", "XPiece", "Extra Piece", nullptr },
        { "walls.txt", "South1", "South2", "South3", "Corner", "East1", "East2", "East3", "Post", "WindowS", "AltWindowS", "WindowE", "AltWindowE", "SecondAltWindowS", "SecondAltWindowE", nullptr },
        { "stairs.txt", "Block", "North", "East", "South", "West", "Squared1", "Squared2", "Rounded1", "Rounded2", nullptr },
        { nullptr },
        // list of files containing valid multis
        { "stairs.txt", "MultiNorth", "MultiEast", "MultiSouth", "MultiWest", nullptr },
        { nullptr }
    };

    CSVRowData csvDataRow;
    bool fMultiFile = false;
    int i = 0;

    for (i = 0; sm_szItemFiles[i][0] != nullptr || !fMultiFile; ++i)
    {
        if (sm_szItemFiles[i][0] == nullptr)
        {
            fMultiFile = true;
            continue;
        }

        CSVFile curCSV;
        const auto itFile = files.find(sm_szItemFiles[i][0]);
        if (itFile == files.end() || !curCSV.Open(itFile->second.c_str(), OF_READ | OF_SHARE_DENY_WRITE))
            continue;

        while (curCSV.ReadNextRowContent(csvDataRow))
        {
            for (int ii = 1; sm_szItemFiles[i][ii] != nullptr; ++ii)
            {
                const std::string& strCurRow = csvDataRow[sm_szItemFiles[i][ii]];
                if (strCurRow.empty() || !IsDigit(strCurRow[0]))
                    continue;

                auto iconv = Str_ToU(strCurRow.c_str(), 10);
                if (!iconv.has_value())
                {
                    g_Log.EventWarn("Invalid number in file '%s', row=%d. Skipping.\n", sm_szItemFiles[i][0], curCSV.GetCurrentRow());
                    continue;
                }
                ITEMID_TYPE itemid = (ITEMID_TYPE)*iconv;
                if (itemid <= 0 || itemid >= ITEMID_MULTI)
                    continue;

                if (fMultiFile)
                {
                    itemid = (ITEMID_TYPE)(itemid + ITEMID_MULTI);
                    if (itemid <= ITEMID_MULTI || itemid > ITEMID_MULTI_MAX)
                        continue;
                }

                const std::string& strFeatureMask = csvDataRow["FeatureMask"];
                if (strFeatureMask.empty())
                {
                    sm_mapValidItems[itemid] = 0;
                    g_Log.EventWarn("No FeatureMask in file '%s', row=%d.\n", sm_szItemFiles[i][0], curCSV.GetCurrentRow());
                    continue;
                }
                iconv = Str_ToU(strFeatureMask.c_str(), 10);

                if (!iconv.has_value())
                {
                    g_Log.EventWarn("Invalid FeatureMask number in file '%s', row=%d. Skipping.\n", sm_szItemFiles[i][0], curCSV.GetCurrentRow());
                    continue;
                }
                sm_mapValidItems[itemid] = *iconv;
            }
        }

        curCSV.Close();
    }

    // make sure we have at least 1 item
    sm_mapValidItems[ITEMID_NOTHING] = 0xFFFFFFFF;
    return sm_mapValidItems;
}

// The txt files of the tables, by tile type - 1 (stairs 1, roof 2, door 3, floor 4, wall 5, teleporter 6, misc 7).
constexpr const char* kTextFileNames[] = {
    "stairs.txt", "roof.txt", "doors.txt", "floors.txt", "walls.txt", "teleprts.txt", "misc.txt",
};
static_assert(std::size(kTextFileNames) == std::tuple_size_v<CUOInstall::HouseDesignPaths>);

CUOInstall::HouseDesignPaths PathsOf(const TextFiles& files)
{
    CUOInstall::HouseDesignPaths paths;
    for (size_t i = 0; i < paths.size(); ++i)
    {
        const auto it = files.find(kTextFileNames[i]);
        if (it != files.end())
            paths[i] = it->second;
    }
    return paths;
}

// The items as CItemMultiCustom::LoadValidItems reads them now.
ValidItems NewValidItems(const TextFiles& files, const CUOMultiSource* pMultiSource,
                         uofiles::HousingTables* pTablesOut = nullptr)
{
    uofiles::HousingTables tables;
    CUOInstall::ReadHouseDesignTables(tables, PathsOf(files), pMultiSource);
    ValidItems items;
    CItemMultiCustom::ReadValidItems(tables, items);
    items[ITEMID_NOTHING] = 0xFFFFFFFF;
    if (pTablesOut != nullptr)
        *pTablesOut = std::move(tables);
    return items;
}

// The items of two sets that differ, for the messages.
std::string Differences(const ValidItems& a, const ValidItems& b)
{
    std::string out;
    size_t uiShown = 0;
    auto show = [&](const char* what, ITEMID_TYPE id, uint uiMask) {
        if (++uiShown <= 20)
            out += std::string(what) + " " + std::to_string((uint)id) + "/" + std::to_string(uiMask) + " ";
    };
    for (const auto& [id, uiMask] : a)
    {
        const auto it = b.find(id);
        if (it == b.end())
            show("only first", id, uiMask);
        else if (it->second != uiMask)
            show("mask", id, uiMask);
    }
    for (const auto& [id, uiMask] : b)
    {
        if (a.find(id) == a.end())
            show("only second", id, uiMask);
    }
    return out + "(" + std::to_string(uiShown) + " differences)";
}

ITEMID_TYPE Multi(uint uiId)
{
    return (ITEMID_TYPE)(uiId + (uint)ITEMID_MULTI);
}

struct HandMadeFiles
{
    std::vector<std::unique_ptr<TempFile>> temps;
    TextFiles files;

    void Add(const char* name, const std::string& text)
    {
        temps.push_back(std::make_unique<TempFile>(Bytes().text(text.c_str()).data, ".txt"));
        files[name] = temps.back()->path();
    }
};

// housing.bin: one piece per tile type given, its solid list of ids from slot 1, its multi list too for the stairs.
std::vector<std::uint8_t> HousingBin(const std::vector<std::pair<uint, std::vector<uint>>>& types, uint uiMask)
{
    Bytes out;
    out.u32((uint)types.size());
    for (const auto& [uiType, ids] : types)
    {
        out.u32(uiType).u32(1);
        out.u32(0).u32(0).u32(uiMask).u32(1060000);
        out.u32((uint)ids.size());
        for (size_t i = 0; i < ids.size(); ++i)
            out.u32((uint)(i + 1)).u32(ids[i]);
        if (uiType == 1)
            out.u32(1).u32(1).u32(ids.front() + 5000);
        else
            out.u32(0);
        out.u32(0);
    }
    return out.data;
}

std::unique_ptr<TempFile> MultiCollectionWithHousing(const std::vector<std::uint8_t>& housing)
{
    uofiles_test::UopSlot slot;
    slot.hash = 0x126D1E99DDEDEE0Aull;     // build/multicollection/housing.bin
    slot.stored = housing;
    slot.size = (std::uint32_t)housing.size();
    return std::make_unique<TempFile>(uofiles_test::make_uop(5, {slot}, 4), ".uop");
}

} // namespace

TEST_CASE("House design: the items of hand-made txt files, as the old reader read them")
{
    HandMadeFiles hand;
    // A BOM and CRLF, a blank line, ids out of range.
    hand.Add("doors.txt",
        "\xEF\xBB\xBF" "Int\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tString\r\n"
        "Category\tPiece1\tPiece2\tPiece3\tPiece4\tPiece5\tPiece6\tPiece7\tPiece8\tFeatureMask\tComment\r\n"
        "0\t1657\t1659\t1653\t1655\t1661\t1663\t1665\t1667\t0\tMetal Door\r\n"
        "\r\n"
        "1\t8177\t8179\t0\t0\t0\t0\t0\t0\t64\tMetal Gate\r\n"
        "2\t65535\t65536\t70000\t0\t0\t0\t0\t0\t128\tOut of range\r\n");
    // Padded cells and whitespace-only lines; 1657 again, with another mask.
    hand.Add("misc.txt",
        "Int\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tString\n"
        "Category\tStyle\tTID\tPiece1\tPiece2\tPiece3\tPiece4\tPiece5\tPiece6\tPiece7\tPiece8\tFeatureMask\tComment\n"
        "0\t0\t1061100\t 2000\t2001 \t0\t0\t0\t0\t0\t0\t4194304\tPadded\n"
        "  \t \n"
        "1\t0\t1061101\t1657\t0\t0\t0\t0\t0\t0\t0\t512\tAlso a door\n");
    hand.Add("floors.txt",
        "Int\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tString\n"
        "Category\tF1\tF2\tF3\tF4\tF5\tF6\tF7\tF8\tF9\tF10\tF11\tF12\tF13\tF14\tF15\tF16\tFeatureMask\tComment\n"
        "0\t0\t1201\t1202\t0\t0\t0\t0\t0\t0\t0\t0\t0\t0\t0\t0\t1216\t65536\tFloor\n");
    // No FeatureMask column: the masks are 0.
    hand.Add("roof.txt",
        "Int\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\n"
        "Category\tStyle\tTID\tNorth\tEast\tSouth\tWest\tNSCrosspiece\tEWCrosspiece\tNDent\tEDent\tSDent\tWDent\t"
        "NTPiece\tETPiece\tSTPiece\tWTPiece\tXPiece\tExtra Piece\n"
        "0\t0\t1063375\t11314\t11301\t11313\t11302\t11300\t11312\t11305\t11304\t11306\t11303\t11308\t11311\t11309\t"
        "11310\t11307\t11299\n");
    // The windows; 1657 a third time.
    hand.Add("walls.txt",
        "Int\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tString\n"
        "Category\tStyle\tTID\tSouth1\tSouth2\tSouth3\tCorner\tEast1\tEast2\tEast3\tPost\tWindowS\tAltWindowS\t"
        "WindowE\tAltWindowE\tSecondAltWindowS\tSecondAltWindowE\tFeatureMask\tComment\n"
        "0\t0\t1060200\t100\t101\t102\t103\t104\t105\t106\t107\t200\t201\t202\t203\t204\t1657\t65536\tWall\n");
    // The multis: 0x3FFF is the last one, 0x4000 is past ITEMID_MULTI_MAX.
    hand.Add("stairs.txt",
        "Int\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tInt\tString\n"
        "Category\tBlock\tNorth\tEast\tSouth\tWest\tSquared1\tSquared2\tRounded1\tRounded2\tMultiNorth\tMultiEast\t"
        "MultiSouth\tMultiWest\tFeatureMask\tComment\n"
        "0\t1848\t1849\t1852\t1851\t1850\t1856\t1854\t1862\t1861\t7600\t7601\t16383\t16384\t64\tDark Wood\n"
        "1\t1955\t1956\t1959\t1958\t1957\t1963\t1961\t0\t0\t65535\t7605\t7606\t7607\t0\tGrey Stone\n");
    // No teleprts.txt.

    const ValidItems oldItems = OldLoadValidItems(hand.files);
    const ValidItems newItems = NewValidItems(hand.files, nullptr);
    CHECK_MESSAGE(newItems == oldItems, Differences(oldItems, newItems));

    // What the old reader read, stated by hand.
    CHECK(newItems.at((ITEMID_TYPE)1659) == 0);
    CHECK(newItems.at((ITEMID_TYPE)8177) == 64);
    CHECK(newItems.at((ITEMID_TYPE)65535) == 128);
    CHECK(newItems.count((ITEMID_TYPE)65536) == 0);
    CHECK(newItems.at((ITEMID_TYPE)2000) == 4194304);
    CHECK(newItems.at((ITEMID_TYPE)2001) == 4194304);
    CHECK(newItems.at((ITEMID_TYPE)1657) == 65536);     // doors, misc, then walls
    CHECK(newItems.count((ITEMID_TYPE)1201) == 1);
    CHECK(newItems.count((ITEMID_TYPE)1216) == 1);
    CHECK(newItems.at((ITEMID_TYPE)11299) == 0);
    CHECK(newItems.at((ITEMID_TYPE)204) == 65536);
    CHECK(newItems.at((ITEMID_TYPE)1848) == 64);
    CHECK(newItems.at(Multi(7600)) == 64);
    CHECK(newItems.at(Multi(16383)) == 64);
    CHECK(newItems.count(Multi(16384)) == 0);
    CHECK(newItems.count(Multi(65535)) == 0);
    CHECK(newItems.at(Multi(7605)) == 0);
    CHECK(newItems.at(ITEMID_NOTHING) == 0xFFFFFFFF);
    // doors 11, misc 2 more, floors 3, roof 16, walls 13 more, stairs 16 and 6 multis, ITEMID_NOTHING.
    CHECK(newItems.size() == 11 + 2 + 3 + 16 + 13 + 16 + 6 + 1);

    // No file at all: only ITEMID_NOTHING.
    const ValidItems none = NewValidItems({}, nullptr);
    CHECK(none.size() == 1);
    CHECK(none == OldLoadValidItems({}));
}

TEST_CASE("House design: what the txt reader reads differently from the old one")
{
    // Only files the clients don't ship differ; the old values are shown, not checked: they come from Str_ToU.
    auto oneDoor = [](const char* row) {
        HandMadeFiles hand;
        hand.Add("doors.txt", std::string("Int\tInt\tInt\tInt\tInt\nCategory\tPiece1\tPiece2\tPiece3\tFeatureMask\n") +
                                  row + "\n1\t300\t301\t302\t0\n");
        return hand;
    };

    SUBCASE("An empty cell is a cell: the old reader lost it, and ended the table there")
    {
        const HandMadeFiles hand = oneDoor("0\t100\t\t102\t64");
        const ValidItems oldItems = OldLoadValidItems(hand.files);
        const ValidItems newItems = NewValidItems(hand.files, nullptr);
        CHECK(oldItems.size() == 1);
        CHECK(newItems.at((ITEMID_TYPE)100) == 64);
        CHECK(newItems.at((ITEMID_TYPE)102) == 64);
        CHECK(newItems.at((ITEMID_TYPE)300) == 0);
        CHECK(newItems.size() == 6);
    }
    SUBCASE("A number is digits only")
    {
        const HandMadeFiles hand = oneDoor("0\t12a\t1.5\t0x1F\t64");
        const ValidItems oldItems = OldLoadValidItems(hand.files);
        const ValidItems newItems = NewValidItems(hand.files, nullptr);
        MESSAGE("the old reader: ", Differences(oldItems, newItems));
        CHECK(newItems.size() == 4);
        CHECK(newItems.count((ITEMID_TYPE)300) == 1);
    }
    SUBCASE("A FeatureMask that is not a number leaves the line out")
    {
        const HandMadeFiles hand = oneDoor("0\t100\t101\t102\tabc");
        const ValidItems oldItems = OldLoadValidItems(hand.files);
        const ValidItems newItems = NewValidItems(hand.files, nullptr);
        MESSAGE("the old reader: ", Differences(oldItems, newItems));
        CHECK(newItems.count((ITEMID_TYPE)100) == 0);
        CHECK(newItems.size() == 4);
    }
}

TEST_CASE("House design: housing.bin for the tables with no txt file")
{
    // housing.bin has doors, stairs and floors; the floors and walls have a txt file, broken for the walls.
    const std::unique_ptr<TempFile> uop =
        MultiCollectionWithHousing(HousingBin({{3, {1657, 1659}}, {1, {1848, 1849}}, {4, {1201}}}, 0x1));
    CUOMultiSource source;
    REQUIRE(source.OpenMultiCollection(uop->path().c_str()));

    HandMadeFiles hand;
    hand.Add("floors.txt", "Int\tInt\tInt\nCategory\tF1\tFeatureMask\n0\t1300\t128\n");
    hand.Add("walls.txt", "Int\tInt\tInt\nCategory\tSouth1\n0\t100\n");

    uofiles::HousingTables tables;
    const ValidItems items = NewValidItems(hand.files, &source, &tables);
    CHECK(items.at((ITEMID_TYPE)1657) == 0);                // mask 0x1: no expansion needed
    CHECK(items.at((ITEMID_TYPE)1659) == 0);
    CHECK(items.at((ITEMID_TYPE)1848) == 0);
    CHECK(items.at((ITEMID_TYPE)1849) == 0);
    CHECK(items.at(Multi(1848 + 5000)) == 0);
    CHECK(items.at((ITEMID_TYPE)1300) == 128);              // floors.txt, not housing.bin
    CHECK(items.count((ITEMID_TYPE)1201) == 0);
    CHECK(items.count((ITEMID_TYPE)100) == 0);              // walls.txt can't be read, and housing.bin is not used
    CHECK(items.size() == 7);
    CHECK(tables[uofiles::HousingTileType::door].present);
    CHECK(tables[uofiles::HousingTileType::door].pieces.at(0).line == 0);
    CHECK(tables[uofiles::HousingTileType::floor].pieces.at(0).line == 3);
    CHECK_FALSE(tables[uofiles::HousingTileType::wall].present);
    CHECK_FALSE(tables[uofiles::HousingTileType::roof].present);

    // A mask without 0x1 stays.
    const std::unique_ptr<TempFile> uop64 = MultiCollectionWithHousing(HousingBin({{3, {1657}}}, 0x40));
    REQUIRE(source.OpenMultiCollection(uop64->path().c_str()));
    CHECK(NewValidItems({}, &source).at((ITEMID_TYPE)1657) == 0x40);

    // A housing.bin that can't be decoded: nothing from it.
    std::vector<std::uint8_t> broken = HousingBin({{3, {1657}}}, 0x40);
    broken.pop_back();
    const std::unique_ptr<TempFile> uopBroken = MultiCollectionWithHousing(broken);
    REQUIRE(source.OpenMultiCollection(uopBroken->path().c_str()));
    CHECK(NewValidItems({}, &source).size() == 1);

    // No housing.bin, no MultiCollection.uop.
    source.Close();
    CHECK(NewValidItems({}, &source).size() == 1);
}

namespace
{

// The client directories with all seven txt files: UOFILES_CC_DIR, then UOFILES_HOUSING_DIRS.
std::vector<std::string> RealTextDirs()
{
    std::vector<std::string> dirs;
    const std::string cc = uofiles_test::env("UOFILES_CC_DIR");
    if (!cc.empty())
        dirs.push_back(cc);
    const std::string more = uofiles_test::env("UOFILES_HOUSING_DIRS");
    for (size_t start = 0; start < more.size();)
    {
        const size_t end = std::min(more.find(';', start), more.size());
        if (end > start)
            dirs.push_back(more.substr(start, end - start));
        start = end + 1;
    }
    return dirs;
}

TextFiles RealTextFiles(const std::string& dir)
{
    TextFiles files;
    for (const char* name : kTextFileNames)
    {
        const std::filesystem::path path = std::filesystem::path(dir) / name;
        std::error_code ec;
        if (std::filesystem::is_regular_file(path, ec))
            files[name] = path.string();
    }
    return files;
}

} // namespace

TEST_CASE("House design: the txt files of real clients, as the old reader read them")
{
    for (const std::string& dir : RealTextDirs())
    {
        CAPTURE(dir);
        const TextFiles files = RealTextFiles(dir);
        REQUIRE(files.size() == std::size(kTextFileNames));
        const ValidItems oldItems = OldLoadValidItems(files);
        const ValidItems newItems = NewValidItems(files, nullptr);
        CHECK_MESSAGE(newItems == oldItems, Differences(oldItems, newItems));
        MESSAGE(dir, ": ", newItems.size() - 1, " items");
    }
}

TEST_CASE("House design: housing.bin of a real Classic Client, against its txt files")
{
    const std::string dir = uofiles_test::env("UOFILES_CC_DIR");
    const std::string uopPath = uofiles_test::client_file("UOFILES_CC_DIR", "MultiCollection.uop");
    if (uopPath.empty())
        return;   // UOFILES_CC_DIR unset
    CUOMultiSource source;
    REQUIRE(source.OpenMultiCollection(uopPath.c_str()));
    const TextFiles files = RealTextFiles(dir);
    REQUIRE(files.size() == std::size(kTextFileNames));

    // With the txt files, housing.bin is not read.
    const ValidItems fromText = NewValidItems(files, nullptr);
    CHECK(NewValidItems(files, &source) == fromText);

    // From housing.bin only: every item is in the txt files, with the same mask; the txt files have a few more.
    const ValidItems fromBin = NewValidItems({}, &source);
    std::string sOnlyText;
    size_t uiOnlyText = 0;
    for (const auto& [id, uiMask] : fromBin)
    {
        const auto it = fromText.find(id);
        CHECK_MESSAGE(it != fromText.end(), "only in housing.bin: ", (uint)id);
        if (it != fromText.end())
            CHECK_MESSAGE(it->second == uiMask, "item ", (uint)id);
    }
    for (const auto& item : fromText)
    {
        if (fromBin.find(item.first) == fromBin.end())
        {
            ++uiOnlyText;
            sOnlyText += " " + std::to_string((uint)item.first);
        }
    }
    MESSAGE("items from the txt files ", fromText.size() - 1, ", from housing.bin ", fromBin.size() - 1,
            ", only in the txt files ", uiOnlyText, ":", sOnlyText);
    CHECK(uiOnlyText < 10);

    // One table from its txt file, the others from housing.bin.
    uofiles::HousingTables tables;
    NewValidItems({{"doors.txt", files.at("doors.txt")}}, &source, &tables);
    for (const uofiles::HousingTable& table : tables.tables)
        CHECK(table.present);
    CHECK(tables[uofiles::HousingTileType::door].pieces.at(0).line != 0);
    CHECK(tables[uofiles::HousingTileType::wall].pieces.at(0).line == 0);
}
