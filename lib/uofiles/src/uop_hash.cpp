#include "uofiles/uop_hash.h"
#include "uofiles/detail/bytes.h"
#include <cstring>

namespace uofiles
{

namespace
{

constexpr std::uint32_t rot(std::uint32_t value, unsigned bits) noexcept
{
    return (value << bits) | (value >> (32u - bits));
}

} // namespace

// lookup3.c, Bob Jenkins, May 2006, public domain: hashlittle2(), on the byte-wise path.
std::uint64_t uop_hash(std::string_view name) noexcept
{
    const auto* key = reinterpret_cast<const std::uint8_t*>(name.data());
    std::size_t length = name.size();

    std::uint32_t a = 0xDEADBEEFu + static_cast<std::uint32_t>(length);
    std::uint32_t b = a;
    std::uint32_t c = a;
    if (length == 0)
        return static_cast<std::uint64_t>(c) << 32u;

    while (length > 12)
    {
        a += detail::load_u32(key);
        b += detail::load_u32(key + 4);
        c += detail::load_u32(key + 8);
        // mix(a, b, c)
        a -= c;  a ^= rot(c, 4);   c += b;
        b -= a;  b ^= rot(a, 6);   a += c;
        c -= b;  c ^= rot(b, 8);   b += a;
        a -= c;  a ^= rot(c, 16);  c += b;
        b -= a;  b ^= rot(a, 19);  a += c;
        c -= b;  c ^= rot(b, 4);   b += a;
        length -= 12;
        key += 12;
    }

    // The last 1 to 12 bytes, zero-padded.
    std::uint8_t tail[12] = {};
    std::memcpy(tail, key, length);
    a += detail::load_u32(tail);
    b += detail::load_u32(tail + 4);
    c += detail::load_u32(tail + 8);
    // final(a, b, c)
    c ^= b;  c -= rot(b, 14);
    a ^= c;  a -= rot(c, 11);
    b ^= a;  b -= rot(a, 25);
    c ^= b;  c -= rot(b, 16);
    a ^= c;  a -= rot(c, 4);
    b ^= a;  b -= rot(a, 14);
    c ^= b;  c -= rot(b, 24);

    return (static_cast<std::uint64_t>(b) << 32u) | c;
}

} // namespace uofiles
