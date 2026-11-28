#include "uofiles/uop_package.h"
#include "uofiles/detail/bytes.h"
#include "uofiles/uop_hash.h"
#include <algorithm>
#include <unordered_set>

#if defined(UOFILES_ZLIB_SUBDIR_HEADER)
#   include <zlib/zlib.h>
#else
#   include <zlib.h>
#endif

namespace uofiles
{

namespace
{

constexpr std::uint32_t kMagic = 0x0050594Du;   // "MYP\0"
constexpr std::size_t kHeaderFieldsSize = 28;   // magic .. used entry count
constexpr std::size_t kBlockHeaderSize = 12;    // u32 slot count, u64 next block
constexpr std::size_t kSlotSize = 34;

} // namespace

bool UopPackage::open(const std::string& path, Error& err)
{
    close();
    if (!m_file.open(path, err))
        return false;

    std::uint8_t header[kHeaderFieldsSize];
    if (m_file.size() < sizeof(header))
    {
        err.set(Errc::bad_format, "'" + path + "' is too small for a UOP package");
        close();
        return false;
    }
    if (!m_file.read_at(0, header, sizeof(header), err))
    {
        close();
        return false;
    }
    if (detail::load_u32(header) != kMagic)
    {
        err.set(Errc::bad_format, "'" + path + "' is not a UOP package (no MYP signature)");
        close();
        return false;
    }
    m_version = detail::load_u32(header + 4);
    if (m_version < 4 || m_version > 5)
    {
        err.set(Errc::unsupported, "'" + path + "': UOP version " + std::to_string(m_version) +
                                       " (versions 4 and 5 are read)");
        close();
        return false;
    }
    m_declared_count = detail::load_u32(header + 24);
    if (!read_table(detail::load_u64(header + 12), err))
    {
        close();
        return false;
    }
    return true;
}

void UopPackage::close() noexcept
{
    m_file.close();
    m_entries.clear();
    m_entries.shrink_to_fit();
    m_version = 0;
    m_declared_count = 0;
}

bool UopPackage::read_table(std::uint64_t first_block, Error& err)
{
    const std::string& path = m_file.path();
    const std::uint64_t file_size = m_file.size();
    std::vector<std::uint8_t> slots;
    std::unordered_set<std::uint64_t> visited;
    std::uint32_t slot_index = 0;

    for (std::uint64_t address = first_block; address != 0;)
    {
        if (!visited.insert(address).second)
        {
            err.set(Errc::bad_format, "'" + path + "': the entry table loops (block at " + std::to_string(address) + ")");
            return false;
        }
        if (address > file_size || kBlockHeaderSize > file_size - address)
        {
            err.set(Errc::bad_format, "'" + path + "': entry table block at " + std::to_string(address) +
                                          " starts past the file");
            return false;
        }
        std::uint8_t block_header[kBlockHeaderSize];
        if (!m_file.read_at(address, block_header, sizeof(block_header), err))
            return false;
        const std::uint32_t slot_count = detail::load_u32(block_header);
        const std::uint64_t next = detail::load_u64(block_header + 4);
        const std::uint64_t slots_size = std::uint64_t(slot_count) * kSlotSize;
        if (slots_size > file_size - address - kBlockHeaderSize)
        {
            err.set(Errc::bad_format, "'" + path + "': entry table block at " + std::to_string(address) +
                                          " ends past the file (" + std::to_string(slot_count) + " slots)");
            return false;
        }
        slots.resize(static_cast<std::size_t>(slots_size));
        if (!m_file.read_at(address + kBlockHeaderSize, slots.data(), slots.size(), err))
            return false;

        for (std::uint32_t i = 0; i < slot_count; ++i, ++slot_index)
        {
            const std::uint8_t* p = slots.data() + std::size_t(i) * kSlotSize;
            UopEntry entry;
            entry.header_offset = detail::load_u64(p);
            entry.header_size = detail::load_u32(p + 8);
            entry.stored_size = detail::load_u32(p + 12);
            entry.size = detail::load_u32(p + 16);
            entry.hash = detail::load_u64(p + 20);
            entry.data_hash = detail::load_u32(p + 28);
            entry.compression = detail::load_u16(p + 32);
            entry.slot = slot_index;
            if (entry.header_offset == 0)
                continue;   // An empty slot: no data block can start at the package header.
            if (entry.header_offset > file_size || entry.header_size > file_size - entry.header_offset ||
                entry.stored_size > file_size - entry.payload_offset())
            {
                err.set(Errc::bad_format, "'" + path + "': the entry in slot " + std::to_string(slot_index) +
                                              " ends past the file");
                return false;
            }
            m_entries.push_back(entry);
        }
        address = next;
    }

    std::stable_sort(m_entries.begin(), m_entries.end(),
                     [](const UopEntry& lhs, const UopEntry& rhs) { return lhs.hash < rhs.hash; });
    const auto duplicate = std::adjacent_find(m_entries.begin(), m_entries.end(),
                                              [](const UopEntry& lhs, const UopEntry& rhs) { return lhs.hash == rhs.hash; });
    if (duplicate != m_entries.end())
    {
        err.set(Errc::bad_format, "'" + path + "': the entries in slots " + std::to_string(duplicate->slot) + " and " +
                                      std::to_string((duplicate + 1)->slot) + " have the same hash");
        return false;
    }
    return true;
}

const UopEntry* UopPackage::find(std::uint64_t hash) const noexcept
{
    const auto it = std::lower_bound(m_entries.begin(), m_entries.end(), hash,
                                     [](const UopEntry& entry, std::uint64_t value) { return entry.hash < value; });
    return (it != m_entries.end() && it->hash == hash) ? &*it : nullptr;
}

const UopEntry* UopPackage::find(std::string_view name) const noexcept
{
    return find(uop_hash(name));
}

bool UopPackage::read_stored(const UopEntry& entry, std::vector<std::uint8_t>& out, Error& err) const
{
    out.resize(entry.stored_size);
    return m_file.read_at(entry.payload_offset(), out.data(), out.size(), err);
}

bool UopPackage::read_stored_at(const UopEntry& entry, std::uint64_t offset, std::span<std::uint8_t> out,
                                Error& err) const
{
    if ((offset > entry.stored_size) || (out.size() > entry.stored_size - offset))
    {
        err.set(Errc::read_failed, "'" + m_file.path() + "': " + std::to_string(out.size()) + " bytes at " +
                                       std::to_string(offset) + " of the payload in slot " + std::to_string(entry.slot) +
                                       ", which has " + std::to_string(entry.stored_size));
        return false;
    }
    return m_file.read_at(entry.payload_offset() + offset, out.data(), out.size(), err);
}

bool UopPackage::read(const UopEntry& entry, std::vector<std::uint8_t>& out, Error& err,
                      std::vector<std::uint8_t>* scratch) const
{
    switch (static_cast<UopCompression>(entry.compression))
    {
        case UopCompression::none:
            return read_stored(entry, out, err);

        case UopCompression::zlib:
        {
            std::vector<std::uint8_t> local;
            std::vector<std::uint8_t>& packed = (scratch != nullptr) ? *scratch : local;
            if (!read_stored(entry, packed, err))
                return false;
            out.resize(entry.size);
            if (entry.size == 0)
                return true;
            uLongf unpacked_size = static_cast<uLongf>(entry.size);
            const int result = uncompress(out.data(), &unpacked_size, packed.data(), static_cast<uLong>(packed.size()));
            if (result != Z_OK || unpacked_size != entry.size)
            {
                err.set(Errc::decompress_failed, "'" + m_file.path() + "': the zlib payload in slot " +
                                                     std::to_string(entry.slot) + " does not inflate to " +
                                                     std::to_string(entry.size) + " bytes (zlib result " +
                                                     std::to_string(result) + ")");
                return false;
            }
            return true;
        }

        default:
            err.set(Errc::unsupported, "'" + m_file.path() + "': the payload in slot " + std::to_string(entry.slot) +
                                           " uses compression " + std::to_string(entry.compression) +
                                           " (only none and zlib are read)");
            return false;
    }
}

} // namespace uofiles
