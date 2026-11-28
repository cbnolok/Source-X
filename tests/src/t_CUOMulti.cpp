// CUOMulti on hand-made files: the multi patches of verdata.mul, which CUOMulti::Load reads itself (CUOMultiSource
//  reads multi.mul and MultiCollection.uop), and the multi.mul record size CUOInstall::DetectMulVersions decides.
#include <doctest/doctest.h>
#include "../../src/common/CServerMap.h"
#include "../../src/common/CUOInstall.h"
#include "../../src/game/uo_files/CUOMultiItemRec.h"
#include "test_files.h"     // lib/uofiles/tests: the byte building and the temporary files, no reader
#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <ostream>
#include <string>
#include <vector>

using uofiles_test::Bytes;
using uofiles_test::TempFile;

namespace
{

constexpr std::uint32_t kMultiId = 0x64;

// A multi patch of verdata.mul: where its data is, and how long.
struct MultiPatch
{
    std::uint32_t id = kMultiId;
    std::uint32_t position = 0;
    std::uint32_t length = 0;
};

// verdata.mul: u32 count, then per patch u32 file, block, position, length, u16, u16 (20 bytes); data from
//  kVerDataDataStart. Each multi patch is given under file 0x0B, the id Sphere looked it up with, and 0x0E, the id of
//  multi.mul in verdata.mul, so that these tests don't depend on which one the lookup uses.
constexpr std::uint32_t kVerDataFileMultiSphere = 0x0B;
constexpr std::uint32_t kVerDataFileMulti = 0x0E;

std::uint32_t VerDataDataStart(size_t uiPatches)
{
    return static_cast<std::uint32_t>(4 + uiPatches * 2 * 20);
}

Bytes VerDataFile(const std::vector<MultiPatch>& patches, const Bytes& data)
{
    Bytes b;
    b.u32(static_cast<std::uint32_t>(patches.size() * 2));
    for (const MultiPatch& patch : patches)
    {
        for (std::uint32_t file : {kVerDataFileMultiSphere, kVerDataFileMulti})
            b.u32(file).u32(patch.id).u32(patch.position).u32(patch.length).u16(0).u16(0);
    }
    b.raw(data.data);
    return b;
}

// g_VerData and g_Install.m_File[VERFILE_VERDATA] from a hand-made verdata.mul, and the multi.mul record layout;
//  restored when it goes.
class VerDataInstall
{
public:
    VerDataInstall(const Bytes& verdata, VERFILE_FORMAT multiFormat) : m_file(verdata.data, ".mul")
    {
        REQUIRE_FALSE(g_Install.m_File[VERFILE_VERDATA].IsFileOpen());
        REQUIRE(g_VerData.GetCount() == 0);
        REQUIRE(g_Install.m_File[VERFILE_VERDATA].Open(m_file.path().c_str(), OF_READ | OF_SHARE_DENY_WRITE));
        m_oldFormat = g_Install.m_FileFormat[VERFILE_MULTIIDX];
        g_Install.m_FileFormat[VERFILE_MULTIIDX] = multiFormat;
        g_VerData.Load(g_Install.m_File[VERFILE_VERDATA]);
    }
    ~VerDataInstall()
    {
        g_VerData.Unload();
        g_Install.m_File[VERFILE_VERDATA].Close();
        g_Install.m_FileFormat[VERFILE_MULTIIDX] = m_oldFormat;
    }
    VerDataInstall(const VerDataInstall&) = delete;
    VerDataInstall& operator=(const VerDataInstall&) = delete;

private:
    TempFile m_file;
    VERFILE_FORMAT m_oldFormat = VERFORMAT_ORIGINAL;
};

} // namespace

TEST_CASE("CUOMulti: a verdata.mul multi patch that can't be read has no components")
{
    for (VERFILE_FORMAT format : {VERFORMAT_HIGHSEAS, VERFORMAT_ORIGINAL})
    {
        CAPTURE(format);
        // The 48 bytes of the patch start past the end of verdata.mul.
        const VerDataInstall install(VerDataFile({{kMultiId, 4000, 48}}, Bytes()), format);
        const CUOMulti multi(static_cast<MULTI_TYPE>(kMultiId));
        CHECK(multi.GetItemCount() == 0);
    }
}

TEST_CASE("CUOMulti: a verdata.mul multi patch is read in whole records")
{
    struct Case
    {
        VERFILE_FORMAT format;
        std::uint32_t uiRecords;    // The whole records of the patch.
        std::uint32_t uiExtra;      // The bytes after them.
    };
    // 16-byte records: 1 and 4 bytes (20 bytes, as a High Seas entry of 20), 2 and none. 12-byte records: 1 and 11
    //  bytes, 2 and none.
    for (const Case& c : {Case{VERFORMAT_HIGHSEAS, 1, 4}, Case{VERFORMAT_HIGHSEAS, 2, 0},
                          Case{VERFORMAT_ORIGINAL, 1, 11}, Case{VERFORMAT_ORIGINAL, 2, 0}})
    {
        const bool fHighSeas = (c.format == VERFORMAT_HIGHSEAS);
        CAPTURE(c.format);
        CAPTURE(c.uiRecords);
        CAPTURE(c.uiExtra);
        Bytes data;
        for (std::uint32_t i = 0; i < c.uiRecords; ++i)
        {
            data.u16(0x0400 + i).i16(-2 - (int)i).i16(3).i16(-4).u32(1 - i);
            if (fHighSeas)
                data.u32(i);
        }
        for (std::uint32_t i = 0; i < c.uiExtra; ++i)
            data.u8(0xA0 + i);
        const VerDataInstall install(VerDataFile({{kMultiId, VerDataDataStart(1), (std::uint32_t)data.size()}}, data),
                                     c.format);
        const CUOMulti multi(static_cast<MULTI_TYPE>(kMultiId));
        REQUIRE(multi.GetItemCount() == c.uiRecords);
        for (std::uint32_t i = 0; i < c.uiRecords; ++i)
        {
            const CUOMultiItemRec_HS* pItem = multi.GetItem(i);
            CHECK(pItem->m_wTileID == 0x0400 + i);
            CHECK(pItem->m_dx == -2 - (int)i);
            CHECK(pItem->m_dy == 3);
            CHECK(pItem->m_dz == -4);
            CHECK(pItem->m_visible == 1 - i);
            CHECK(pItem->m_shipAccess == (fHighSeas ? i : 0u));
        }
    }
}

TEST_CASE("CUOInstall::DetectMulVersions: the multi.mul record size from every multi.idx entry")
{
    struct Case
    {
        const char* name;
        std::vector<std::array<std::uint32_t, 2>> entries;  // offset, length
        VERFILE_FORMAT expected;
    };
    constexpr std::uint32_t kNone = 0xFFFFFFFFu;
    const Case cases[] = {
        // Decided by the entries.
        {"16-byte records, the first multi empty", {{kNone, 0}, {0, 32}, {32, 16}}, VERFORMAT_HIGHSEAS},
        {"12-byte records, the first multi of 48 bytes", {{0, 48}, {48, 24}, {72, 12}}, VERFORMAT_ORIGINAL},
        {"16-byte records", {{0, 32}, {32, 16}}, VERFORMAT_HIGHSEAS},
        {"12-byte records", {{0, 24}, {24, 12}}, VERFORMAT_ORIGINAL},
        {"16-byte records, a verdata mark", {{0, 0x80000020u}, {32, 16}}, VERFORMAT_HIGHSEAS},
        // Undecided: the first entry decides, as before.
        {"multiples of 48 only, the first one", {{0, 48}, {48, 96}}, VERFORMAT_HIGHSEAS},
        {"16 and 12 bytes, the first of 16", {{0, 16}, {16, 12}}, VERFORMAT_HIGHSEAS},
        {"12 and 16 bytes, the first of 12", {{0, 12}, {12, 16}}, VERFORMAT_ORIGINAL},
        {"no data", {{kNone, 0}, {kNone, 0}}, VERFORMAT_ORIGINAL},
        {"empty", {}, VERFORMAT_ORIGINAL},
    };

    VERFILE_FORMAT oldFormats[VERFILE_QTY];
    std::copy(std::begin(g_Install.m_FileFormat), std::end(g_Install.m_FileFormat), std::begin(oldFormats));
    REQUIRE_FALSE(g_Install.m_File[VERFILE_MULTIIDX].IsFileOpen());
    REQUIRE_FALSE(g_Install.m_File[VERFILE_TILEDATA].IsFileOpen());
    for (const Case& c : cases)
    {
        const std::string sName(c.name);
        CAPTURE(sName);
        Bytes idx;
        for (const auto& entry : c.entries)
            idx.u32(entry[0]).u32(entry[1]).u32(0);
        const TempFile idxFile(idx.data, ".idx");
        REQUIRE(g_Install.m_File[VERFILE_MULTIIDX].Open(idxFile.path().c_str(), OF_READ | OF_SHARE_DENY_WRITE));
        g_Install.DetectMulVersions();
        g_Install.m_File[VERFILE_MULTIIDX].Close();
        CHECK(g_Install.m_FileFormat[VERFILE_MULTIIDX] == c.expected);
    }
    std::copy(std::begin(oldFormats), std::end(oldFormats), std::begin(g_Install.m_FileFormat));
}
