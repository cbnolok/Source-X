/**
* @file map.h
* @brief The terrain of the maps in the UOP packages of the newer clients (mapNLegacyMUL.uop).
*
* mapN.mul is a sequence of 196-byte blocks, each the terrain of 8x8 cells (a u32 header, then per cell a u16 tile
*  and an i8 z), the blocks ordered column by column. The newer clients ship it as mapNLegacyMUL.uop instead: the
*  same bytes cut in chunks of 4096 blocks, the entry "build/mapNlegacymul/%08u.dat" holding chunk n. So block b is
*  block (b % 4096) of chunk (b / 4096).
*
* Only the entry table is read when the package is opened; the blocks are read on demand. The map dimensions are
*  not in the file: the caller knows how many blocks a map has.
*
* Every client stores the chunks uncompressed, and their blocks are read in place. A chunk stored with a codec
*  (uop_codec.h) is decoded whole when one of its blocks is read, and kept in a cache of the last four chunks
*  decoded (about 3 MB at most): the cache exists only for a package that has such a chunk.
*/

#ifndef UOFILES_MAP_H
#define UOFILES_MAP_H

#include "error.h"
#include "uop_package.h"
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace uofiles
{

inline constexpr std::uint32_t kMapBlockSize = 196;         ///< Bytes of a terrain block (8x8 cells).
inline constexpr std::uint32_t kMapUopChunkBlocks = 4096;   ///< Blocks in a full chunk of mapNLegacyMUL.uop.

/// "build/map%ulegacymul/%08u.dat", the name of chunk chunk of map map.
std::string map_uop_chunk_name(std::uint32_t map, std::uint32_t chunk);
/// uop_hash(map_uop_chunk_name(map, chunk)), without allocating.
std::uint64_t map_uop_chunk_hash(std::uint32_t map, std::uint32_t chunk) noexcept;

/// One chunk of mapNLegacyMUL.uop.
struct MapUopChunk
{
    std::uint64_t offset = 0;       ///< File offset of the payload of its entry: the first block, if uncompressed.
    std::uint32_t block_count = 0;  ///< Blocks in the chunk (4096, or fewer in a last chunk). For a compressed chunk
                                    ///<  other than the last, 4096 until it is decoded.
    std::uint32_t entry = 0;        ///< Index of its entry in package().entries().
};

/// mapNLegacyMUL.uop, version 4 or 5. The entry table can have empty slots anywhere (the 2026 Classic Client's
///  map0 and map1 do).
class MapUopFile
{
public:
    MapUopFile() noexcept;
    ~MapUopFile();
    MapUopFile(const MapUopFile&) = delete;
    MapUopFile& operator=(const MapUopFile&) = delete;

    /// Opens the package of map map and finds its chunks. The entries must be the chunks 0 to n-1 of that map, n the
    ///  number of entries, each of 1 to 4096 whole blocks: anything else fails the open rather than leave a hole in
    ///  the map. A compressed last chunk is decoded to know its blocks; the other compressed chunks are checked when
    ///  they are decoded.
    bool open(const std::string& path, std::uint32_t map, Error& err);
    void close() noexcept;

    bool is_open() const noexcept { return m_package.is_open(); }
    std::uint32_t map() const noexcept { return m_map; }
    const UopPackage& package() const noexcept { return m_package; }

    /// The chunks, by chunk number.
    std::span<const MapUopChunk> chunks() const noexcept { return m_chunks; }
    /// The blocks of the chunks, as if they were all full but the last: the size of mapN.mul in blocks.
    std::uint64_t block_count() const noexcept;
    /// The file offset of block block, or false when no chunk has it or its chunk is compressed.
    bool block_offset(std::uint32_t block, std::uint64_t& offset) const noexcept;
    /// Reads the 196 bytes of block block. Missing: no chunk has the block. Failed: the read failed, or the block's
    ///  chunk is compressed and does not decode to whole blocks. Safe from several threads; the reads of compressed
    ///  chunks take turns.
    ReadStatus read_block(std::uint32_t block, std::span<std::uint8_t, kMapBlockSize> out, Error& err) const;

private:
    struct ChunkCache;

    UopPackage m_package;
    std::vector<MapUopChunk> m_chunks;
    std::unique_ptr<ChunkCache> m_cache;    // Only for a package with compressed chunks.
    std::uint32_t m_map = 0;
};

} // namespace uofiles

#endif // UOFILES_MAP_H
