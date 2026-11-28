#include "uofiles/uop_codec.h"
#include "uofiles/detail/bytes.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <numeric>
#include <string>

#if defined(UOFILES_ZLIB_SUBDIR_HEADER)
#   include <zlib/zlib.h>
#else
#   include <zlib.h>
#endif

namespace uofiles
{

namespace
{

constexpr std::size_t kCountsSize = 256 * 4;    // The i32 counts of the byte values, ahead of the coded bytes.

// Inflates the zlib stream at the start of in into out. hint: the expected length (0: unknown). Bytes past the end of
//  the stream are ignored.
bool inflate_stream(std::span<const std::uint8_t> in, std::size_t hint, std::vector<std::uint8_t>& out, Error& err)
{
    constexpr std::size_t kMaxOut = std::numeric_limits<std::uint32_t>::max();
    if (in.size() > std::numeric_limits<uInt>::max())
    {
        err.set(Errc::decompress_failed, "a zlib stream of " + std::to_string(in.size()) + " bytes");
        return false;
    }
    z_stream stream{};
    if (inflateInit(&stream) != Z_OK)
    {
        err.set(Errc::decompress_failed, "zlib's inflateInit failed");
        return false;
    }
    stream.next_in = const_cast<Bytef*>(in.data());     // zlib's API is not const-correct; it does not write there.
    stream.avail_in = static_cast<uInt>(in.size());

    std::size_t capacity = std::clamp<std::size_t>(hint, 1, kMaxOut);
    out.resize(capacity);
    std::size_t produced = 0;
    int result = Z_OK;
    for (;;)
    {
        if (produced == capacity)
        {
            if (capacity == kMaxOut)
                break;
            capacity = (capacity > kMaxOut / 2) ? kMaxOut : capacity * 2;
            out.resize(capacity);
        }
        stream.next_out = out.data() + produced;
        stream.avail_out = static_cast<uInt>(std::min<std::size_t>(capacity - produced, std::numeric_limits<uInt>::max()));
        const uInt before = stream.avail_out;
        result = inflate(&stream, Z_NO_FLUSH);
        produced += before - stream.avail_out;
        if (result != Z_OK)
            break;
    }
    inflateEnd(&stream);
    if (result != Z_STREAM_END)
    {
        err.set(Errc::decompress_failed, (result == Z_OK || result == Z_BUF_ERROR)
                                             ? std::string("the zlib stream is truncated")
                                             : "the zlib stream is corrupt (zlib result " + std::to_string(result) + ")");
        return false;
    }
    out.resize(produced);
    return true;
}

// Move-to-front decoding, in place: each byte is the index of its symbol in a list of the 256 byte values, which then
//  moves to the front.
void move_to_front_decode(std::uint8_t* data, std::size_t length) noexcept
{
    std::uint8_t symbols[256];
    std::iota(std::begin(symbols), std::end(symbols), std::uint8_t{0});
    for (std::size_t i = 0; i < length; ++i)
    {
        const std::uint8_t index = data[i];
        const std::uint8_t symbol = symbols[index];
        std::memmove(symbols + 1, symbols, index);
        symbols[0] = symbol;
        data[i] = symbol;
    }
}

// Rebuilds a payload from its counts and coded bytes (uocf's internal_decompress, which both codecs share): in[0, 1024)
//  are the i32 counts of the byte values, the coded bytes follow, and what follows those is ignored.
bool sort_transform_decode(const std::uint8_t* in, std::size_t in_size, std::vector<std::uint8_t>& out, Error& err)
{
    if (in_size < kCountsSize)
    {
        err.set(Errc::bad_format, "the coded block has " + std::to_string(in_size) + " bytes, less than its " +
                                      std::to_string(kCountsSize) + "-byte table of counts");
        return false;
    }
    std::size_t counts[256];
    std::uint64_t sum = 0;
    unsigned nonzero = 0;
    for (unsigned i = 0; i < 256; ++i)
    {
        const auto count = static_cast<std::int32_t>(detail::load_u32(in + std::size_t{i} * 4));
        if (count < 0)
        {
            err.set(Errc::bad_format, "the count of byte " + std::to_string(i) + " is negative (" +
                                          std::to_string(count) + ")");
            return false;
        }
        sum += static_cast<std::uint32_t>(count);
        nonzero += (count != 0) ? 1u : 0u;
    }
    const std::uint8_t* coded = in + kCountsSize;
    const std::size_t coded_size = in_size - kCountsSize;
    if (sum > coded_size)
    {
        err.set(Errc::bad_format, "the counts add up to " + std::to_string(sum) + " bytes, but " +
                                      std::to_string(coded_size) + " coded bytes follow them");
        return false;
    }
    // Each count is at most the sum, which fits a size_t now.
    for (unsigned i = 0; i < 256; ++i)
        counts[i] = static_cast<std::size_t>(detail::load_u32(in + std::size_t{i} * 4));
    out.resize(static_cast<std::size_t>(sum));
    if (sum == 0)
        return true;

    // The byte values by descending count, the lower value first on equal counts (uocf's frequency()).
    std::uint8_t order[256];
    std::iota(std::begin(order), std::end(order), std::uint8_t{0});
    std::stable_sort(std::begin(order), std::end(order),
                     [&counts](std::uint8_t lhs, std::uint8_t rhs) { return counts[lhs] > counts[rhs]; });

    std::uint8_t symbols[256];
    std::iota(std::begin(symbols), std::end(symbols), std::uint8_t{0});
    std::size_t next[256] = {};     // Per byte value: the position of its next coded byte,
    std::size_t end[256] = {};      //  and the end of its run of coded bytes.
    std::size_t start = 0;
    for (unsigned i = 0; i < nonzero; ++i)
    {
        const std::uint8_t value = order[i];
        symbols[coded[start]] = value;
        next[value] = start + 1;
        start += counts[value];
        end[value] = start;
    }

    unsigned live = nonzero;
    std::uint8_t value = symbols[0];
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        out[i] = value;
        if (next[value] < end[value])
        {
            const std::uint8_t index = coded[next[value]];
            ++next[value];
            if (index != 0)
            {
                std::memmove(symbols, symbols + 1, index);
                symbols[index] = value;
                value = symbols[0];
            }
        }
        else if (live > 0)
        {
            --live;
            std::memmove(symbols, symbols + 1, live);
            value = symbols[0];
        }
    }
    return true;
}

// A Mythic payload, in buffer (overwritten): u32 length ^ key, then the move-to-front coded block.
bool decode_mythic_block(std::vector<std::uint8_t>& buffer, std::vector<std::uint8_t>& out, Error& err)
{
    if (buffer.size() < 4)
    {
        err.set(Errc::bad_format, "a Mythic payload of " + std::to_string(buffer.size()) + " bytes has no header");
        return false;
    }
    const std::uint32_t length = detail::load_u32(buffer.data()) ^ kUopLengthKey;
    move_to_front_decode(buffer.data() + 4, buffer.size() - 4);
    if (!sort_transform_decode(buffer.data() + 4, buffer.size() - 4, out, err))
        return false;
    if (out.size() != length)
    {
        err.set(Errc::bad_format, "the Mythic payload decodes to " + std::to_string(out.size()) +
                                      " bytes, its header declares " + std::to_string(length));
        return false;
    }
    return true;
}

// A zlib+BWT stage, in buffer (overwritten): u32 header, the move-to-front coded block, and a last byte not decoded.
bool decode_bwt_stage(std::vector<std::uint8_t>& buffer, std::vector<std::uint8_t>& out, Error& err)
{
    if (buffer.size() < 5)
    {
        err.set(Errc::bad_format, "a zlib+BWT stage of " + std::to_string(buffer.size()) + " bytes");
        return false;
    }
    const std::uint32_t header = detail::load_u32(buffer.data());
    const std::size_t coded_size = buffer.size() - 5;
    move_to_front_decode(buffer.data() + 4, coded_size);
    if (!sort_transform_decode(buffer.data() + 4, coded_size, out, err))
        return false;
    if (header != 0 && (header ^ kUopLengthKey) != out.size())
    {
        err.set(Errc::bad_format, "the zlib+BWT payload decodes to " + std::to_string(out.size()) +
                                      " bytes, its header declares " + std::to_string(header ^ kUopLengthKey));
        return false;
    }
    return true;
}

// The failure of both readings of a Mythic or zlib+BWT payload: inside a zlib stream and as stored. The code is the
//  one of the zlib reading when the payload inflated (it is a zlib stream), else of the plain one.
void report_both(bool inflated, const Error& wrapped, const Error& plain, Error& err)
{
    err.set(inflated ? wrapped.code : plain.code,
            "as a zlib stream, " + wrapped.message + "; as stored, " + plain.message);
}

} // namespace

const char* uop_compression_name(std::uint16_t compression) noexcept
{
    switch (static_cast<UopCompression>(compression))
    {
        case UopCompression::none:      return "none";
        case UopCompression::zlib:      return "zlib";
        case UopCompression::mythic:    return "Mythic";
        case UopCompression::zlib_bwt:  return "zlib+BWT";
    }
    return nullptr;
}

bool decode_uop_payload(std::uint16_t compression, std::span<const std::uint8_t> stored, std::uint32_t size,
                        std::vector<std::uint8_t>& out, Error& err, std::vector<std::uint8_t>* stage)
{
    std::vector<std::uint8_t> local;
    std::vector<std::uint8_t>& buffer = (stage != nullptr) ? *stage : local;
    switch (static_cast<UopCompression>(compression))
    {
        case UopCompression::none:
            out.assign(stored.begin(), stored.end());
            return true;

        case UopCompression::zlib:
        {
            out.resize(size);
            if (size == 0)
                return true;
            uLongf unpacked_size = static_cast<uLongf>(size);
            const int result = uncompress(out.data(), &unpacked_size, stored.data(), static_cast<uLong>(stored.size()));
            if (result != Z_OK || unpacked_size != size)
            {
                err.set(Errc::decompress_failed, "the zlib payload does not inflate to " + std::to_string(size) +
                                                     " bytes (zlib result " + std::to_string(result) + ")");
                return false;
            }
            return true;
        }

        case UopCompression::mythic:
        {
            // As uocf: the coded block inside a zlib stream, failing that the coded block as stored.
            Error wrapped;
            const bool inflated = inflate_stream(stored, stored.size(), buffer, wrapped);
            if (inflated && decode_mythic_block(buffer, out, wrapped))
                return true;
            buffer.assign(stored.begin(), stored.end());
            Error plain;
            if (decode_mythic_block(buffer, out, plain))
                return true;
            report_both(inflated, wrapped, plain, err);
            return false;
        }

        case UopCompression::zlib_bwt:
        {
            // As uocf: the stage inside a zlib stream (every client file), failing that the stage as stored.
            Error wrapped;
            const bool inflated = inflate_stream(stored, size, buffer, wrapped);
            std::size_t stage_size = buffer.size();
            if (!inflated || !decode_bwt_stage(buffer, out, wrapped))
            {
                buffer.assign(stored.begin(), stored.end());
                stage_size = buffer.size();
                Error plain;
                if (!decode_bwt_stage(buffer, out, plain))
                {
                    report_both(inflated, wrapped, plain, err);
                    return false;
                }
            }
            if (size != out.size() && size != stage_size)
            {
                err.set(Errc::bad_format, "the zlib+BWT payload decodes to " + std::to_string(out.size()) +
                                              " bytes from a stage of " + std::to_string(stage_size) +
                                              ", but the entry's size is " + std::to_string(size));
                return false;
            }
            return true;
        }
    }
    err.set(Errc::unsupported, "unknown compression " + std::to_string(compression));
    return false;
}

} // namespace uofiles
