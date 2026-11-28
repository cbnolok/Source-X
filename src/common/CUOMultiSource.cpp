#include "../game/uo_files/CUOMultiItemRec.h"
#include "../sphere/threads.h"
#include "CLog.h"
#include "CUOMultiSource.h"
#include <cstddef>
#include <cstring>
#include <type_traits>

// The components are copied whole from the library's records.
static_assert(sizeof(CUOMultiItemRec_HS) == sizeof(uofiles::MultiComponent));
static_assert(offsetof(CUOMultiItemRec_HS, m_wTileID) == offsetof(uofiles::MultiComponent, tile));
static_assert(offsetof(CUOMultiItemRec_HS, m_dx) == offsetof(uofiles::MultiComponent, x));
static_assert(offsetof(CUOMultiItemRec_HS, m_dy) == offsetof(uofiles::MultiComponent, y));
static_assert(offsetof(CUOMultiItemRec_HS, m_dz) == offsetof(uofiles::MultiComponent, z));
static_assert(offsetof(CUOMultiItemRec_HS, m_visible) == offsetof(uofiles::MultiComponent, flags));
static_assert(offsetof(CUOMultiItemRec_HS, m_shipAccess) == offsetof(uofiles::MultiComponent, flags2));
static_assert(std::is_trivially_copyable_v<CUOMultiItemRec_HS>);


bool CUOMultiSource::OpenMul(lpctstr ptcIdxPath, lpctstr ptcMulPath, VERFILE_FORMAT format)
{
    ADDTOCALLSTACK("CUOMultiSource::OpenMul");
    const uofiles::MulMultiLayout layout = (format == VERFORMAT_HIGHSEAS) ?
        uofiles::MulMultiLayout::highseas16 : uofiles::MulMultiLayout::classic12;
    uofiles::Error err;
    if (_files.mul().open(ptcIdxPath, ptcMulPath, layout, err))
        return true;
    g_Log.EventError("Can't read the multis of multi.idx/multi.mul: %s.\n", err.message.c_str());
    return false;
}

bool CUOMultiSource::OpenMultiCollection(lpctstr ptcPath)
{
    ADDTOCALLSTACK("CUOMultiSource::OpenMultiCollection");
    uofiles::Error err;
    if (_files.multi_collection().open(ptcPath, err))
        return true;
    g_Log.EventError("Can't read the multis of MultiCollection.uop: %s.\n", err.message.c_str());
    return false;
}

void CUOMultiSource::Close() noexcept
{
    _files.close();
}

bool CUOMultiSource::IsMulOpen() const noexcept
{
    return _files.mul().is_open();
}

bool CUOMultiSource::IsMultiCollectionOpen() const noexcept
{
    return _files.multi_collection().is_open();
}

size_t CUOMultiSource::GetMultiCollectionCount() const noexcept
{
    const uofiles::UopPackage& package = _files.multi_collection().package();
    const size_t uiEntries = package.entries().size();
    const bool fHousing = (package.find(uofiles::kMultiCollectionHousingName) != nullptr);
    return fHousing ? (uiEntries - 1) : uiEntries;
}

const uofiles::MulIndexEntry* CUOMultiSource::GetMulIndexEntry(MULTI_TYPE id) const noexcept
{
    return _files.mul().index_entry(id);
}

CUOMultiSource::Result CUOMultiSource::Read(MULTI_TYPE id, CUOMultiItemRec_HS** ppItems, uint* piQty) const
{
    ADDTOCALLSTACK("CUOMultiSource::Read");
    *ppItems = nullptr;
    *piQty = 0;

    // Reused by every read of the thread: a multi is decoded without allocating, then copied once.
    thread_local uofiles::ReadScratch scratch;
    thread_local std::vector<uofiles::MultiComponent> components;

    Result result;
    uofiles::MultiSource from = uofiles::MultiSource::none;
    uofiles::Error err;
    const uofiles::ReadStatus status = _files.read(id, components, err, &scratch, &from);
    result.source = (from == uofiles::MultiSource::mul) ? Source::Mul :
        ((from == uofiles::MultiSource::multi_collection) ? Source::MultiCollection : Source::None);

    switch (status)
    {
        case uofiles::ReadStatus::missing:
            return result;

        case uofiles::ReadStatus::failed:
        {
            result.fFailed = true;
            g_Log.EventError("Can't read the multi 0%x: %s.\n", (uint)id, err.message.c_str());
            if (result.source == Source::Mul)
            {
                // As CUOMulti did: the records of the index entry, here zeroed (they were left as allocated).
                const uofiles::MulIndexEntry* pEntry = _files.mul().index_entry(id);
                const uint uiQty = (uint)(pEntry->data_length() / (uint)_files.mul().layout());
                *ppItems = new CUOMultiItemRec_HS[uiQty]();
                *piQty = uiQty;
            }
            return result;
        }

        case uofiles::ReadStatus::found:
            break;
    }

    const uint uiQty = (uint)components.size();
    *ppItems = new CUOMultiItemRec_HS[uiQty];
    if (uiQty != 0)
        memcpy(static_cast<void*>(*ppItems), components.data(), uiQty * sizeof(CUOMultiItemRec_HS));
    *piQty = uiQty;
    return result;
}

uofiles::ReadStatus CUOMultiSource::ReadHousing(uofiles::HousingTables& tables, uofiles::Error& err) const
{
    ADDTOCALLSTACK("CUOMultiSource::ReadHousing");
    if (!_files.multi_collection().is_open())
    {
        for (uofiles::HousingTable& table : tables.tables)
            table.clear();
        return uofiles::ReadStatus::missing;
    }
    return _files.multi_collection().read_housing(tables, err);
}
