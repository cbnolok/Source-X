// CUOMulti on hand-made files: the multi patches of verdata.mul, which CUOMulti::Load reads itself (CUOMultiSource
//  reads multi.mul and MultiCollection.uop).
#include <doctest/doctest.h>
#include "../../src/common/CServerMap.h"
#include "../../src/common/CUOInstall.h"
#include "../../src/game/uo_files/CUOMultiItemRec.h"
#include "test_files.h"     // lib/uofiles/tests: the byte building and the temporary files, no reader
#include <cstdint>
#include <ostream>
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
