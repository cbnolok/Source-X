/**
* @file CUOMultiSource.h
* @brief The multis of the client files (multi.idx/multi.mul and MultiCollection.uop), read with the uofiles library.
*/

#ifndef _INC_CUOMULTISOURCE_H
#define _INC_CUOMULTISOURCE_H

#include "../game/uo_files/uofiles_enums.h"
#include "../game/uo_files/uofiles_types.h"
#include <span>
#include <uofiles/multi.h>

struct CUOMultiItemRec_HS;


/**
* Where a multi is read from, in this order:
*  - multi.mul, with the record layout Sphere detected (CUOInstall::DetectMulVersions);
*  - MultiCollection.uop, for the multis that multi.mul lacks (the newer clients add multis there only), and for all
*    of them when the client has no multi.idx/multi.mul.
* This follows the maps (mapN.mul before mapNLegacyMUL.uop), and keeps every multi of multi.mul as it was read before.
* The verdata patches and the index entries marked as verdata (bit 31 of the length) are not read here: CUOMulti
*  reads them, and decodes them with DecodeMulRecords.
*/
class CUOMultiSource
{
public:
    enum class Source
    {
        None,
        Mul,
        MultiCollection
    };

    struct Result
    {
        Source source = Source::None;
        bool fFailed = false;   // The file has the multi, but it could not be read (the error was logged).
    };

public:
    CUOMultiSource() = default;
    CUOMultiSource(const CUOMultiSource&) = delete;
    CUOMultiSource& operator=(const CUOMultiSource&) = delete;

    // Opens multi.idx (read whole) and multi.mul (read on demand); format is the record layout of multi.mul.
    //  Logs the error and returns false on failure.
    bool OpenMul(lpctstr ptcIdxPath, lpctstr ptcMulPath, VERFILE_FORMAT format);
    // Opens MultiCollection.uop (only its entry table is read). Logs the error and returns false on failure.
    bool OpenMultiCollection(lpctstr ptcPath);
    void Close() noexcept;

    bool IsMulOpen() const noexcept;
    bool IsMultiCollectionOpen() const noexcept;
    // The number of multis in MultiCollection.uop.
    size_t GetMultiCollectionCount() const noexcept;

    // The multi.idx entry of a multi (nullptr when multi.idx is not open or has no entry for it).
    const uofiles::MulIndexEntry* GetMulIndexEntry(MULTI_TYPE id) const noexcept;

    // Reads a multi: *ppItems receives a new[] array of *piQty components (nullptr and 0 when no file has it).
    //  When the file has the multi but its data can't be read, the error is logged and fFailed is set, with no
    //  components.
    Result Read(MULTI_TYPE id, CUOMultiItemRec_HS** ppItems, uint* piQty) const;

    // Decodes multi.mul records (the data of a verdata.mul patch): *ppItems receives a new[] array of the *piQty whole
    //  records of bytes, in the layout of format; the bytes after the last whole record are ignored, as in multi.mul.
    static void DecodeMulRecords(std::span<const byte> bytes, VERFILE_FORMAT format, CUOMultiItemRec_HS** ppItems,
        uint* piQty);

    // Reads housing.bin of MultiCollection.uop, the tables of the house design tool, with the feature masks as the file
    //  gives them (missing when MultiCollection.uop is not open or has no housing.bin).
    uofiles::ReadStatus ReadHousing(uofiles::HousingTables& tables, uofiles::Error& err) const;

private:
    uofiles::MultiFiles _files;
};

#endif // _INC_CUOMULTISOURCE_H
