/**
* @file multi.h
* @brief The multis (houses, boats, the other multi-tile objects) of multi.idx/multi.mul and MultiCollection.uop.
*
* multi.idx: one 12-byte record per multi: u32 offset in multi.mul (0xFFFFFFFF: none), u32 length, u32 unused.
*  The number of records gives the number of multi ids.
* multi.mul: per multi, length / record size records: u16 tile, i16 x, i16 y, i16 z, u32 flags, and from High Seas
*  (7.0.9) on one more u32 (16-byte records). The flags hold 1 for a drawn component, 0 for a hidden one.
* MultiCollection.uop (Classic Client 7.0.x and later, Enhanced Client, Kingdom Reborn): a UOP package with one
*  entry per multi, named "build/multicollection/%06u.bin": u32 id, u32 part count, then per part u16 tile, i16 x,
*  i16 y, i16 z, u8 not_drawn, u8 flag2 (missing in the Kingdom Reborn dialect), u32 n, n x u32 string ids. The entry
*  ends exactly after its last part. The package also holds "build/multicollection/housing.bin", the house
*  customization tables (housing.h).
*
* Both sources decode to the same component record: on the 2024 Classic Client, which ships both, every multi.mul
*  record holds flags = (not_drawn ? 0 : 1) and its second dword = flag2 of the matching MultiCollection part.
*
* Only the index (or the UOP entry table) is read when a file is opened; the multis are read on demand.
*/

#ifndef UOFILES_MULTI_H
#define UOFILES_MULTI_H

#include "binary_file.h"
#include "error.h"
#include "housing.h"
#include "uop_package.h"
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace uofiles
{

/// One component of a multi, in the layout of a 16-byte (High Seas) multi.mul record.
struct MultiComponent
{
    std::uint16_t tile = 0;     ///< Static tile (item) id.
    std::int16_t x = 0;         ///< Offset from the multi center.
    std::int16_t y = 0;
    std::int16_t z = 0;
    std::uint32_t flags = 0;    ///< The record's flags: 1 = drawn, 0 = not drawn. MultiCollection: not_drawn ? 0 : 1.
    std::uint32_t flags2 = 0;   ///< The High Seas record's second dword (0 for 12-byte records). MultiCollection: flag2.
};
static_assert(sizeof(MultiComponent) == 16, "MultiComponent is the 16-byte multi.mul record");
static_assert(std::is_trivially_copyable_v<MultiComponent> && std::is_standard_layout_v<MultiComponent>);

/// Buffers reused across reads, to avoid allocating per multi. Not shared between threads.
struct ReadScratch
{
    UopReadBuffers uop;                  ///< The UOP payloads as stored, and their intermediate bytes.
    std::vector<std::uint8_t> payload;   ///< Bytes to decode.
};

// ---- multi.idx / multi.mul

/// The record layout of a multi.mul.
enum class MulMultiLayout : std::uint8_t
{
    automatic = 0,      ///< Decide from the index entry lengths (see detect_mul_multi_layout).
    classic12 = 12,     ///< 12-byte records, before High Seas.
    highseas16 = 16     ///< 16-byte records, High Seas (7.0.9) and later.
};

/// One multi.idx record.
struct MulIndexEntry
{
    std::uint32_t offset = 0xFFFFFFFFu;     ///< Offset in multi.mul; 0xFFFFFFFF: no data.
    std::uint32_t length = 0;               ///< Raw length field.

    bool has_data() const noexcept { return offset != 0xFFFFFFFFu && length != 0; }
    /// The data length: the raw length without bit 31 (a patch marker in some tools, as in Sphere's index).
    std::uint32_t data_length() const noexcept { return length & 0x7FFFFFFFu; }
};

/// The layout that the index entry lengths fit: highseas16 when every entry with data has a length multiple of 16
///  and one of them is not a multiple of 12, classic12 in the opposite case, automatic (undecided) otherwise.
///  Every client measured is decided (UODynamapper uocf, multi.rs: the 233 entries of UO Gold and Mondain's Legacy
///  are all multiples of 12, 31 also of 16; the 324 to 800 of 7.0.x High Seas files all multiples of 16).
MulMultiLayout detect_mul_multi_layout(std::span<const MulIndexEntry> index) noexcept;

/// Reads multi.idx whole into out (replacing it): one entry per 12 bytes, a partial record at the end ignored.
bool read_mul_index(const std::string& idx_path, std::vector<MulIndexEntry>& out, Error& err);

/// Decodes the records of one multi.mul entry into out (replacing it): size / record size components. Trailing
///  bytes that make no whole record are ignored, as Sphere's reader does. layout must not be automatic.
void decode_mul_multi(std::span<const std::uint8_t> bytes, MulMultiLayout layout, std::vector<MultiComponent>& out);

class MulMultiFile
{
public:
    MulMultiFile() = default;
    MulMultiFile(const MulMultiFile&) = delete;
    MulMultiFile& operator=(const MulMultiFile&) = delete;

    /// Opens multi.idx (read whole: 12 bytes per multi id) and multi.mul (read on demand). With an automatic layout,
    ///  fails when detect_mul_multi_layout cannot decide.
    bool open(const std::string& idx_path, const std::string& mul_path, MulMultiLayout layout, Error& err);
    void close() noexcept;

    bool is_open() const noexcept { return m_mul.is_open(); }
    MulMultiLayout layout() const noexcept { return m_layout; }
    std::span<const MulIndexEntry> index() const noexcept { return m_index; }
    /// The index entry of id; nullptr past the end of the index.
    const MulIndexEntry* index_entry(std::uint32_t id) const noexcept;
    bool has(std::uint32_t id) const noexcept;

    /// Reads length bytes of multi.mul at offset (the data of an index entry), replacing out.
    bool read_data(std::uint32_t offset, std::uint32_t length, std::vector<std::uint8_t>& out, Error& err) const;
    /// Reads the components of multi id, replacing out.
    ReadStatus read(std::uint32_t id, std::vector<MultiComponent>& out, Error& err,
                    ReadScratch* scratch = nullptr) const;

private:
    BinaryFile m_mul;
    std::vector<MulIndexEntry> m_index;
    MulMultiLayout m_layout = MulMultiLayout::automatic;
};

// ---- MultiCollection.uop

/// The part layout of a MultiCollection.uop.
enum class MultiCollectionDialect : std::uint8_t
{
    standard,           ///< Classic and Enhanced Client: not_drawn and flag2 bytes.
    kingdom_reborn      ///< Kingdom Reborn: the not_drawn byte only.
};

/// A string id of a MultiCollection part (Sphere does not use them).
struct MultiStringRef
{
    std::uint32_t component = 0;    ///< Index of the part in the decoded components.
    std::uint32_t string_id = 0;
};

inline constexpr std::string_view kMultiCollectionHousingName = "build/multicollection/housing.bin";

/// "build/multicollection/%06u.bin".
std::string multi_collection_entry_name(std::uint32_t id);
/// uop_hash() of multi_collection_entry_name(id), without allocating.
std::uint64_t multi_collection_entry_hash(std::uint32_t id) noexcept;

/// Decodes one MultiCollection multi entry into out (replacing it). Fails (bad_format) on a truncated part or bytes
///  after the last part. stored_id receives the id the entry starts with; strings, when given, the string ids.
bool decode_multi_collection(std::span<const std::uint8_t> bytes, MultiCollectionDialect dialect,
                             std::vector<MultiComponent>& out, Error& err, std::uint32_t* stored_id = nullptr,
                             std::vector<MultiStringRef>* strings = nullptr);

class MultiCollectionFile
{
public:
    MultiCollectionFile() = default;
    MultiCollectionFile(const MultiCollectionFile&) = delete;
    MultiCollectionFile& operator=(const MultiCollectionFile&) = delete;

    bool open(const std::string& path, Error& err, MultiCollectionDialect dialect = MultiCollectionDialect::standard);
    void close() noexcept;

    bool is_open() const noexcept { return m_package.is_open(); }
    MultiCollectionDialect dialect() const noexcept { return m_dialect; }
    const UopPackage& package() const noexcept { return m_package; }
    bool has(std::uint32_t id) const noexcept;

    /// Reads the components of multi id, replacing out. strings, when given, receives the string ids.
    ReadStatus read(std::uint32_t id, std::vector<MultiComponent>& out, Error& err, ReadScratch* scratch = nullptr,
                    std::vector<MultiStringRef>* strings = nullptr) const;
    /// The bytes of housing.bin, decompressed (missing when the package has none).
    ReadStatus read_housing(std::vector<std::uint8_t>& out, Error& err) const;
    /// housing.bin, decoded (missing when the package has none; out is then left with no table present).
    ReadStatus read_housing(HousingTables& out, Error& err) const;

private:
    UopPackage m_package;
    MultiCollectionDialect m_dialect = MultiCollectionDialect::standard;
};

// ---- Both

/// Where a multi was read from.
enum class MultiSource : std::uint8_t
{
    none,
    mul,
    multi_collection
};

/// Which source answers first when both have a multi.
enum class MultiPriority : std::uint8_t
{
    mul_first,
    multi_collection_first
};

/// multi.mul and MultiCollection.uop behind one call: a multi is read from the first open source (in priority order)
///  that has its id. When that source fails to read it, the other is not tried.
class MultiFiles
{
public:
    MulMultiFile& mul() noexcept { return m_mul; }
    const MulMultiFile& mul() const noexcept { return m_mul; }
    MultiCollectionFile& multi_collection() noexcept { return m_collection; }
    const MultiCollectionFile& multi_collection() const noexcept { return m_collection; }

    MultiPriority priority() const noexcept { return m_priority; }
    void set_priority(MultiPriority priority) noexcept { m_priority = priority; }

    bool is_open() const noexcept { return m_mul.is_open() || m_collection.is_open(); }
    void close() noexcept;

    /// The source that read() would use for id (none when no open source has it).
    MultiSource source_of(std::uint32_t id) const noexcept;
    /// Reads multi id, replacing out. source, when given, receives the source used (also on failure).
    ReadStatus read(std::uint32_t id, std::vector<MultiComponent>& out, Error& err, ReadScratch* scratch = nullptr,
                    MultiSource* source = nullptr) const;

private:
    MulMultiFile m_mul;
    MultiCollectionFile m_collection;
    MultiPriority m_priority = MultiPriority::mul_first;
};

} // namespace uofiles

#endif // UOFILES_MULTI_H
