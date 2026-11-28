// verdata.mul: the patch index read by CVerDataMul, looked up with Sphere's file types.
#include <doctest/doctest.h>
#include "../../src/common/CUOInstall.h"
#include "../../src/game/uo_files/CUOIndexRec.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ostream>
#include <string>
#include <system_error>
#include <vector>

namespace
{

struct VerDataEntry
{
    std::uint32_t file;     // the verdata file id
    std::uint32_t block;
    std::uint32_t position;
    std::uint32_t length;
    std::uint16_t extra1;
    std::uint16_t extra2;
};

// A verdata.mul by hand, in the temporary directory and removed with the object: a u32 count, then per entry the
//  u32 file id, block, position and length, and two u16 extras, little-endian.
class VerDataFile
{
public:
    explicit VerDataFile(const std::vector<VerDataEntry>& entries)
    {
        static std::atomic<unsigned> counter{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        m_path = (std::filesystem::temp_directory_path() /
            ("sphere_test_verdata_" + std::to_string(stamp) + "_" + std::to_string(counter.fetch_add(1)) + ".mul")).string();

        std::vector<char> bytes;
        auto u16 = [&bytes](std::uint32_t value) {
            bytes.push_back(static_cast<char>(value & 0xFFu));
            bytes.push_back(static_cast<char>((value >> 8u) & 0xFFu));
        };
        auto u32 = [&u16](std::uint32_t value) {
            u16(value & 0xFFFFu);
            u16(value >> 16u);
        };
        u32(static_cast<std::uint32_t>(entries.size()));
        for (const VerDataEntry& entry : entries)
        {
            u32(entry.file);
            u32(entry.block);
            u32(entry.position);
            u32(entry.length);
            u16(entry.extra1);
            u16(entry.extra2);
        }
        std::ofstream out(m_path, std::ios::binary);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    ~VerDataFile()
    {
        std::error_code ignored;
        std::filesystem::remove(m_path, ignored);
    }
    VerDataFile(const VerDataFile&) = delete;
    VerDataFile& operator=(const VerDataFile&) = delete;

    const std::string& path() const noexcept { return m_path; }

private:
    std::string m_path;
};

// The packed fields are copied before the checks, which bind references to them.
void CheckExtras(const CUOIndexRec& index, word wVal3, word wVal4)
{
    const word wGot3 = index.m_wVal3;
    const word wGot4 = index.m_wVal4;
    CHECK(wGot3 == wVal3);
    CHECK(wGot4 == wVal4);
}

} // namespace


TEST_CASE("CVerDataMul::FindVerDataBlock: the verdata.mul file ids of Sphere's file types")
{
    // The verdata file ids (UO SDK; uocf, classic/verdata.rs): map 0, staidx 1, statics 2, artidx 3, art 4,
    //  anim.idx 5, anim.mul 6, soundidx 7, sound 8, texidx 9, texmaps 10, gumpidx 11, gumpart 12, multi.idx 13,
    //  multi.mul 14, skills.idx 15, skills.mul 16, tiledata 30, animdata 31, hues 32.
    VerDataFile file({
        {14, 0x64, 0x100, 32, 0, 0},        // multi 0x64
        {11, 0x65, 0x200, 16, 3, 4},        // gump index entry 0x65, not a multi
        {4, 0x10, 0x300, 8, 5, 6},          // art 0x10
        {30, 7, 0x400, 836, 0, 0},          // tiledata block 7
        {0, 5, 0x500, 196, 0, 0},           // map0 block 5
        {2, 6, 0x600, 7, 0, 0},             // statics0 block 6
    });
    CSFile csfile;
    REQUIRE(csfile.Open(file.path().c_str(), OF_READ | OF_SHARE_DENY_WRITE));
    CVerDataMul verdata;
    verdata.Load(csfile);
    REQUIRE(verdata.GetCount() == 6);

    CUOIndexRec index{};
    REQUIRE(verdata.FindVerDataBlock(VERFILE_MULTI, 0x64, index));
    CHECK(index.GetFileOffset() == 0x100);
    CHECK(index.GetBlockLength() == 32);
    CHECK(index.IsVerData());
    CHECK_FALSE(verdata.FindVerDataBlock(VERFILE_MULTI, 0x65, index));     // the gump index entry
    CHECK_FALSE(verdata.FindVerDataBlock(VERFILE_MULTIIDX, 0x64, index));

    REQUIRE(verdata.FindVerDataBlock(VERFILE_GUMPIDX, 0x65, index));
    CHECK(index.GetFileOffset() == 0x200);
    CHECK(index.GetBlockLength() == 16);
    CheckExtras(index, 3, 4);

    REQUIRE(verdata.FindVerDataBlock(VERFILE_ART, 0x10, index));
    CHECK(index.GetFileOffset() == 0x300);
    CheckExtras(index, 5, 6);
    CHECK_FALSE(verdata.FindVerDataBlock(VERFILE_ARTIDX, 0x10, index));

    REQUIRE(verdata.FindVerDataBlock(VERFILE_TILEDATA, 7, index));
    CHECK(index.GetFileOffset() == 0x400);
    CHECK(index.GetBlockLength() == 836);

    REQUIRE(verdata.FindVerDataBlock(VERFILE_MAP, 5, index));
    CHECK(index.GetFileOffset() == 0x500);
    REQUIRE(verdata.FindVerDataBlock(VERFILE_STATICS, 6, index));
    CHECK(index.GetFileOffset() == 0x600);
    CHECK_FALSE(verdata.FindVerDataBlock(VERFILE_STAIDX, 6, index));
}

TEST_CASE("CVerDataMul: the patches of hues.mul and of map0.mul sorted and found together")
{
    // The sort index of a patch is (file id + 1) << 26 | block: from 0x84000000 for hues.mul (32), from 0x04000000
    //  for map0.mul (0). The difference of hues block 10 and map block 6 is 0x80000004, past an int. In this order,
    //  an int comparison left the tiledata patch where the lookup doesn't reach it.
    VerDataFile file({
        {30, 7, 0x100, 836, 0, 0},          // tiledata block 7
        {0, 6, 0x200, 196, 0, 0},           // map0 block 6
        {32, 10, 0x300, 4, 0, 0},           // hues block 10
        {32, 11, 0x400, 4, 0, 0},           // hues block 11
    });
    CSFile csfile;
    REQUIRE(csfile.Open(file.path().c_str(), OF_READ | OF_SHARE_DENY_WRITE));
    CVerDataMul verdata;
    REQUIRE_NOTHROW(verdata.Load(csfile));      // Debug builds check the order, and throw
    REQUIRE(verdata.GetCount() == 4);
    for (size_t i = 0; i + 1 < verdata.GetCount(); ++i)
    {
        CAPTURE(i);
        CHECK(verdata.GetEntry(i)->GetIndex() < verdata.GetEntry(i + 1)->GetIndex());
    }

    struct Lookup
    {
        VERFILE_TYPE type;
        dword block;
        dword position;
    };
    const Lookup lookups[] = {
        {VERFILE_TILEDATA, 7, 0x100}, {VERFILE_MAP, 6, 0x200}, {VERFILE_HUES, 10, 0x300}, {VERFILE_HUES, 11, 0x400},
    };
    for (const Lookup& lookup : lookups)
    {
        const int iType = lookup.type;
        CAPTURE(iType);
        CAPTURE(lookup.block);
        CUOIndexRec index{};
        REQUIRE(verdata.FindVerDataBlock(lookup.type, lookup.block, index));
        CHECK(index.GetFileOffset() == lookup.position);
    }
}
