/**
* @file uop_codec.h
* @brief The codecs of the UOP entry payloads: none, zlib, Mythic and zlib+BWT.
*
* The algorithms are those of uocf (UODynamapper lib/uocf, src/uop_container/compression.rs and codec.rs), which
*  reads and writes all four:
*  - zlib (1): a zlib stream.
*  - Mythic (2): u32 (length ^ 0x8E2C9A3D), then a move-to-front coded block: the 256 i32 counts of the payload's byte
*    values (1024 bytes), then one byte per payload byte, which rebuild the payload from the counts (a sort
*    transform). uocf first tries the payload as a zlib stream holding that, then as that directly.
*  - zlib+BWT (3): a zlib stream (the stage) of a u32 header, the same move-to-front coded block and one more byte,
*    which is never decoded. uocf also reads the stage stored without the zlib layer.
*
* What the clients' files show (no package of the clients found uses Mythic; the 2026 Classic Client's
*  gumpartLegacyMUL.uop and the 2026 Enhanced Client's Interface.uop and LocalizedStrings.uop use zlib+BWT):
*  - a zlib+BWT entry's size field is the length of the inflated stage, not of the decoded payload (uocf's writer puts
*    the decoded length there);
*  - the stage header is the decoded length ^ 0x8E2C9A3D (uocf's writer puts 0);
*  - the stage is 16396 bytes longer than the payload: past the coded bytes come 15368 that decode to zeros, the last
*    of them the byte never decoded. The decoder ignores what follows the coded bytes.
*/

#ifndef UOFILES_UOP_CODEC_H
#define UOFILES_UOP_CODEC_H

#include "error.h"
#include <cstdint>
#include <span>
#include <vector>

namespace uofiles
{

/// How an entry payload is stored.
enum class UopCompression : std::uint16_t
{
    none = 0,
    zlib = 1,
    mythic = 2,     ///< Mythic's codec: a move-to-front coded block with a length header.
    zlib_bwt = 3    ///< zlib over a move-to-front coded block.
};

/// The key the length headers of the Mythic and zlib+BWT payloads are xor-ed with.
inline constexpr std::uint32_t kUopLengthKey = 0x8E2C9A3Du;

/// Decodes a payload stored with codec compression (a UopCompression value, kept raw as in the entry table).
///  size is the entry's decompressed size field. The decoded length:
///  - none: the stored bytes, whatever size says;
///  - zlib: the stream must inflate to exactly size bytes;
///  - Mythic: the length the header declares, which the decoded block must match (size is not checked: no client file
///    shows what the clients put there);
///  - zlib+BWT: the length the symbol counts give; size must be either that (uocf's packages) or the length of the
///    inflated stage (the clients'), and a nonzero stage header must declare that length.
///  stage, when given, holds the intermediate bytes (reuse it to avoid allocating per payload). out is left
///  unspecified on failure. Fails with Errc::unsupported on an unknown codec.
bool decode_uop_payload(std::uint16_t compression, std::span<const std::uint8_t> stored, std::uint32_t size,
                        std::vector<std::uint8_t>& out, Error& err, std::vector<std::uint8_t>* stage = nullptr);

/// The name of the codec ("zlib+BWT"), or nullptr for an unknown one.
const char* uop_compression_name(std::uint16_t compression) noexcept;

} // namespace uofiles

#endif // UOFILES_UOP_CODEC_H
