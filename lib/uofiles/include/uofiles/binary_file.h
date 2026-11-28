/**
* @file binary_file.h
* @brief A read-only file with 64-bit offsets and positioned reads.
*/

#ifndef UOFILES_BINARY_FILE_H
#define UOFILES_BINARY_FILE_H

#include "error.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

namespace uofiles
{

/// A file opened for reading. On Windows other processes can read it but not write it while it is open, as the
///  client files Sphere opens. Reads are positioned (offset + length) and safe to call from several threads.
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

    bool is_open() const noexcept { return m_file != nullptr; }
    const std::string& path() const noexcept { return m_path; }
    /// The size of the file when it was opened.
    std::uint64_t size() const noexcept { return m_size; }

    /// Reads exactly length bytes at offset into dst. Fails without reading when the range ends past the file.
    bool read_at(std::uint64_t offset, void* dst, std::size_t length, Error& err) const;

private:
    std::FILE* m_file = nullptr;
    std::uint64_t m_size = 0;
    std::string m_path;
    mutable std::mutex m_mutex;   // A positioned read is a seek and a read on the shared FILE.
};

} // namespace uofiles

#endif // UOFILES_BINARY_FILE_H
