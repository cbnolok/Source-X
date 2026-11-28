/**
* @file binary_file.h
* @brief A read-only file with 64-bit offsets and positioned reads.
*/

#ifndef UOFILES_BINARY_FILE_H
#define UOFILES_BINARY_FILE_H

#include "error.h"
#include <cstddef>
#include <cstdint>
#include <string>

namespace uofiles
{

/// A file opened for reading. On Windows other processes can read it but not write it while it is open, as the
///  client files Sphere opens. Reads are positioned (offset + length): each is one pread (POSIX) or one ReadFile at
///  an offset (Windows), unbuffered, and several threads can read at once. Opening and closing must not run while
///  another thread reads.
class BinaryFile
{
public:
    BinaryFile() noexcept = default;
    ~BinaryFile();

    BinaryFile(const BinaryFile&) = delete;
    BinaryFile& operator=(const BinaryFile&) = delete;

    /// Opens path (closing a file opened before). On failure the object stays closed.
    bool open(const std::string& path, Error& err);
    void close() noexcept;

    bool is_open() const noexcept { return m_handle != kClosed; }
    const std::string& path() const noexcept { return m_path; }
    /// The size of the file when it was opened.
    std::uint64_t size() const noexcept { return m_size; }

    /// Reads exactly length bytes at offset into dst. Fails without reading when the range ends past the file.
    bool read_at(std::uint64_t offset, void* dst, std::size_t length, Error& err) const;

private:
#if defined(_WIN32)
    using Handle = void*;                   // A HANDLE.
    static constexpr Handle kClosed = nullptr;
#else
    using Handle = int;                     // A file descriptor.
    static constexpr Handle kClosed = -1;
#endif
    Handle m_handle = kClosed;
    std::uint64_t m_size = 0;
    std::string m_path;
};

} // namespace uofiles

#endif // UOFILES_BINARY_FILE_H
