#include "uofiles/map.h"
#include "uofiles/uop_hash.h"
#include <cstdio>
#include <limits>
#include <string_view>
#include <utility>

namespace uofiles
{

namespace
{

// Writes "build/map%ulegacymul/%08u.dat" to buffer, returning its length.
std::size_t format_chunk_name(char (&buffer)[48], std::uint32_t map, std::uint32_t chunk) noexcept
{
    const int length = std::snprintf(buffer, sizeof(buffer), "build/map%ulegacymul/%08u.dat", static_cast<unsigned>(map),
                                     static_cast<unsigned>(chunk));
    return (length > 0) ? static_cast<std::size_t>(length) : 0;
}

} // namespace

std::string map_uop_chunk_name(std::uint32_t map, std::uint32_t chunk)
{
    char buffer[48];
    return std::string(buffer, format_chunk_name(buffer, map, chunk));
}

std::uint64_t map_uop_chunk_hash(std::uint32_t map, std::uint32_t chunk) noexcept
{
    char buffer[48];
    return uop_hash(std::string_view(buffer, format_chunk_name(buffer, map, chunk)));
}

bool MapUopFile::open(const std::string& path, std::uint32_t map, Error& err)
{
    close();
    if (!m_package.open(path, err))
        return false;

    const std::span<const UopEntry> entries = m_package.entries();
    // The largest chunk number whose first block is still a u32.
    constexpr std::size_t kMaxChunks = (std::size_t{std::numeric_limits<std::uint32_t>::max()} / kMapUopChunkBlocks) + 1;
    if (entries.size() > kMaxChunks)
    {
        err.set(Errc::bad_format, "'" + path + "': " + std::to_string(entries.size()) + " entries, more chunks than "
                                  "the blocks of a map can number");
        close();
        return false;
    }
    std::vector<MapUopChunk> chunks(entries.size());
    for (std::size_t chunk = 0; chunk < entries.size(); ++chunk)
    {
        const std::uint32_t chunk32 = static_cast<std::uint32_t>(chunk);
        const auto fail = [&](Errc code, const std::string& what) {
            err.set(code, "'" + path + "': " + map_uop_chunk_name(map, chunk32) + what);
            close();
            return false;
        };
        const UopEntry* entry = m_package.find(map_uop_chunk_hash(map, chunk32));
        if (entry == nullptr)
        {
            // n entries but chunk k < n missing: some entry is not one of the chunks 0 to n-1.
            return fail(Errc::bad_format, " is missing, while the package has " + std::to_string(entries.size()) +
                                          " entries (not the chunks of map " + std::to_string(map) + " from 0 on)");
        }
        if (entry->compression != static_cast<std::uint16_t>(UopCompression::none) || entry->size != entry->stored_size)
        {
            return fail(Errc::unsupported, " is compressed (method " + std::to_string(entry->compression) +
                                           "): the map chunks are read in place");
        }
        if (entry->stored_size == 0 || (entry->stored_size % kMapBlockSize) != 0 ||
            entry->stored_size / kMapBlockSize > kMapUopChunkBlocks)
        {
            return fail(Errc::bad_format, " has " + std::to_string(entry->stored_size) + " bytes, not 1 to " +
                                          std::to_string(kMapUopChunkBlocks) + " blocks of " +
                                          std::to_string(kMapBlockSize));
        }
        chunks[chunk].offset = entry->payload_offset();
        chunks[chunk].block_count = entry->stored_size / kMapBlockSize;
        chunks[chunk].entry = static_cast<std::uint32_t>(entry - entries.data());
    }
    m_chunks = std::move(chunks);
    m_map = map;
    return true;
}

void MapUopFile::close() noexcept
{
    m_package.close();
    m_chunks.clear();
    m_chunks.shrink_to_fit();
    m_map = 0;
}

std::uint64_t MapUopFile::block_count() const noexcept
{
    if (m_chunks.empty())
        return 0;
    return std::uint64_t{kMapUopChunkBlocks} * (m_chunks.size() - 1) + m_chunks.back().block_count;
}

bool MapUopFile::block_offset(std::uint32_t block, std::uint64_t& offset) const noexcept
{
    const std::size_t chunk = block / kMapUopChunkBlocks;
    const std::uint32_t in_chunk = block % kMapUopChunkBlocks;
    if (chunk >= m_chunks.size() || in_chunk >= m_chunks[chunk].block_count)
        return false;
    offset = m_chunks[chunk].offset + std::uint64_t{in_chunk} * kMapBlockSize;
    return true;
}

ReadStatus MapUopFile::read_block(std::uint32_t block, std::span<std::uint8_t, kMapBlockSize> out, Error& err) const
{
    const std::size_t chunk = block / kMapUopChunkBlocks;
    const std::uint32_t in_chunk = block % kMapUopChunkBlocks;
    if (chunk >= m_chunks.size() || in_chunk >= m_chunks[chunk].block_count)
        return ReadStatus::missing;
    const UopEntry& entry = m_package.entries()[m_chunks[chunk].entry];
    if (!m_package.read_stored_at(entry, std::uint64_t{in_chunk} * kMapBlockSize, out, err))
    {
        err.message = "map " + std::to_string(m_map) + " block " + std::to_string(block) + ": " + err.message;
        return ReadStatus::failed;
    }
    return ReadStatus::found;
}

} // namespace uofiles
