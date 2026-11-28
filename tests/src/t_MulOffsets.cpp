// The client files read at 64-bit offsets: CSFile::ReadAt, and through it the index entries, the data and the
//  terrain blocks of the MUL files past 2 and 4 GB. The big files are sparse: a few KB on the disk.
#include <doctest/doctest.h>
#include "../../src/common/CUOInstall.h"
#include "../../src/game/uo_files/CUOIndexRec.h"
#include "../../src/game/uo_files/CUOMapBlock.h"
#include "test_files.h"     // lib/uofiles/tests: the byte building and the temporary files, no reader
#include <cstdint>
#include <filesystem>
#include <ostream>
#include <string>
#include <utility>
#include <vector>
#ifdef _WIN32
#   include <winioctl.h>    // FSCTL_SET_SPARSE
#else
#   include <fcntl.h>
#   include <unistd.h>
#endif

using uofiles_test::Bytes;
using uofiles_test::TempFile;

namespace
{

// Writes the pieces (offset, bytes) into the file at path, which stays sparse between them. False when the file
//  can't be made sparse (the test is then skipped: on Windows a file that isn't sparse would take the gigabytes).
bool WriteSparse(const std::string& path, const std::vector<std::pair<std::uint64_t, std::vector<std::uint8_t>>>& pieces)
{
#ifdef _WIN32
    HANDLE hFile = ::CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE)
        return false;
    DWORD dwReturned = 0;
    bool fOk = (::DeviceIoControl(hFile, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &dwReturned, nullptr) != FALSE);
    for (const auto& [uiOffset, bytes] : pieces)
    {
        if (!fOk)
            break;
        LARGE_INTEGER position;
        position.QuadPart = static_cast<LONGLONG>(uiOffset);
        DWORD dwWritten = 0;
        fOk = (::SetFilePointerEx(hFile, position, nullptr, FILE_BEGIN) != FALSE) &&
            (::WriteFile(hFile, bytes.data(), static_cast<DWORD>(bytes.size()), &dwWritten, nullptr) != FALSE) &&
            (dwWritten == bytes.size());
    }
    ::CloseHandle(hFile);
    return fOk;
#else
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return false;
    bool fOk = true;
    for (const auto& [uiOffset, bytes] : pieces)
    {
        fOk = fOk && (::pwrite(fd, bytes.data(), bytes.size(), static_cast<off_t>(uiOffset)) ==
            static_cast<ssize_t>(bytes.size()));
    }
    ::close(fd);
    return fOk;
#endif
}

bool OpenCSFile(CSFile& file, const std::string& path)
{
    return file.Open(path.c_str(), OF_READ | OF_SHARE_DENY_WRITE);
}

// A terrain block by hand: 2 header words, then 64 cells of a word and a z.
Bytes TerrainBlock(std::uint32_t uiSeed)
{
    Bytes b;
    b.u16(uiSeed).u16(uiSeed + 1);
    for (int i = 0; i < UO_BLOCK_SIZE * UO_BLOCK_SIZE; ++i)
        b.u16(uiSeed * 3 + static_cast<std::uint32_t>(i)).u8(static_cast<std::uint32_t>(i * 2));
    return b;
}

// The packed fields are copied before the checks, which bind references to them (misaligned in the 3-byte cells).
void CheckTerrainBlock(const CUOMapBlock& block, std::uint32_t uiSeed)
{
    const word wID1 = block.m_wID1;
    const word wID2 = block.m_wID2;
    CHECK(wID1 == static_cast<word>(uiSeed));
    CHECK(wID2 == static_cast<word>(uiSeed + 1));
    for (int i = 0; i < UO_BLOCK_SIZE * UO_BLOCK_SIZE; ++i)
    {
        CAPTURE(i);
        const word wTerrain = block.m_Meter[i].m_wTerrainIndex;
        const int8 iZ = block.m_Meter[i].m_z;
        CHECK(wTerrain == static_cast<word>(uiSeed * 3 + static_cast<std::uint32_t>(i)));
        CHECK(iZ == static_cast<int8>(static_cast<std::uint8_t>(i * 2)));
    }
}

void CheckExtras(const CUOIndexRec& index, word wVal3, word wVal4)
{
    const word wGot3 = index.m_wVal3;
    const word wGot4 = index.m_wVal4;
    CHECK(wGot3 == wVal3);
    CHECK(wGot4 == wVal4);
}

constexpr std::uint64_t kPast2GB = 0x90000000u;                 // past INT_MAX, a dword still
constexpr std::uint64_t kPast4GB = 0x108000000ull;              // past a dword

} // namespace


TEST_CASE("CSFile::ReadAt: exactly the bytes asked, at any offset")
{
    TempFile temp(Bytes().data, ".bin");
    const std::vector<std::uint8_t> head{1, 2, 3, 4, 5, 6, 7, 8};
    const std::vector<std::uint8_t> tail{0xA1, 0xA2, 0xA3, 0xA4};
    if (!WriteSparse(temp.path(), {{0, head}, {kPast4GB, tail}}))
    {
        MESSAGE("Skipped: no sparse file in the temporary directory.");
        return;
    }
    CSFile file;
    REQUIRE(OpenCSFile(file, temp.path()));

    std::vector<std::uint8_t> got(4, 0xEE);
    REQUIRE(file.ReadAt(2, got.data(), 4));
    CHECK(got == std::vector<std::uint8_t>{3, 4, 5, 6});

    REQUIRE(file.ReadAt(kPast4GB, got.data(), 4));
    CHECK(got == tail);

    REQUIRE(file.ReadAt(kPast2GB, got.data(), 4));              // the hole between: zeros
    CHECK(got == std::vector<std::uint8_t>(4, 0));

    CHECK(file.ReadAt(kPast4GB + 4, got.data(), 0));            // nothing asked, at the end
    CHECK_FALSE(file.ReadAt(kPast4GB + 1, got.data(), 4));      // the file ends after 3 of them
    CHECK_FALSE(file.ReadAt(kPast4GB + 4, got.data(), 1));      // past the end

    file.Close();
    CHECK_FALSE(file.ReadAt(0, got.data(), 1));                 // closed (logged)
}

TEST_CASE("CUOInstall::ReadMulIndex and ReadMulData: index entries and data past 2 and 4 GB")
{
    // The index entries of ids 0x0C000000 and 0x16000000 are at 2.25 and 4.125 GiB.
    constexpr dword kId2GB = 0x0C000000u;
    constexpr dword kId4GB = 0x16000000u;
    static_assert(kId2GB * std::uint64_t{12} == kPast2GB && kId4GB * std::uint64_t{12} == kPast4GB);

    TempFile idxTemp(Bytes().data, ".idx");
    const Bytes entry2GB = Bytes().u32(0x90000010u).u32(8).u16(7).u16(9);
    const Bytes entry4GB = Bytes().u32(0x10u).u32(4).u16(1).u16(2);
    if (!WriteSparse(idxTemp.path(), {{0, Bytes().u32(0).u32(4).u32(0).data}, {kPast2GB, entry2GB.data},
                                      {kPast4GB, entry4GB.data}}))
    {
        MESSAGE("Skipped: no sparse file in the temporary directory.");
        return;
    }
    CSFile fileIdx;
    REQUIRE(OpenCSFile(fileIdx, idxTemp.path()));

    CUOIndexRec index{};
    REQUIRE(g_Install.ReadMulIndex(fileIdx, 0, index));
    CHECK(index.GetFileOffset() == 0);
    CHECK(index.GetBlockLength() == 4);

    REQUIRE(g_Install.ReadMulIndex(fileIdx, kId2GB, index));
    CHECK(index.GetFileOffset() == 0x90000010u);
    CHECK(index.GetBlockLength() == 8);
    CheckExtras(index, 7, 9);

    REQUIRE(g_Install.ReadMulIndex(fileIdx, kId4GB, index));
    CHECK(index.GetFileOffset() == 0x10u);
    CHECK(index.GetBlockLength() == 4);
    CheckExtras(index, 1, 2);

    CHECK_FALSE(g_Install.ReadMulIndex(fileIdx, kId2GB + 1, index));    // the hole: an entry without data
    CHECK_FALSE(g_Install.ReadMulIndex(fileIdx, kId4GB + 1, index));    // past the end

    // The data: 8 bytes at 2.25 GiB, the entry of kId2GB.
    TempFile mulTemp(Bytes().data, ".mul");
    const std::vector<std::uint8_t> data{0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
    REQUIRE(WriteSparse(mulTemp.path(), {{0, {0xC0, 0xC1, 0xC2, 0xC3}}, {0x90000010u, data}}));
    CSFile fileMul;
    REQUIRE(OpenCSFile(fileMul, mulTemp.path()));

    REQUIRE(g_Install.ReadMulIndex(fileIdx, kId2GB, index));
    std::vector<std::uint8_t> got(8, 0xEE);
    REQUIRE(g_Install.ReadMulData(fileMul, index, got.data()));
    CHECK(got == data);

    REQUIRE(g_Install.ReadMulIndex(fileIdx, 0, index));
    REQUIRE(g_Install.ReadMulData(fileMul, index, got.data()));
    CHECK(got[0] == 0xC0);
    CHECK(got[3] == 0xC3);

    index.SetupIndex(0x90000014u, 8);                                   // the file ends 4 bytes in
    CHECK_FALSE(g_Install.ReadMulData(fileMul, index, got.data()));
}

TEST_CASE("ReadMapMulBlock: terrain blocks past 2 and 4 GB, and no partial block")
{
    // The blocks 11000000 and 22000000 are at 2.01 and 4.02 GiB: in a map of 65528x65528 they are the blocks
    //  (1342, 7678) and (2685, 7165).
    constexpr uint kBlock2GB = 11000000;
    constexpr uint kBlock4GB = 22000000;
    constexpr std::uint64_t kBlockSize = 196;
    static_assert(kBlock2GB * kBlockSize > 0x7FFFFFFFu && kBlock4GB * kBlockSize > 0xFFFFFFFFu);

    TempFile mapTemp(Bytes().data, ".mul");
    if (!WriteSparse(mapTemp.path(), {{0, TerrainBlock(10).data}, {kBlock2GB * kBlockSize, TerrainBlock(20).data},
                                      {kBlock4GB * kBlockSize, TerrainBlock(40).data}}))
    {
        MESSAGE("Skipped: no sparse file in the temporary directory.");
        return;
    }
    CSFile fileMap;
    REQUIRE(OpenCSFile(fileMap, mapTemp.path()));

    CUOMapBlock block{};
    REQUIRE(ReadMapMulBlock(fileMap, 0, block));
    CheckTerrainBlock(block, 10);
    REQUIRE(ReadMapMulBlock(fileMap, kBlock2GB, block));
    CheckTerrainBlock(block, 20);
    REQUIRE(ReadMapMulBlock(fileMap, kBlock4GB, block));
    CheckTerrainBlock(block, 40);
    CHECK_FALSE(ReadMapMulBlock(fileMap, kBlock4GB + 1, block));       // past the end

    // A map file that ends inside its second block: that block is not read.
    TempFile shortTemp(Bytes().raw(TerrainBlock(50).data).raw(TerrainBlock(60).data).data, ".mul");
    std::filesystem::resize_file(shortTemp.path(), 196 + 100);
    CSFile fileShort;
    REQUIRE(OpenCSFile(fileShort, shortTemp.path()));
    REQUIRE(ReadMapMulBlock(fileShort, 0, block));
    CheckTerrainBlock(block, 50);
    CHECK_FALSE(ReadMapMulBlock(fileShort, 1, block));
}
