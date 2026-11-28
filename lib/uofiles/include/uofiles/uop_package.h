/**
* @file uop_package.h
* @brief The UOP ("MYP") package: the container of the newer client files.
*
* Layout (little-endian), versions 4 and 5:
*  - Header: "MYP\0", u32 version, u32 signature (0xFD23EC43), u64 offset of the first entry table block,
*    u32 block capacity, u32 number of used entries. Version 4 headers are 40 bytes, version 5 ones 512; the
*    fields above are the same.
*  - Entry table: a chain of blocks, each u32 slot count, u64 offset of the next block (0 ends the chain), then the
*    slots of 34 bytes: u64 data block offset, u32 data block header size, u32 stored size, u32 decompressed size,
*    u64 filename hash, u32 data block hash, i16 compression. An all-zero slot is empty; version 5 packages can have
*    empty slots between used ones, and the table can follow the payloads.
*  - The payload of an entry starts after its data block header (a timestamp in version 4, a signature in 5).
*
* Only the table is read when the package is opened; the payloads are read on demand.
*/

#ifndef UOFILES_UOP_PACKAGE_H
#define UOFILES_UOP_PACKAGE_H

#include "binary_file.h"
#include "error.h"
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace uofiles
{

/// How an entry payload is stored.
enum class UopCompression : std::uint16_t
{
    none = 0,
    zlib = 1,
    mythic = 2,     ///< Mythic's own codec (not read by this library).
    zlib_bwt = 3    ///< zlib over a Burrows-Wheeler transform (not read by this library).
};

/// One used slot of the entry table.
struct UopEntry
{
    std::uint64_t hash = 0;             ///< uop_hash() of the entry name.
    std::uint64_t header_offset = 0;    ///< File offset of the data block header.
    std::uint32_t header_size = 0;      ///< Size of that header; the payload follows it.
    std::uint32_t stored_size = 0;      ///< Payload bytes in the file.
    std::uint32_t size = 0;             ///< Payload bytes once decompressed.
    std::uint32_t data_hash = 0;        ///< The table's hash of the data block (not checked).
    std::uint32_t slot = 0;             ///< Position in the entry table, counting the empty slots.
    std::uint16_t compression = 0;      ///< A UopCompression value, kept raw.

    std::uint64_t payload_offset() const noexcept { return header_offset + header_size; }
};

class UopPackage
{
public:
    UopPackage() = default;
    UopPackage(const UopPackage&) = delete;
    UopPackage& operator=(const UopPackage&) = delete;

    /// Opens the package and reads its entry table. Fails on a file that is not a version 4 or 5 package, on a
    ///  table that runs past the file or loops, on an entry whose payload runs past the file and on two entries
    ///  with the same hash.
    bool open(const std::string& path, Error& err);
    void close() noexcept;

    bool is_open() const noexcept { return m_file.is_open(); }
    const std::string& path() const noexcept { return m_file.path(); }
    std::uint32_t version() const noexcept { return m_version; }
    /// The number of used entries the header declares (not checked against the table).
    std::uint32_t declared_entry_count() const noexcept { return m_declared_count; }

    /// The used entries, sorted by hash.
    std::span<const UopEntry> entries() const noexcept { return m_entries; }
    const UopEntry* find(std::uint64_t hash) const noexcept;
    const UopEntry* find(std::string_view name) const noexcept;

    /// Reads the payload as stored in the file.
    bool read_stored(const UopEntry& entry, std::vector<std::uint8_t>& out, Error& err) const;
    /// Reads out.size() bytes of the stored payload, from offset (counted from the start of the payload). Fails when
    ///  they run past the stored size.
    bool read_stored_at(const UopEntry& entry, std::uint64_t offset, std::span<std::uint8_t> out, Error& err) const;
    /// Reads the payload and decompresses it. A zlib payload must inflate to exactly entry.size bytes.
    ///  scratch, when given, holds the compressed bytes (reuse it to avoid an allocation per read).
    bool read(const UopEntry& entry, std::vector<std::uint8_t>& out, Error& err,
              std::vector<std::uint8_t>* scratch = nullptr) const;

private:
    bool read_table(std::uint64_t first_block, Error& err);

    BinaryFile m_file;
    std::vector<UopEntry> m_entries;
    std::uint32_t m_version = 0;
    std::uint32_t m_declared_count = 0;
};

} // namespace uofiles

#endif // UOFILES_UOP_PACKAGE_H
