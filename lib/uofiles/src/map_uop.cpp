#include "uofiles/map.h"
#include "uofiles/uop_hash.h"
#include <array>
#include <cstdio>
#include <cstring>
#include <limits>
#include <mutex>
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

// The checks of a chunk's length: 1 to 4096 whole blocks.
bool whole_blocks(std::uint64_t bytes) noexcept
{
    return bytes != 0 && (bytes % kMapBlockSize) == 0 && bytes / kMapBlockSize <= kMapUopChunkBlocks;
}

std::string blocks_error(const char* verb, std::uint64_t bytes)
{
    return std::string(" ") + verb + " " + std::to_string(bytes) + " bytes, not 1 to " +
           std::to_string(kMapUopChunkBlocks) + " blocks of " + std::to_string(kMapBlockSize);
}

constexpr std::uint32_t kNoChunk = std::numeric_limits<std::uint32_t>::max();

} // namespace

// The last chunks decoded, for the packages with compressed chunks.
struct MapUopFile::ChunkCache
{
    struct Slot
    {
        std::uint32_t chunk = kNoChunk;
        std::uint64_t last_use = 0;
        std::vector<std::uint8_t> bytes;
    };

    std::mutex mutex;
    std::array<Slot, 4> slots;
    std::uint64_t clock = 0;
    UopReadBuffers buffers;

    // The decoded bytes of chunk chunk (the entry given), decoding it into the least recently used slot if no slot
    //  has it. nullptr on failure.
    const Slot* get(const UopPackage& package, const UopEntry& entry, std::uint32_t chunk, Error& err)
    {
        Slot* found = nullptr;
        Slot* oldest = &slots[0];
        for (Slot& slot : slots)
        {
            if (slot.chunk == chunk)
            {
                found = &slot;
                break;
            }
            if (slot.last_use < oldest->last_use)
                oldest = &slot;
        }
        if (found == nullptr)
        {
            found = oldest;
            found->chunk = kNoChunk;
            if (!package.read(entry, found->bytes, err, &buffers))
                return nullptr;
            if (!whole_blocks(found->bytes.size()))
            {
                err.set(Errc::bad_format, "'" + package.path() + "': chunk " + std::to_string(chunk) +
                                              blocks_error("decodes to", found->bytes.size()));
                return nullptr;
            }
            found->chunk = chunk;
        }
        found->last_use = ++clock;
        return found;
    }
};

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

MapUopFile::MapUopFile() noexcept = default;
MapUopFile::~MapUopFile() = default;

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
        chunks[chunk].offset = entry->payload_offset();
        chunks[chunk].entry = static_cast<std::uint32_t>(entry - entries.data());
        if (entry->compression == static_cast<std::uint16_t>(UopCompression::none))
        {
            if (entry->size != entry->stored_size)
            {
                return fail(Errc::bad_format, " is stored uncompressed in " + std::to_string(entry->stored_size) +
                                              " bytes, but its size is " + std::to_string(entry->size));
            }
            if (!whole_blocks(entry->stored_size))
                return fail(Errc::bad_format, blocks_error("has", entry->stored_size));
            chunks[chunk].block_count = entry->stored_size / kMapBlockSize;
            continue;
        }
        if (uop_compression_name(entry->compression) == nullptr)
            return fail(Errc::unsupported, " is stored with an unknown codec (" + std::to_string(entry->compression) + ")");
        if (!m_cache)
            m_cache = std::make_unique<ChunkCache>();
        chunks[chunk].block_count = kMapUopChunkBlocks;     // Checked when the chunk is decoded.
        if (chunk + 1 == entries.size())
        {
            // The last chunk: its length is the size of the map.
            Error decode_err;
            const ChunkCache::Slot* slot = m_cache->get(m_package, *entry, chunk32, decode_err);
            if (slot == nullptr)
                return fail(decode_err.code, ": " + decode_err.message);
            chunks[chunk].block_count = static_cast<std::uint32_t>(slot->bytes.size() / kMapBlockSize);
        }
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
    m_cache.reset();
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
    if (m_cache && m_package.entries()[m_chunks[chunk].entry].compression !=
                       static_cast<std::uint16_t>(UopCompression::none))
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
    if (!m_cache || entry.compression == static_cast<std::uint16_t>(UopCompression::none))
    {
        if (!m_package.read_stored_at(entry, std::uint64_t{in_chunk} * kMapBlockSize, out, err))
        {
            err.message = "map " + std::to_string(m_map) + " block " + std::to_string(block) + ": " + err.message;
            return ReadStatus::failed;
        }
        return ReadStatus::found;
    }

    std::lock_guard<std::mutex> lock(m_cache->mutex);
    const ChunkCache::Slot* slot = m_cache->get(m_package, entry, static_cast<std::uint32_t>(chunk), err);
    if (slot == nullptr)
    {
        err.message = "map " + std::to_string(m_map) + " block " + std::to_string(block) + ": " + err.message;
        return ReadStatus::failed;
    }
    const std::size_t pos = std::size_t{in_chunk} * kMapBlockSize;
    if (pos >= slot->bytes.size())
        return ReadStatus::missing;     // A chunk of fewer blocks than it seemed before it was decoded.
    std::memcpy(out.data(), slot->bytes.data() + pos, kMapBlockSize);
    return ReadStatus::found;
}

} // namespace uofiles
