/**
* @file error.h
* @brief The error reporting of the uofiles library.
*
* The library throws no exceptions of its own: a call that can fail returns false (or a status) and fills an Error.
*  Only std::bad_alloc can escape from it. The caller decides how to report the message (Sphere writes it to its log).
*/

#ifndef UOFILES_ERROR_H
#define UOFILES_ERROR_H

#include <cstdint>
#include <string>
#include <utility>

namespace uofiles
{

/// The kind of failure.
enum class Errc : std::uint8_t
{
    ok = 0,
    open_failed,        ///< The file could not be opened.
    read_failed,        ///< A read failed, or asked for bytes past the end of the file.
    bad_format,         ///< The bytes do not follow the format.
    unsupported,        ///< A valid feature that the library does not read (a compression method, a version).
    decompress_failed   ///< A compressed payload did not inflate to its declared size.
};

/// A short English name of the code ("bad format").
const char* errc_name(Errc code) noexcept;

/// The outcome of a call that can fail. The message names the file and the place in it, when known.
struct Error
{
    Errc code = Errc::ok;
    std::string message;

    bool failed() const noexcept { return code != Errc::ok; }
    void clear() noexcept
    {
        code = Errc::ok;
        message.clear();
    }
    void set(Errc new_code, std::string new_message)
    {
        code = new_code;
        message = std::move(new_message);
    }
};

/// The result of reading one record (a multi, a map block) by its id.
enum class ReadStatus : std::uint8_t
{
    found,      ///< Read (a multi possibly with no components).
    missing,    ///< The file has no data for this id.
    failed      ///< The file has the id but it could not be read or decoded; the Error says why.
};

} // namespace uofiles

#endif // UOFILES_ERROR_H
