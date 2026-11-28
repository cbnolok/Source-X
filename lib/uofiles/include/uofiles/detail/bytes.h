/**
* @file bytes.h
* @brief Little-endian field loads from byte buffers (the UO files are little-endian on every platform).
*/

#ifndef UOFILES_DETAIL_BYTES_H
#define UOFILES_DETAIL_BYTES_H

#include <cstdint>

namespace uofiles::detail
{

inline std::uint16_t load_u16(const std::uint8_t* p) noexcept
{
    return static_cast<std::uint16_t>(static_cast<unsigned>(p[0]) | (static_cast<unsigned>(p[1]) << 8u));
}

inline std::int16_t load_i16(const std::uint8_t* p) noexcept
{
    return static_cast<std::int16_t>(load_u16(p));
}

inline std::uint32_t load_u32(const std::uint8_t* p) noexcept
{
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8u) |
           (static_cast<std::uint32_t>(p[2]) << 16u) | (static_cast<std::uint32_t>(p[3]) << 24u);
}

inline std::uint64_t load_u64(const std::uint8_t* p) noexcept
{
    return static_cast<std::uint64_t>(load_u32(p)) | (static_cast<std::uint64_t>(load_u32(p + 4)) << 32u);
}

} // namespace uofiles::detail

#endif // UOFILES_DETAIL_BYTES_H
