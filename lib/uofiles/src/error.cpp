#include "uofiles/error.h"

namespace uofiles
{

const char* errc_name(Errc code) noexcept
{
    switch (code)
    {
        case Errc::ok:                  return "ok";
        case Errc::open_failed:         return "open failed";
        case Errc::read_failed:         return "read failed";
        case Errc::bad_format:          return "bad format";
        case Errc::unsupported:         return "unsupported";
        case Errc::decompress_failed:   return "decompression failed";
    }
    return "unknown error";
}

} // namespace uofiles
