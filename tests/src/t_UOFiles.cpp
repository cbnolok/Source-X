// Sphere-side tests of the uofiles library (lib/uofiles): the library against Sphere's own readers.
#include <doctest/doctest.h>
#include "../../src/common/CUOInstall.h"
#include "../../src/common/CUOMultiSource.h"
#include "../../src/game/uo_files/CUOMapBlock.h"
#include "../../src/game/uo_files/CUOMultiItemRec.h"
#include "test_files.h"     // lib/uofiles/tests: the byte building and the temporary files, no reader
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <ostream>
#include <string>
#include <vector>
#include <uofiles/map.h>
#include <uofiles/uop_hash.h>

using uofiles_test::Bytes;
using uofiles_test::TempFile;

namespace
{

// CUOMulti::Load as it was before uofiles (22-11-2026), copied as is but for the files: the given ones instead
//  of g_Install's, and no verdata (CUOMulti still reads the verdata patches this way). It is the oracle of the
//  multis read from multi.mul.
uint OldMultiLoad(CSFile& fileIdx, CSFile& fileMul, VERFILE_FORMAT format, MULTI_TYPE id,
                  std::unique_ptr<CUOMultiItemRec_HS[]>& pItemsOut)
{
	CUOIndexRec Index;
	if (!g_Install.ReadMulIndex(fileIdx, id, Index))
		return 0;

	uint m_iItemQty = 0;
	CUOMultiItemRec_HS* m_pItems = nullptr;
	switch (format)
	{
	case VERFORMAT_HIGHSEAS: // high seas multi format (CUOMultiItemRec_HS)
		m_iItemQty = (uint)(Index.GetBlockLength() / sizeof(CUOMultiItemRec_HS));
		m_pItems = new CUOMultiItemRec_HS[m_iItemQty];
		pItemsOut.reset(m_pItems);
		ASSERT(m_pItems);

		ASSERT((sizeof(m_pItems[0]) * m_iItemQty) >= Index.GetBlockLength());
		if (!g_Install.ReadMulData(fileMul, Index, static_cast <CUOMultiItemRec_HS *>(m_pItems)))
			return 0;
		break;

	case VERFORMAT_ORIGINAL: // old format (CUOMultiItemRec)
	default:
		m_iItemQty = (uint)(Index.GetBlockLength() / sizeof(CUOMultiItemRec));
		m_pItems = new CUOMultiItemRec_HS[m_iItemQty];
		pItemsOut.reset(m_pItems);
		ASSERT(m_pItems);

		CUOMultiItemRec* pItems = new CUOMultiItemRec[m_iItemQty];
		ASSERT((sizeof(pItems[0]) * m_iItemQty) >= Index.GetBlockLength());
		if (!g_Install.ReadMulData(fileMul, Index, static_cast <CUOMultiItemRec *>(pItems)))
		{
			delete[] pItems;
			return 0;
		}

		// copy to new format
		for (uint i = 0; i < m_iItemQty; ++i)
		{
			m_pItems[i].m_wTileID = pItems[i].m_wTileID;
			m_pItems[i].m_dx = pItems[i].m_dx;
			m_pItems[i].m_dy = pItems[i].m_dy;
			m_pItems[i].m_dz = pItems[i].m_dz;
			m_pItems[i].m_visible = pItems[i].m_visible;
			m_pItems[i].m_shipAccess = 0;
		}

		delete[] pItems;
		break;
	}
	return m_iItemQty;
}

struct NewMulti
{
    std::unique_ptr<CUOMultiItemRec_HS[]> pItems;
    uint uiQty = 0;
    CUOMultiSource::Result result;
};

NewMulti NewMultiLoad(const CUOMultiSource& source, MULTI_TYPE id)
{
    NewMulti multi;
    CUOMultiItemRec_HS* pItems = nullptr;
    multi.result = source.Read(id, &pItems, &multi.uiQty);
    multi.pItems.reset(pItems);
    return multi;
}

bool SameItems(const CUOMultiItemRec_HS* pA, const CUOMultiItemRec_HS* pB, uint uiQty)
{
    return (uiQty == 0) || (memcmp(pA, pB, uiQty * sizeof(CUOMultiItemRec_HS)) == 0);
}

bool OpenCSFile(CSFile& file, const std::string& path)
{
    return file.Open(path.c_str(), OF_READ | OF_SHARE_DENY_WRITE);
}

// A MultiCollection entry (uocf, classic/multis/multi_collection.rs): u32 id, u32 count, then per part u16 tile,
//  i16 x, y, z, u8 not_drawn, u8 flag2, u32 string count (0 here).
Bytes CollectionEntry(std::uint32_t id, const std::vector<std::array<int, 6>>& parts)
{
    Bytes b;
    b.u32(id).u32(static_cast<std::uint32_t>(parts.size()));
    for (const auto& p : parts)
        b.u16(static_cast<std::uint32_t>(p[0])).i16(p[1]).i16(p[2]).i16(p[3]).u8(static_cast<std::uint32_t>(p[4]))
            .u8(static_cast<std::uint32_t>(p[5])).u32(0);
    return b;
}

uofiles_test::UopSlot CollectionSlot(std::uint64_t hash, const Bytes& entry)
{
    uofiles_test::UopSlot slot;
    slot.hash = hash;
    slot.stored = uofiles_test::zlib_compress(entry.data);
    slot.size = static_cast<std::uint32_t>(entry.size());
    slot.compression = 1;
    return slot;
}

// From the entry table of the 2024 Classic Client MultiCollection.uop (each payload starts with its multi id).
constexpr std::uint64_t kHash2 = 0x7CCF0BF9440297A6ull;   // build/multicollection/000002.bin
constexpr std::uint64_t kHash4 = 0x002A827038591AFAull;   // build/multicollection/000004.bin
constexpr std::uint64_t kHash5 = 0x58E78434C73162BAull;   // build/multicollection/000005.bin

} // namespace

TEST_CASE("CUOMultiSource: multi.mul as Sphere read it, MultiCollection.uop for the multis it lacks")
{
    // multi.mul, 16-byte records: multi 0 (2 records), 2 (1 record), 3 (runs past the end of the file).
    Bytes mul;
    mul.u16(0x0400).i16(0).i16(0).i16(0).u32(1).u32(0);
    mul.u16(0x0401).i16(-1).i16(2).i16(-3).u32(0).u32(1);
    mul.u16(0x0402).i16(5).i16(6).i16(7).u32(1).u32(0);
    Bytes idx;
    idx.u32(0).u32(32).u32(0);
    idx.u32(0xFFFFFFFFu).u32(0).u32(0);
    idx.u32(32).u32(16).u32(0);
    idx.u32(32).u32(48).u32(0);
    TempFile idxFile(idx.data, ".idx");
    TempFile mulFile(mul.data, ".mul");
    // MultiCollection.uop: multi 2 (never read: multi.mul has it), 4 and a malformed 5 (a byte after its part).
    Bytes bad = CollectionEntry(5, {{1, 0, 0, 0, 0, 0}});
    bad.u8(0);
    TempFile uopFile(uofiles_test::make_uop(5, {CollectionSlot(kHash2, CollectionEntry(2, {{0x999, 1, 1, 1, 0, 0}})),
                                                CollectionSlot(kHash4, CollectionEntry(4, {{0x0500, -4, 4, 9, 1, 1},
                                                                                           {0x0501, 0, 0, 0, 0, 0}})),
                                                CollectionSlot(kHash5, bad)},
                                             8));

    CUOMultiSource source;
    REQUIRE(source.OpenMul(idxFile.path().c_str(), mulFile.path().c_str(), VERFORMAT_HIGHSEAS));
    REQUIRE(source.OpenMultiCollection(uopFile.path().c_str()));
    CHECK(source.GetMultiCollectionCount() == 3);
    CSFile csIdx, csMul;
    REQUIRE(OpenCSFile(csIdx, idxFile.path()));
    REQUIRE(OpenCSFile(csMul, mulFile.path()));

    for (MULTI_TYPE id : {MULTI_TYPE(0), MULTI_TYPE(2)})
    {
        CAPTURE(id);
        std::unique_ptr<CUOMultiItemRec_HS[]> pOld;
        const uint uiOld = OldMultiLoad(csIdx, csMul, VERFORMAT_HIGHSEAS, id, pOld);
        const NewMulti multi = NewMultiLoad(source, id);
        CHECK(multi.result.source == CUOMultiSource::Source::Mul);
        CHECK_FALSE(multi.result.fFailed);
        REQUIRE(multi.uiQty == uiOld);
        CHECK(SameItems(multi.pItems.get(), pOld.get(), uiOld));
    }
    const NewMulti multi0 = NewMultiLoad(source, 0);
    REQUIRE(multi0.uiQty == 2);
    CHECK(multi0.pItems[1].m_wTileID == 0x0401);
    CHECK(multi0.pItems[1].m_dx == -1);
    CHECK(multi0.pItems[1].m_dz == -3);
    CHECK(multi0.pItems[1].m_visible == 0);
    CHECK(multi0.pItems[1].m_shipAccess == 1);

    // Multi 4 is only in MultiCollection.uop: not_drawn 1 -> m_visible 0, flag2 -> m_shipAccess.
    const NewMulti multi4 = NewMultiLoad(source, 4);
    CHECK(multi4.result.source == CUOMultiSource::Source::MultiCollection);
    REQUIRE(multi4.uiQty == 2);
    CHECK(multi4.pItems[0].m_wTileID == 0x0500);
    CHECK(multi4.pItems[0].m_dx == -4);
    CHECK(multi4.pItems[0].m_dy == 4);
    CHECK(multi4.pItems[0].m_dz == 9);
    CHECK(multi4.pItems[0].m_visible == 0);
    CHECK(multi4.pItems[0].m_shipAccess == 1);
    CHECK(multi4.pItems[1].m_wTileID == 0x0501);
    CHECK(multi4.pItems[1].m_visible == 1);
    CHECK(multi4.pItems[1].m_shipAccess == 0);

    // No file has multi 1 (no data in multi.idx) or 6 (past multi.idx).
    for (MULTI_TYPE id : {MULTI_TYPE(1), MULTI_TYPE(6), MULTI_TYPE(MULTI_QTY - 1)})
    {
        CAPTURE(id);
        const NewMulti multi = NewMultiLoad(source, id);
        CHECK(multi.result.source == CUOMultiSource::Source::None);
        CHECK(multi.uiQty == 0);
        CHECK(multi.pItems == nullptr);
    }

    // A malformed MultiCollection entry: nothing read.
    const NewMulti multi5 = NewMultiLoad(source, 5);
    CHECK(multi5.result.source == CUOMultiSource::Source::MultiCollection);
    CHECK(multi5.result.fFailed);
    CHECK(multi5.uiQty == 0);
    CHECK(multi5.pItems == nullptr);

    // multi.mul can't be read: the count of the index entry is kept, as CUOMulti::Load did, with zeroed components.
    const NewMulti multi3 = NewMultiLoad(source, 3);
    CHECK(multi3.result.source == CUOMultiSource::Source::Mul);
    CHECK(multi3.result.fFailed);
    REQUIRE(multi3.uiQty == 3);
    for (uint i = 0; i < multi3.uiQty; ++i)
        CHECK(multi3.pItems[i].m_wTileID == 0);

    // Without multi.mul, MultiCollection.uop has multi 2.
    source.Close();
    CHECK_FALSE(source.IsMulOpen());
    CHECK_FALSE(source.IsMultiCollectionOpen());
    REQUIRE(source.OpenMultiCollection(uopFile.path().c_str()));
    const NewMulti multi2 = NewMultiLoad(source, 2);
    CHECK(multi2.result.source == CUOMultiSource::Source::MultiCollection);
    REQUIRE(multi2.uiQty == 1);
    CHECK(multi2.pItems[0].m_wTileID == 0x999);
    CHECK(source.GetMulIndexEntry(2) == nullptr);
}

TEST_CASE("CUOMultiSource: 12-byte multi.mul records as Sphere read them")
{
    Bytes mul;
    mul.u16(0x0100).i16(1).i16(2).i16(3).u32(1);
    mul.u16(0x0101).i16(-1).i16(-2).i16(-3).u32(0);
    mul.u16(0x0102).i16(0).i16(0).i16(100).u32(1);
    Bytes idx;
    idx.u32(0).u32(24).u32(0);
    idx.u32(24).u32(12).u32(0);
    TempFile idxFile(idx.data, ".idx");
    TempFile mulFile(mul.data, ".mul");

    CUOMultiSource source;
    REQUIRE(source.OpenMul(idxFile.path().c_str(), mulFile.path().c_str(), VERFORMAT_ORIGINAL));
    CSFile csIdx, csMul;
    REQUIRE(OpenCSFile(csIdx, idxFile.path()));
    REQUIRE(OpenCSFile(csMul, mulFile.path()));
    for (MULTI_TYPE id : {MULTI_TYPE(0), MULTI_TYPE(1)})
    {
        CAPTURE(id);
        std::unique_ptr<CUOMultiItemRec_HS[]> pOld;
        const uint uiOld = OldMultiLoad(csIdx, csMul, VERFORMAT_ORIGINAL, id, pOld);
        const NewMulti multi = NewMultiLoad(source, id);
        REQUIRE(multi.uiQty == uiOld);
        CHECK(SameItems(multi.pItems.get(), pOld.get(), uiOld));
    }
    const NewMulti multi1 = NewMultiLoad(source, 1);
    REQUIRE(multi1.uiQty == 1);
    CHECK(multi1.pItems[0].m_wTileID == 0x0102);
    CHECK(multi1.pItems[0].m_dz == 100);
    CHECK(multi1.pItems[0].m_visible == 1);
    CHECK(multi1.pItems[0].m_shipAccess == 0);
}

TEST_CASE("CUOMultiSource: a real Classic Client, against the multi.mul reader it replaces")
{
    // Gated by UOFILES_CC_DIR (a Classic Client with multi.idx/multi.mul and MultiCollection.uop).
    const std::string idxPath = uofiles_test::client_file("UOFILES_CC_DIR", "multi.idx");
    if (idxPath.empty())
        return;
    const std::string mulPath = uofiles_test::client_file("UOFILES_CC_DIR", "multi.mul");
    const std::string uopPath = uofiles_test::client_file("UOFILES_CC_DIR", "MultiCollection.uop");

    CSFile csIdx, csMul;
    REQUIRE(OpenCSFile(csIdx, idxPath));
    REQUIRE(OpenCSFile(csMul, mulPath));
    // The layout as CUOInstall::DetectMulVersions decides it: the length of the first entry.
    CUOIndexRec index0;
    const VERFILE_FORMAT format = (g_Install.ReadMulIndex(csIdx, 0, index0) &&
                                   (index0.GetBlockLength() % sizeof(CUOMultiItemRec_HS)) == 0) ?
        VERFORMAT_HIGHSEAS : VERFORMAT_ORIGINAL;
    CHECK(format == VERFORMAT_HIGHSEAS);

    CUOMultiSource source;
    REQUIRE(source.OpenMul(idxPath.c_str(), mulPath.c_str(), format));
    REQUIRE(source.OpenMultiCollection(uopPath.c_str()));

    uint uiFromMul = 0, uiFromCollection = 0, uiItems = 0;
    for (uint id = 0; id < MULTI_QTY; ++id)
    {
        CAPTURE(id);
        std::unique_ptr<CUOMultiItemRec_HS[]> pOld;
        const uint uiOld = OldMultiLoad(csIdx, csMul, format, MULTI_TYPE(id), pOld);
        const NewMulti multi = NewMultiLoad(source, MULTI_TYPE(id));
        CHECK_FALSE(multi.result.fFailed);
        if (uiOld != 0)
        {
            // Every multi of multi.mul is read as before.
            ++uiFromMul;
            CHECK(multi.result.source == CUOMultiSource::Source::Mul);
            REQUIRE(multi.uiQty == uiOld);
            CHECK(SameItems(multi.pItems.get(), pOld.get(), uiOld));
        }
        else if (multi.result.source == CUOMultiSource::Source::MultiCollection)
        {
            ++uiFromCollection;
            CHECK(multi.uiQty > 0);
        }
        else
        {
            CHECK(multi.uiQty == 0);
        }
        uiItems += multi.uiQty;
    }
    MESSAGE("multis read from multi.mul: ", uiFromMul, ", from MultiCollection.uop: ", uiFromCollection,
            ", components: ", uiItems);
    CHECK(uiFromMul > 0);
    CHECK(uiFromCollection > 0);    // The 2024 and later clients add multis to MultiCollection.uop only.
}

TEST_CASE("CUOMultiSource: load time of the multis of a real Classic Client, old reader against new")
{
    // Gated by UOFILES_CC_DIR and UOFILES_BENCH (the number of rounds; the best one is reported). Each round loads
    //  every multi id (0 to MULTI_QTY - 1, as many lookups miss), then only the ids with data in multi.idx.
    const std::string idxPath = uofiles_test::client_file("UOFILES_CC_DIR", "multi.idx");
    const std::string rounds_text = uofiles_test::env("UOFILES_BENCH");
    if (idxPath.empty() || rounds_text.empty())
        return;
    const int iRounds = std::max(1, std::atoi(rounds_text.c_str()));
    const std::string mulPath = uofiles_test::client_file("UOFILES_CC_DIR", "multi.mul");

    std::vector<MULTI_TYPE> withData;
    {
        CUOMultiSource source;
        REQUIRE(source.OpenMul(idxPath.c_str(), mulPath.c_str(), VERFORMAT_HIGHSEAS));
        for (uint id = 0; id < MULTI_QTY; ++id)
        {
            const uofiles::MulIndexEntry* pEntry = source.GetMulIndexEntry(MULTI_TYPE(id));
            if (pEntry && pEntry->has_data())
                withData.push_back(MULTI_TYPE(id));
        }
    }
    std::vector<MULTI_TYPE> all(MULTI_QTY);
    for (uint id = 0; id < MULTI_QTY; ++id)
        all[id] = MULTI_TYPE(id);

    using clock = std::chrono::steady_clock;
    const auto ms = [](clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
    double dOld[2] = {1e30, 1e30}, dNew[2] = {1e30, 1e30}, dOpenOld = 1e30, dOpenNew = 1e30;
    uint uiChecksumOld = 0, uiChecksumNew = 0;
    for (int round = 0; round < iRounds; ++round)
    {
        for (int pass = 0; pass < 2; ++pass)
        {
            const std::vector<MULTI_TYPE>& ids = (pass == 0) ? all : withData;
            {
                const auto open = clock::now();
                CSFile csIdx, csMul;
                REQUIRE(OpenCSFile(csIdx, idxPath));
                REQUIRE(OpenCSFile(csMul, mulPath));
                const auto start = clock::now();
                dOpenOld = std::min(dOpenOld, ms(start - open));
                for (MULTI_TYPE id : ids)
                {
                    std::unique_ptr<CUOMultiItemRec_HS[]> pOld;
                    uiChecksumOld += OldMultiLoad(csIdx, csMul, VERFORMAT_HIGHSEAS, id, pOld);
                }
                dOld[pass] = std::min(dOld[pass], ms(clock::now() - start));
            }
            {
                const auto open = clock::now();
                CUOMultiSource source;
                REQUIRE(source.OpenMul(idxPath.c_str(), mulPath.c_str(), VERFORMAT_HIGHSEAS));
                const auto start = clock::now();
                dOpenNew = std::min(dOpenNew, ms(start - open));
                for (MULTI_TYPE id : ids)
                    uiChecksumNew += NewMultiLoad(source, id).uiQty;
                dNew[pass] = std::min(dNew[pass], ms(clock::now() - start));
            }
        }
    }
    MESSAGE("best of ", iRounds, " rounds: opening the files: old ", dOpenOld, " ms, new ", dOpenNew,
            " ms (reads multi.idx); loading the ", all.size(), " multi ids: old ", dOld[0], " ms, new ", dNew[0],
            " ms; loading the ", withData.size(), " with data: old ", dOld[1], " ms, new ", dNew[1], " ms");

    // MultiCollection.uop alone (no reader before): opening it, then loading every multi id.
    const std::string uopPath = uofiles_test::client_file("UOFILES_CC_DIR", "MultiCollection.uop");
    double dOpenUop = 1e30, dUop = 1e30;
    uint uiUopMultis = 0;
    for (int round = 0; round < iRounds; ++round)
    {
        const auto open = clock::now();
        CUOMultiSource source;
        REQUIRE(source.OpenMultiCollection(uopPath.c_str()));
        const auto start = clock::now();
        dOpenUop = std::min(dOpenUop, ms(start - open));
        uiUopMultis = 0;
        for (MULTI_TYPE id : all)
            uiUopMultis += (NewMultiLoad(source, id).uiQty != 0) ? 1u : 0u;
        dUop = std::min(dUop, ms(clock::now() - start));
    }
    MESSAGE("MultiCollection.uop: opening ", dOpenUop, " ms, loading the ", all.size(), " multi ids (", uiUopMultis,
            " found) ", dUop, " ms");
    CHECK(uiChecksumOld == uiChecksumNew);
    CHECK(uiChecksumNew > 0);
}


namespace
{

// The table CUOInstall::m_UopMapAddress had for one map (removed 28-11-2026, with its MapAddress rows).
struct MapAddress
{
	uint dwFirstBlock;
	uint dwLastBlock;
	int64 qwAdress;
};
struct MapAddressTable
{
    MapAddress rows[MAP_SUPPORTED_QTY];
};
constexpr size_t kMapAddressRows = MAP_SUPPORTED_QTY;

// The UOP name hash of CUOInstall.cpp (removed 28-11-2026), copied as is: the hash Sphere matched the map UOP
//  entries with, an implementation independent of the library's.
ullong OldFileNameH(CSString csFile)
{
	uint eax, ecx, edx, ebx, esi, edi;

	eax = ecx = edx = 0;
	ebx = edi = esi = (int32) csFile.GetLength() + 0xDEADBEEF;

	int i = 0;

	for ( ; i + 12 < csFile.GetLength(); i += 12 )
	{
		edi = (int32) ( ( csFile[ i + 7 ] << 24 ) | ( csFile[ i + 6 ] << 16 ) | ( csFile[ i + 5 ] << 8 ) | csFile[ i + 4 ] ) + edi;
		esi = (int32) ( ( csFile[ i + 11 ] << 24 ) | ( csFile[ i + 10 ] << 16 ) | ( csFile[ i + 9 ] << 8 ) | csFile[ i + 8 ] ) + esi;
		edx = (int32) ( ( csFile[ i + 3 ] << 24 ) | ( csFile[ i + 2 ] << 16 ) | ( csFile[ i + 1 ] << 8 ) | csFile[ i ] ) - esi;

		edx = ( edx + ebx ) ^ ( esi >> 28 ) ^ ( esi << 4 );
		esi += edi;
		edi = ( edi - edx ) ^ ( edx >> 26 ) ^ ( edx << 6 );
		edx += esi;
		esi = ( esi - edi ) ^ ( edi >> 24 ) ^ ( edi << 8 );
		edi += edx;
		ebx = ( edx - esi ) ^ ( esi >> 16 ) ^ ( esi << 16 );
		esi += edi;
		edi = ( edi - ebx ) ^ ( ebx >> 13 ) ^ ( ebx << 19 );
		ebx += esi;
		esi = ( esi - edi ) ^ ( edi >> 28 ) ^ ( edi << 4 );
		edi += ebx;
	}

	if ( csFile.GetLength() - i > 0 )
	{
		switch ( csFile.GetLength() - i )
		{
			case 12:
				esi += (int32) csFile[ i + 11 ] << 24;
				[[fallthrough]];
			case 11:
				esi += (int32) csFile[ i + 10 ] << 16;
				[[fallthrough]];
			case 10:
				esi += (int32) csFile[ i + 9 ] << 8;
				[[fallthrough]];
			case 9:
				esi += (int32) csFile[ i + 8 ];
				[[fallthrough]];
			case 8:
				edi += (int32) csFile[ i + 7 ] << 24;
				[[fallthrough]];
			case 7:
				edi += (int32) csFile[ i + 6 ] << 16;
				[[fallthrough]];
			case 6:
				edi += (int32) csFile[ i + 5 ] << 8;
				[[fallthrough]];
			case 5:
				edi += (int32) csFile[ i + 4 ];
				[[fallthrough]];
			case 4:
				ebx += (int32) csFile[ i + 3 ] << 24;
				[[fallthrough]];
			case 3:
				ebx += (int32) csFile[ i + 2 ] << 16;
				[[fallthrough]];
			case 2:
				ebx += (int32) csFile[ i + 1 ] << 8;
				[[fallthrough]];
			case 1:
				ebx += (int32) csFile[ i ];
				break;
		}

		esi = ( esi ^ edi ) - ( ( edi >> 18 ) ^ ( edi << 14 ) );
		ecx = ( esi ^ ebx ) - ( ( esi >> 21 ) ^ ( esi << 11 ) );
		edi = ( edi ^ ecx ) - ( ( ecx >> 7 ) ^ ( ecx << 25 ) );
		esi = ( esi ^ edi ) - ( ( edi >> 16 ) ^ ( edi << 16 ) );
		edx = ( esi ^ ecx ) - ( ( esi >> 28 ) ^ ( esi << 4 ) );
		edi = ( edi ^ edx ) - ( ( edx >> 18 ) ^ ( edx << 14 ) );
		eax = ( esi ^ edi ) - ( ( edi >> 8 ) ^ ( edi << 24 ) );

		return ( (int64) edi << 32 ) | eax;
	}

	return ( (int64) esi << 32 ) | eax;
}

// The hash of the name of chunk x of map m, by the old hash.
std::uint64_t OldChunkH(int m, std::uint32_t x)
{
    char name[64];
    snprintf(name, sizeof(name), "build/map%dlegacymul/%08u.dat", m, static_cast<unsigned>(x));
    return OldFileNameH(CSString(name));
}

} // namespace

TEST_CASE("uofiles: uop_hash agrees with the name hash Sphere had")
{
    // Every length from 0 to 40 covers the empty name, the tails of 1 to 12 bytes and several 12-byte rounds.
    std::string name;
    for (int length = 0; length <= 40; ++length)
    {
        CAPTURE(name);
        CHECK(uofiles::uop_hash(name) == OldFileNameH(CSString(name.c_str())));
        name.push_back(static_cast<char>('a' + (length * 7) % 26));
    }
    for (const char* real_name : {"build/map0legacymul/00000000.dat", "build/map5legacymul/00000011.dat",
                                  "build/multicollection/000126.bin", "build/multicollection/housing.bin",
                                  "build/artlegacymul/00012345.tga", "build/gumpartlegacymul/00001234.tga"})
    {
        CAPTURE(real_name);
        CHECK(uofiles::uop_hash(real_name) == OldFileNameH(CSString(real_name)));
    }
}

namespace
{

// The map UOP parser of CUOInstall::OpenFiles before the maps were read by uofiles (28-11-2026), copied as is but for
//  the file and the table: the given ones instead of g_Install's. Its oracle role is limited to the packages it reads
//  right, the ones without empty slots in their entry table and with at most 256 chunks.
void OldMapUopAddresses(CSFile& file, int index, MapAddressTable& table)
{
	tchar verdata_str_buf[256];
	dword dwHashLo, dwHashHi, dwCompressedSize, dwHeaderLenght, dwFilesInBlock, dwTotalFiles, dwLoop;
	uint64 qwUOPPtr;

	file.Seek(sizeof(dword) * 3, SEEK_SET);
	file.Read(&dwHashLo, sizeof(dword));
	file.Read(&dwHashHi, sizeof(dword));
	qwUOPPtr = ((uint64)dwHashHi << 32) + dwHashLo;
	file.Seek(sizeof(dword), SEEK_CUR);
	file.Read(&dwTotalFiles, sizeof(dword));
	file.Seek((int)qwUOPPtr, SEEK_SET);
	dwLoop = dwTotalFiles;

	while (qwUOPPtr > 0)
	{
		file.Read(&dwFilesInBlock, sizeof(dword));
		file.Read(&dwHashLo, sizeof(dword));
		file.Read(&dwHashHi, sizeof(dword));
		qwUOPPtr = ((uint64)dwHashHi << 32) + dwHashLo;

		while ((dwFilesInBlock > 0) && (dwTotalFiles > 0))
		{
			--dwTotalFiles;
			--dwFilesInBlock;

			file.Read(&dwHashLo, sizeof(dword));
			file.Read(&dwHashHi, sizeof(dword));
			file.Read(&dwHeaderLenght, sizeof(dword));
			file.Read(&dwCompressedSize, sizeof(dword));

			MapAddress pMapAddress;
			pMapAddress.qwAdress = (((uint64)dwHashHi << 32) + dwHashLo) + dwHeaderLenght;

			file.Seek(sizeof(dword), SEEK_CUR);
			file.Read(&dwHashLo, sizeof(dword));
			file.Read(&dwHashHi, sizeof(dword));
			uint64 qwHash = ((uint64)dwHashHi << 32) + dwHashLo;
			file.Seek(sizeof(dword) + sizeof(word), SEEK_CUR);

			for (dword x = 0; x < dwLoop; ++x)
			{
				sprintf(verdata_str_buf, "build/map%dlegacymul/%.8u.dat", index, x);
				if (OldFileNameH(verdata_str_buf) == qwHash)
				{
					pMapAddress.dwFirstBlock = x * 4096;
					pMapAddress.dwLastBlock = (x * 4096) + (dwCompressedSize / 196) - 1;
					table.rows[x] = pMapAddress;
					break;
				}
			}
		}

		file.Seek((int)qwUOPPtr, SEEK_SET);
	}
}

// CServerMapBlock::Load's read of a UOP map block before the maps were read by uofiles (28-11-2026): the linear scan
//  of the chunk table, then a seek and a read of the CSFile. Copied as is but for the file, the table and the block
//  given. A block that is in no row of the table is read at block * 196.
bool OldUopBlockRead(CSFile& file, const MapAddressTable& table, uint uiBlockIndex, CUOMapBlock& block)
{
	CUOIndexRec index;
	index.SetupIndex(uiBlockIndex * sizeof(CUOMapBlock), sizeof(CUOMapBlock));

	dword fileOffset = index.GetFileOffset();
	for ( int i = 0; i < MAP_SUPPORTED_QTY; ++i )
	{
		MapAddress pMapAddress = table.rows[i];
		if ((uiBlockIndex <= pMapAddress.dwLastBlock ) && (uiBlockIndex >= pMapAddress.dwFirstBlock ))
		{
			fileOffset = (dword)(pMapAddress.qwAdress + ((uiBlockIndex - pMapAddress.dwFirstBlock)*196LL));
			break;
		}
	}
	if ( (uint)file.Seek( fileOffset, SEEK_SET ) != fileOffset )
		return false;
	if ( file.Read( &block, sizeof(CUOMapBlock)) <= 0 )
		return false;
	return true;
}

std::uint32_t U32At(const std::vector<std::uint8_t>& bytes, std::uint64_t pos)
{
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i)
        value |= std::uint32_t{bytes.at(static_cast<size_t>(pos) + i)} << (8u * i);
    return value;
}

std::uint64_t U64At(const std::vector<std::uint8_t>& bytes, std::uint64_t pos)
{
    return std::uint64_t{U32At(bytes, pos)} | (std::uint64_t{U32At(bytes, pos + 4)} << 32u);
}

// The expected table of a real package, from its bytes read whole and the format (uofiles/uop_package.h): every used
//  slot of every block of the entry table, matched by the old hash to the chunk names 0 to the declared count - 1.
//  Counts the used slots, and the empty slots before the last used one.
MapAddressTable ScanMapUopAddresses(const std::string& path, int index, uint& uiUsedSlots, uint& uiEmptySlotsBetween)
{
    MapAddressTable table{};
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::uint32_t uiDeclared = U32At(bytes, 24);
    std::vector<std::uint64_t> hashes(uiDeclared);
    for (std::uint32_t x = 0; x < uiDeclared; ++x)
        hashes[x] = OldChunkH(index, x);
    uiUsedSlots = 0;
    uiEmptySlotsBetween = 0;
    uint uiEmptySeen = 0;
    for (std::uint64_t block = U64At(bytes, 12); block != 0; block = U64At(bytes, block + 4))
    {
        const std::uint32_t uiSlots = U32At(bytes, block);
        for (std::uint32_t s = 0; s < uiSlots; ++s)
        {
            const std::uint64_t slot = block + 12 + std::uint64_t{s} * 34;
            const std::uint64_t offset = U64At(bytes, slot);
            if (offset == 0)
            {
                ++uiEmptySeen;
                continue;
            }
            ++uiUsedSlots;
            uiEmptySlotsBetween = uiEmptySeen;
            const std::uint64_t hash = U64At(bytes, slot + 20);
            for (std::uint32_t x = 0; x < uiDeclared; ++x)
            {
                if (hashes[x] != hash)
                    continue;
                REQUIRE(size_t{x} < kMapAddressRows);
                table.rows[x].dwFirstBlock = x * 4096;
                table.rows[x].dwLastBlock = x * 4096 + U32At(bytes, slot + 12) / 196 - 1;
                table.rows[x].qwAdress = static_cast<int64>(offset + U32At(bytes, slot + 8));
                break;
            }
        }
    }
    return table;
}

bool SameRow(const MapAddress& a, const MapAddress& b)
{
    return (a.dwFirstBlock == b.dwFirstBlock) && (a.dwLastBlock == b.dwLastBlock) && (a.qwAdress == b.qwAdress);
}

bool EmptyRow(const MapAddress& a)
{
    return (a.dwFirstBlock == 0) && (a.dwLastBlock == 0) && (a.qwAdress == 0);
}

std::string RowText(const MapAddress& a)
{
    return "{" + std::to_string(a.dwFirstBlock) + ", " + std::to_string(a.dwLastBlock) + ", " +
           std::to_string(a.qwAdress) + "}";
}

// The row of chunk x of an open map package: its blocks and the offset of its first one, empty when it has none.
MapAddress RowOf(const uofiles::MapUopFile& file, std::uint32_t x)
{
    MapAddress row{};
    if (size_t{x} >= file.chunks().size())
        return row;
    std::uint64_t offset = 0;
    REQUIRE(file.block_offset(x * 4096, offset));
    row.dwFirstBlock = x * 4096;
    row.dwLastBlock = x * 4096 + file.chunks()[x].block_count - 1;
    row.qwAdress = static_cast<int64>(offset);
    return row;
}

// A chunk of a hand-made map package: blocks of 196 bytes, the first 4 bytes of each its block number (as the map,
//  chunk x of 4096 blocks), the other bytes 0x5A, the hash of its name given.
std::vector<std::uint8_t> MapBlocks(std::uint32_t uiFirst, std::uint32_t uiBlocks)
{
    std::vector<std::uint8_t> bytes(size_t{uiBlocks} * 196, std::uint8_t{0x5A});
    for (std::uint32_t b = 0; b < uiBlocks; ++b)
    {
        for (unsigned i = 0; i < 4; ++i)
            bytes[size_t{b} * 196 + i] = static_cast<std::uint8_t>(((uiFirst + b) >> (8u * i)) & 0xFFu);
    }
    return bytes;
}

uofiles_test::UopSlot MapChunkSlot(int m, std::uint32_t x, std::uint32_t uiBlocks)
{
    uofiles_test::UopSlot slot;
    slot.hash = OldChunkH(m, x);
    slot.stored = MapBlocks(x * 4096, uiBlocks);
    slot.size = uiBlocks * 196;
    return slot;
}

uofiles_test::UopSlot EmptyMapSlot()
{
    uofiles_test::UopSlot slot;
    slot.empty = true;
    return slot;
}

std::uint32_t BlockNumber(const CUOMapBlock& block)
{
    std::uint8_t bytes[4];
    memcpy(bytes, &block, sizeof(bytes));
    return std::uint32_t{bytes[0]} | (std::uint32_t{bytes[1]} << 8u) | (std::uint32_t{bytes[2]} << 16u) |
           (std::uint32_t{bytes[3]} << 24u);
}

// The path of mapNLegacyMUL.uop in the client of UOFILES_CC_DIR.
std::string MapUopPath(int m)
{
    char name[32];
    snprintf(name, sizeof(name), "map%dLegacyMUL.uop", m);
    return uofiles_test::client_file("UOFILES_CC_DIR", name);
}

} // namespace

TEST_CASE("OpenMapUop: version 4 and 5 map packages with empty slots in their entry table")
{
    // Table blocks of 2 slots: [empty, chunk 2 (1 block)], [chunk 0 (2 blocks), empty], [chunk 1 (3 blocks)].
    //  Version 5: the data blocks follow the 512-byte header in slot order, each a 12-byte header and the payload:
    //  chunk 2's payload at 524, chunk 0's at 524 + 196 + 12 = 732, chunk 1's at 732 + 392 + 12 = 1136. Version 4 (the
    //  2026 Classic Client's map0x): each table block followed by the data of its slots.
    for (std::uint32_t uiVersion : {4u, 5u})
    {
        CAPTURE(uiVersion);
        TempFile file(uofiles_test::make_uop(uiVersion, {EmptyMapSlot(), MapChunkSlot(0, 2, 1), MapChunkSlot(0, 0, 2),
                                                         EmptyMapSlot(), MapChunkSlot(0, 1, 3)}, 2));
        const std::unique_ptr<uofiles::MapUopFile> pMap = OpenMapUop(file.path().c_str(), 0);
        REQUIRE(pMap);
        REQUIRE(pMap->chunks().size() == 3);
        if (uiVersion == 5)
        {
            CHECK(RowOf(*pMap, 0).qwAdress == 732);
            CHECK(RowOf(*pMap, 1).qwAdress == 1136);
            CHECK(RowOf(*pMap, 2).qwAdress == 524);
        }
        CUOMapBlock block{};
        for (uint b : {0u, 1u, 4096u, 4098u, 8192u})
        {
            CAPTURE(b);
            REQUIRE(ReadMapUopBlock(*pMap, 0, b, block));
            CHECK(BlockNumber(block) == b);
        }
        CHECK_FALSE(ReadMapUopBlock(*pMap, 0, 2, block));        // past chunk 0's 2 blocks
        CHECK_FALSE(ReadMapUopBlock(*pMap, 0, 8193, block));     // past the map

        // Sphere's old parser counts the 3 entries down on the slots, the empty ones too: it stops at chunk 0 and
        //  misses chunk 1, whose blocks the old block read then took at block * 196 (the bug the new reader fixes).
        MapAddressTable tableOld{};
        CSFile csFile;
        REQUIRE(OpenCSFile(csFile, file.path()));
        OldMapUopAddresses(csFile, 0, tableOld);
        CHECK(SameRow(tableOld.rows[0], RowOf(*pMap, 0)));
        CHECK(SameRow(tableOld.rows[2], RowOf(*pMap, 2)));
        CHECK(EmptyRow(tableOld.rows[1]));
        CUOMapBlock blockOld{};
        CHECK_FALSE((OldUopBlockRead(csFile, tableOld, 4096, blockOld) && BlockNumber(blockOld) == 4096));

        // Not the chunks of map 1: logged, no file.
        CHECK_FALSE(OpenMapUop(file.path().c_str(), 1));
    }
}

TEST_CASE("OpenMapUop: the same chunks as Sphere's old parser on a package without empty slots")
{
    // The chunks in table order 1, 2, 0, in blocks of 2 slots.
    TempFile file(uofiles_test::make_uop(5, {MapChunkSlot(0, 1, 4), MapChunkSlot(0, 2, 1), MapChunkSlot(0, 0, 4096)}, 2));
    const std::unique_ptr<uofiles::MapUopFile> pMap = OpenMapUop(file.path().c_str(), 0);
    REQUIRE(pMap);
    MapAddressTable tableOld{};
    CSFile csFile;
    REQUIRE(OpenCSFile(csFile, file.path()));
    OldMapUopAddresses(csFile, 0, tableOld);
    for (std::uint32_t x = 0; x < kMapAddressRows; ++x)
    {
        CAPTURE(x);
        CHECK_MESSAGE(SameRow(RowOf(*pMap, x), tableOld.rows[x]), RowText(RowOf(*pMap, x)), " instead of ", RowText(tableOld.rows[x]));
    }
    CUOMapBlock block{}, blockOld{};
    for (uint b : {0u, 4095u, 4096u, 4099u, 8192u})
    {
        CAPTURE(b);
        REQUIRE(ReadMapUopBlock(*pMap, 0, b, block));
        REQUIRE(OldUopBlockRead(csFile, tableOld, b, blockOld));
        CHECK(memcmp(&block, &blockOld, sizeof(block)) == 0);
    }
}

TEST_CASE("OpenMapUop: more chunks than the old table had rows, compressed chunks, a chunk that can't be decoded")
{
    // 300 chunks of 1 block (the old parser wrote the rows past the 256 of its table: not run here); chunk 1 stored
    //  with zlib, chunk 2 too, but its size field 1 block larger than what it inflates to.
    std::vector<uofiles_test::UopSlot> slots;
    for (std::uint32_t x = 0; x < 300; ++x)
    {
        uofiles_test::UopSlot slot = MapChunkSlot(3, x, 1);
        if (x == 1 || x == 2)
        {
            slot.stored = uofiles_test::zlib_compress(slot.stored);
            slot.compression = 1;
            if (x == 2)
                slot.size += 196;
        }
        slots.push_back(std::move(slot));
    }
    TempFile file(uofiles_test::make_uop(4, slots, 100));
    const std::unique_ptr<uofiles::MapUopFile> pMap = OpenMapUop(file.path().c_str(), 3);
    REQUIRE(pMap);
    CHECK(pMap->chunks().size() == 300);
    CUOMapBlock block{};
    for (uint b : {0u, 4096u, 256u * 4096u, 299u * 4096u})
    {
        CAPTURE(b);
        REQUIRE(ReadMapUopBlock(*pMap, 3, b, block));
        CHECK(BlockNumber(block) == b);
    }
    CHECK_FALSE(ReadMapUopBlock(*pMap, 3, 2 * 4096, block));     // logged
}

TEST_CASE("OpenMapUop: the map packages of a real Classic Client")
{
    // Gated by UOFILES_CC_DIR. Each package's chunks are checked against a scan of its bytes (ScanMapUopAddresses), and
    //  Sphere's old parser against it: equal where it finds a chunk. It misses the last chunks of a table with empty
    //  slots between the used ones. A few blocks of each chunk are read: the bytes at the offsets of the scan. The
    //  mapNx packages too, which Sphere doesn't read, but whose chunks are named as map N's: the 2026 client's map0x
    //  is a version 4 package.
    if (uofiles_test::env("UOFILES_CC_DIR").empty())
        return;
    uint uiMaps = 0;
    for (int iFile = 0; iFile < 12; ++iFile)
    {
        const int m = iFile / 2;
        const std::string name = "map" + std::to_string(m) + ((iFile % 2 != 0) ? "x" : "") + "LegacyMUL.uop";
        const std::string path = uofiles_test::client_file("UOFILES_CC_DIR", name.c_str());
        CSFile csFile;
        if (!OpenCSFile(csFile, path))
            continue;
        ++uiMaps;
        CAPTURE(name);
        uint uiUsed = 0, uiEmptyBetween = 0;
        const MapAddressTable expected = ScanMapUopAddresses(path, m, uiUsed, uiEmptyBetween);
        const std::unique_ptr<uofiles::MapUopFile> pMap = OpenMapUop(path.c_str(), m);
        REQUIRE(pMap);
        MapAddressTable tableOld{};
        OldMapUopAddresses(csFile, m, tableOld);
        uint uiChunks = 0, uiOldFound = 0;
        std::string sOldMissed;
        for (std::uint32_t x = 0; x < kMapAddressRows; ++x)
        {
            CAPTURE(x);
            CHECK_MESSAGE(SameRow(RowOf(*pMap, x), expected.rows[x]), RowText(RowOf(*pMap, x)), " instead of ", RowText(expected.rows[x]));
            if (EmptyRow(expected.rows[x]))
                continue;
            ++uiChunks;
            if (SameRow(tableOld.rows[x], expected.rows[x]))
                ++uiOldFound;
            else
            {
                CHECK(EmptyRow(tableOld.rows[x]));
                sOldMissed += " " + std::to_string(x);
            }
            const MapAddressTable onlyThisChunk = [&] { MapAddressTable t{}; t.rows[0] = expected.rows[x]; return t; }();
            for (uint b : {expected.rows[x].dwFirstBlock, (expected.rows[x].dwFirstBlock + expected.rows[x].dwLastBlock) / 2, expected.rows[x].dwLastBlock})
            {
                CUOMapBlock block{}, blockExpected{};
                REQUIRE(ReadMapUopBlock(*pMap, m, b, block));
                REQUIRE(OldUopBlockRead(csFile, onlyThisChunk, b, blockExpected));
                CHECK(memcmp(&block, &blockExpected, sizeof(block)) == 0);
            }
        }
        CHECK(uiChunks == uiUsed);
        CHECK(pMap->chunks().size() == uiChunks);
        if (uiEmptyBetween == 0)
            CHECK(uiOldFound == uiChunks);
        MESSAGE(name, ": version ", pMap->package().version(), ", ", uiChunks, " chunks, ", uiEmptyBetween,
                " empty slots between the used ones; the old parser finds ", uiOldFound,
                (sOldMissed.empty() ? std::string() : ", misses" + sOldMissed));
    }
    CHECK(uiMaps > 0);
}

namespace
{

// The block lists of the timed reads of map 0 (896 x 512 blocks): every block in file order; random blocks; random
//  areas of 5 x 5 blocks (a player's view), each 5 runs of 5 blocks one block column (512 blocks) apart.
std::vector<uint> BenchBlocks(int iPattern, uint uiBlocks)
{
    std::vector<uint> blocks;
    std::uint32_t lcg = 12345;
    auto next = [&lcg]() { lcg = lcg * 1103515245u + 12345u; return lcg >> 8; };
    if (iPattern == 0)
    {
        for (uint b = 0; b < uiBlocks; ++b)
            blocks.push_back(b);
    }
    else if (iPattern == 1)
    {
        for (int i = 0; i < 200000; ++i)
            blocks.push_back(next() % uiBlocks);
    }
    else
    {
        for (int i = 0; i < 8000; ++i)
        {
            const uint bx = next() % (896 - 5), by = next() % (512 - 5);
            for (uint dx = 0; dx < 5; ++dx)
                for (uint dy = 0; dy < 5; ++dy)
                    blocks.push_back((bx + dx) * 512 + by + dy);
        }
    }
    return blocks;
}

} // namespace

TEST_CASE("CServerMapBlock: time to read the terrain blocks of a real Classic Client, old table against MapUopFile")
{
    // Gated by UOFILES_CC_DIR and UOFILES_BENCH (the number of rounds; the best one is reported). The old read: the
    //  chunk table (here the right one, from ScanMapUopAddresses), scanned, then a seek and a read of a CSFile. The new
    //  one: ReadMapUopBlock. Both read the same bytes. Then the start-up of the six maps: a CSFile opened for each (as
    //  Sphere keeps it), then the table of the old parser, against a MapUopFile opened and kept.
    const std::string rounds_text = uofiles_test::env("UOFILES_BENCH");
    if (uofiles_test::env("UOFILES_CC_DIR").empty() || rounds_text.empty())
        return;
    const int iRounds = std::max(1, std::atoi(rounds_text.c_str()));
    using clock = std::chrono::steady_clock;
    const auto ns = [](clock::duration d) { return std::chrono::duration<double, std::nano>(d).count(); };

    const std::string path = MapUopPath(0);
    CSFile csFile;
    REQUIRE(OpenCSFile(csFile, path));
    uint uiUsed = 0, uiEmptyBetween = 0;
    const MapAddressTable table = ScanMapUopAddresses(path, 0, uiUsed, uiEmptyBetween);
    const std::unique_ptr<uofiles::MapUopFile> pMap = OpenMapUop(path.c_str(), 0);
    REQUIRE(pMap);
    const uint uiBlocks = static_cast<uint>(std::min<std::uint64_t>(pMap->block_count(), 896u * 512u));

    const char* const names[] = {"in file order", "random", "5x5 areas"};
    for (int iPattern = 0; iPattern < 3; ++iPattern)
    {
        const std::vector<uint> blocks = BenchBlocks(iPattern, uiBlocks);
        double dOld = 1e18, dNew = 1e18;
        CUOMapBlock blockOld{}, blockNew{};
        std::uint64_t uiSumOld = 0, uiSumNew = 0;
        for (int round = 0; round < iRounds; ++round)
        {
            uiSumOld = uiSumNew = 0;
            auto start = clock::now();
            for (uint b : blocks)
            {
                OldUopBlockRead(csFile, table, b, blockOld);
                uiSumOld += blockOld.m_Meter[0].m_wTerrainIndex + blockOld.m_Meter[63].m_wTerrainIndex;
            }
            dOld = std::min(dOld, ns(clock::now() - start));
            start = clock::now();
            for (uint b : blocks)
            {
                ReadMapUopBlock(*pMap, 0, b, blockNew);
                uiSumNew += blockNew.m_Meter[0].m_wTerrainIndex + blockNew.m_Meter[63].m_wTerrainIndex;
            }
            dNew = std::min(dNew, ns(clock::now() - start));
        }
        CHECK(uiSumOld == uiSumNew);
        MESSAGE("map0, ", blocks.size(), " blocks ", std::string(names[iPattern]), ", best of ", iRounds, ": old ",
                dOld / double(blocks.size()), " ns per block, new ", dNew / double(blocks.size()), " ns");
    }

    double dOldOpen = 1e18, dNewOpen = 1e18;
    std::uint64_t uiNewBytes = 0;
    for (int round = 0; round < iRounds; ++round)
    {
        auto start = clock::now();
        for (int m = 0; m < 6; ++m)
        {
            CSFile f;
            if (!OpenCSFile(f, MapUopPath(m)))
                continue;
            MapAddressTable t{};
            OldMapUopAddresses(f, m, t);
        }
        dOldOpen = std::min(dOldOpen, ns(clock::now() - start));
        start = clock::now();
        std::unique_ptr<uofiles::MapUopFile> files[6];
        uiNewBytes = 0;
        for (int m = 0; m < 6; ++m)
        {
            const std::string p = MapUopPath(m);
            CSFile f;
            if (!OpenCSFile(f, p))
                continue;
            files[m] = OpenMapUop(p.c_str(), m);
            REQUIRE(files[m]);
            uiNewBytes += sizeof(uofiles::MapUopFile) + files[m]->package().entries().size() * sizeof(uofiles::UopEntry) +
                files[m]->chunks().size() * sizeof(uofiles::MapUopChunk);
        }
        dNewOpen = std::min(dNewOpen, ns(clock::now() - start));
    }
    MESSAGE("the six maps opened (a CSFile each, then the table), best of ", iRounds, ": old ", dOldOpen / 1e6,
            " ms, new ", dNewOpen / 1e6, " ms; memory: old table ", sizeof(MapAddress) * MAP_SUPPORTED_QTY * MAP_SUPPORTED_QTY,
            " bytes, new ", uiNewBytes + MAP_SUPPORTED_QTY * sizeof(void*), " bytes");
}
