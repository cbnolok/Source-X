#include "uofiles/detail/bytes.h"
#include "uofiles/multi.h"
#include <bit>
#include <cstddef>
#include <cstring>
#include <utility>

namespace uofiles
{

namespace
{

constexpr std::size_t kIndexRecordSize = 12;

// The 16-byte record is MultiComponent field for field, so on a little-endian host it is copied whole.
static_assert(offsetof(MultiComponent, tile) == 0 && offsetof(MultiComponent, x) == 2 &&
              offsetof(MultiComponent, y) == 4 && offsetof(MultiComponent, z) == 6 &&
              offsetof(MultiComponent, flags) == 8 && offsetof(MultiComponent, flags2) == 12);

} // namespace

MulMultiLayout detect_mul_multi_layout(std::span<const MulIndexEntry> index) noexcept
{
    bool any = false;
    bool all12 = true;
    bool all16 = true;
    for (const MulIndexEntry& entry : index)
    {
        if (!entry.has_data())
            continue;
        any = true;
        all12 = all12 && (entry.data_length() % 12u) == 0;
        all16 = all16 && (entry.data_length() % 16u) == 0;
    }
    if (any && all16 && !all12)
        return MulMultiLayout::highseas16;
    if (any && all12 && !all16)
        return MulMultiLayout::classic12;
    return MulMultiLayout::automatic;
}

void decode_mul_multi(std::span<const std::uint8_t> bytes, MulMultiLayout layout, std::vector<MultiComponent>& out)
{
    out.clear();
    const std::size_t record = static_cast<std::size_t>(layout);
    if (record == 0)
        return;
    const std::size_t count = bytes.size() / record;
    out.resize(count);
    if (count == 0)
        return;

    if (layout == MulMultiLayout::highseas16 && std::endian::native == std::endian::little)
    {
        std::memcpy(out.data(), bytes.data(), count * sizeof(MultiComponent));
        return;
    }
    const std::uint8_t* p = bytes.data();
    for (MultiComponent& component : out)
    {
        component.tile = detail::load_u16(p);
        component.x = detail::load_i16(p + 2);
        component.y = detail::load_i16(p + 4);
        component.z = detail::load_i16(p + 6);
        component.flags = detail::load_u32(p + 8);
        component.flags2 = (record == 16) ? detail::load_u32(p + 12) : 0u;
        p += record;
    }
}

bool read_mul_index(const std::string& idx_path, std::vector<MulIndexEntry>& out, Error& err)
{
    out.clear();
    BinaryFile idx;
    if (!idx.open(idx_path, err))
        return false;
    const std::size_t count = static_cast<std::size_t>(idx.size() / kIndexRecordSize);
    std::vector<std::uint8_t> bytes(count * kIndexRecordSize);
    if (!idx.read_at(0, bytes.data(), bytes.size(), err))
        return false;

    out.resize(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        out[i].offset = detail::load_u32(bytes.data() + i * kIndexRecordSize);
        out[i].length = detail::load_u32(bytes.data() + i * kIndexRecordSize + 4);
    }
    return true;
}

bool MulMultiFile::open(const std::string& idx_path, const std::string& mul_path, MulMultiLayout layout, Error& err)
{
    close();
    std::vector<MulIndexEntry> index;
    if (!read_mul_index(idx_path, index, err))
        return false;
    if (layout == MulMultiLayout::automatic)
    {
        layout = detect_mul_multi_layout(index);
        if (layout == MulMultiLayout::automatic)
        {
            err.set(Errc::bad_format, "'" + idx_path + "': the entry lengths fit both or neither of the 12-byte and "
                                      "16-byte multi records; the layout must be given");
            return false;
        }
    }
    if (!m_mul.open(mul_path, err))
        return false;
    m_index = std::move(index);
    m_layout = layout;
    return true;
}

void MulMultiFile::close() noexcept
{
    m_mul.close();
    m_index.clear();
    m_index.shrink_to_fit();
    m_layout = MulMultiLayout::automatic;
}

const MulIndexEntry* MulMultiFile::index_entry(std::uint32_t id) const noexcept
{
    return (id < m_index.size()) ? &m_index[id] : nullptr;
}

bool MulMultiFile::has(std::uint32_t id) const noexcept
{
    const MulIndexEntry* entry = index_entry(id);
    return (entry != nullptr) && entry->has_data();
}

bool MulMultiFile::read_data(std::uint32_t offset, std::uint32_t length, std::vector<std::uint8_t>& out,
                             Error& err) const
{
    out.resize(length);
    return m_mul.read_at(offset, out.data(), out.size(), err);
}

ReadStatus MulMultiFile::read(std::uint32_t id, std::vector<MultiComponent>& out, Error& err,
                              ReadScratch* scratch) const
{
    out.clear();
    const MulIndexEntry* entry = index_entry(id);
    if ((entry == nullptr) || !entry->has_data())
        return ReadStatus::missing;

    std::vector<std::uint8_t> local;
    std::vector<std::uint8_t>& bytes = (scratch != nullptr) ? scratch->payload : local;
    if (!read_data(entry->offset, entry->data_length(), bytes, err))
    {
        err.message = "multi " + std::to_string(id) + ": " + err.message;
        return ReadStatus::failed;
    }
    decode_mul_multi(bytes, m_layout, out);
    return ReadStatus::found;
}

} // namespace uofiles
