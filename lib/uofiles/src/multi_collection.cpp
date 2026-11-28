#include "uofiles/detail/bytes.h"
#include "uofiles/multi.h"
#include "uofiles/uop_hash.h"
#include <algorithm>
#include <cstdio>

namespace uofiles
{

namespace
{

constexpr std::size_t kEntryHeaderSize = 8;     // u32 id, u32 part count
constexpr std::size_t kPartSize = 14;           // u16 tile, 3 x i16, u8 not_drawn, u8 flag2, u32 string count
constexpr std::size_t kKrPartSize = 13;         // no flag2

// Writes "build/multicollection/%06u.bin" to buffer, returning its length.
std::size_t format_entry_name(char (&buffer)[48], std::uint32_t id) noexcept
{
    const int length = std::snprintf(buffer, sizeof(buffer), "build/multicollection/%06u.bin", static_cast<unsigned>(id));
    return (length > 0) ? static_cast<std::size_t>(length) : 0;
}

} // namespace

std::string multi_collection_entry_name(std::uint32_t id)
{
    char buffer[48];
    return std::string(buffer, format_entry_name(buffer, id));
}

std::uint64_t multi_collection_entry_hash(std::uint32_t id) noexcept
{
    char buffer[48];
    return uop_hash(std::string_view(buffer, format_entry_name(buffer, id)));
}

bool decode_multi_collection(std::span<const std::uint8_t> bytes, MultiCollectionDialect dialect,
                             std::vector<MultiComponent>& out, Error& err, std::uint32_t* stored_id,
                             std::vector<MultiStringRef>* strings)
{
    out.clear();
    if (strings != nullptr)
        strings->clear();
    if (bytes.size() < kEntryHeaderSize)
    {
        err.set(Errc::bad_format, "an entry of " + std::to_string(bytes.size()) + " bytes, shorter than its header");
        return false;
    }
    const bool kr = (dialect == MultiCollectionDialect::kingdom_reborn);
    const std::size_t part_size = kr ? kKrPartSize : kPartSize;
    const std::uint32_t count = detail::load_u32(bytes.data() + 4);
    if (stored_id != nullptr)
        *stored_id = detail::load_u32(bytes.data());
    out.reserve(std::min<std::size_t>(count, (bytes.size() - kEntryHeaderSize) / part_size));

    std::size_t pos = kEntryHeaderSize;
    for (std::uint32_t i = 0; i < count; ++i)
    {
        if (bytes.size() - pos < part_size)
        {
            err.set(Errc::bad_format, "part " + std::to_string(i) + " of " + std::to_string(count) + " is truncated");
            out.clear();
            return false;
        }
        const std::uint8_t* p = bytes.data() + pos;
        MultiComponent component;
        component.tile = detail::load_u16(p);
        component.x = detail::load_i16(p + 2);
        component.y = detail::load_i16(p + 4);
        component.z = detail::load_i16(p + 6);
        component.flags = (p[8] != 0) ? 0u : 1u;    // not_drawn
        component.flags2 = kr ? 0u : p[9];
        const std::uint32_t string_count = detail::load_u32(p + part_size - 4);
        pos += part_size;
        if (string_count > (bytes.size() - pos) / 4)
        {
            err.set(Errc::bad_format, "the " + std::to_string(string_count) + " string ids of part " +
                                          std::to_string(i) + " are truncated");
            out.clear();
            return false;
        }
        if (strings != nullptr)
        {
            for (std::uint32_t k = 0; k < string_count; ++k)
                strings->push_back(MultiStringRef{i, detail::load_u32(bytes.data() + pos + std::size_t(k) * 4)});
        }
        pos += std::size_t(string_count) * 4;
        out.push_back(component);
    }
    if (pos != bytes.size())
    {
        err.set(Errc::bad_format, std::to_string(bytes.size() - pos) + " bytes after the last of " +
                                      std::to_string(count) + " parts");
        out.clear();
        return false;
    }
    return true;
}

bool MultiCollectionFile::open(const std::string& path, Error& err, MultiCollectionDialect dialect)
{
    close();
    if (!m_package.open(path, err))
        return false;
    m_dialect = dialect;
    return true;
}

void MultiCollectionFile::close() noexcept
{
    m_package.close();
    m_dialect = MultiCollectionDialect::standard;
}

bool MultiCollectionFile::has(std::uint32_t id) const noexcept
{
    return m_package.find(multi_collection_entry_hash(id)) != nullptr;
}

ReadStatus MultiCollectionFile::read(std::uint32_t id, std::vector<MultiComponent>& out, Error& err,
                                     ReadScratch* scratch, std::vector<MultiStringRef>* strings) const
{
    out.clear();
    if (strings != nullptr)
        strings->clear();
    const UopEntry* entry = m_package.find(multi_collection_entry_hash(id));
    if (entry == nullptr)
        return ReadStatus::missing;

    ReadScratch local;
    ReadScratch& buffers = (scratch != nullptr) ? *scratch : local;
    if (!m_package.read(*entry, buffers.payload, err, &buffers.uop))
    {
        err.message = "multi " + std::to_string(id) + ": " + err.message;
        return ReadStatus::failed;
    }
    if (!decode_multi_collection(buffers.payload, m_dialect, out, err, nullptr, strings))
    {
        err.message = "'" + m_package.path() + "', multi " + std::to_string(id) + ": " + err.message;
        return ReadStatus::failed;
    }
    return ReadStatus::found;
}

ReadStatus MultiCollectionFile::read_housing(std::vector<std::uint8_t>& out, Error& err) const
{
    out.clear();
    const UopEntry* entry = m_package.find(kMultiCollectionHousingName);
    if (entry == nullptr)
        return ReadStatus::missing;
    return m_package.read(*entry, out, err) ? ReadStatus::found : ReadStatus::failed;
}

ReadStatus MultiCollectionFile::read_housing(HousingTables& out, Error& err) const
{
    for (HousingTable& table : out.tables)
        table.clear();
    std::vector<std::uint8_t> bytes;
    const ReadStatus status = read_housing(bytes, err);
    if (status != ReadStatus::found)
        return status;
    if (!decode_housing_bin(bytes, out, err))
    {
        err.message = "'" + m_package.path() + "', " + err.message;
        return ReadStatus::failed;
    }
    return ReadStatus::found;
}

} // namespace uofiles
