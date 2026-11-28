#if !defined(_WIN32) && !defined(_FILE_OFFSET_BITS)
#   define _FILE_OFFSET_BITS 64    // 64-bit off_t for pread and fstat on 32-bit POSIX targets
#endif

#include "uofiles/binary_file.h"
#include <cerrno>
#include <algorithm>
#include <system_error>

#if defined(_WIN32)
#   ifndef WIN32_LEAN_AND_MEAN
#       define WIN32_LEAN_AND_MEAN
#   endif
#   ifndef NOMINMAX
#       define NOMINMAX
#   endif
#   include <windows.h>
#else
#   include <fcntl.h>
#   include <sys/stat.h>
#   include <sys/types.h>
#   include <unistd.h>
#endif

namespace uofiles
{

namespace
{

/// The text of the last system error: GetLastError on Windows, errno elsewhere.
std::string last_error_text()
{
#if defined(_WIN32)
    return std::system_category().message(static_cast<int>(GetLastError()));
#else
    return std::generic_category().message(errno);
#endif
}

} // namespace

BinaryFile::~BinaryFile()
{
    close();
}

bool BinaryFile::open(const std::string& path, Error& err)
{
    close();
#if defined(_WIN32)
    HANDLE handle = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
    {
        err.set(Errc::open_failed, "cannot open '" + path + "': " + last_error_text());
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(handle, &size) || size.QuadPart < 0)
    {
        err.set(Errc::read_failed, "cannot get the size of '" + path + "': " + last_error_text());
        CloseHandle(handle);
        return false;
    }
    m_size = static_cast<std::uint64_t>(size.QuadPart);
#else
    errno = 0;
    int handle = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (handle < 0)
    {
        err.set(Errc::open_failed, "cannot open '" + path + "': " + last_error_text());
        return false;
    }
    struct stat info{};
    if (fstat(handle, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0)
    {
        err.set(Errc::read_failed, "cannot get the size of '" + path + "'" +
                                       ((errno != 0) ? ": " + last_error_text() : std::string(": not a file")));
        ::close(handle);
        return false;
    }
    m_size = static_cast<std::uint64_t>(info.st_size);
#endif
    m_handle = handle;
    m_path = path;
    return true;
}

void BinaryFile::close() noexcept
{
    if (m_handle != kClosed)
    {
#if defined(_WIN32)
        CloseHandle(m_handle);
#else
        ::close(m_handle);
#endif
        m_handle = kClosed;
    }
    m_size = 0;
    m_path.clear();
}

bool BinaryFile::read_at(std::uint64_t offset, void* dst, std::size_t length, Error& err) const
{
    if (m_handle == kClosed)
    {
        err.set(Errc::read_failed, "read from a closed file");
        return false;
    }
    if (offset > m_size || length > m_size - offset)
    {
        err.set(Errc::read_failed, "'" + m_path + "': " + std::to_string(length) + " bytes at offset " +
                                       std::to_string(offset) + " end past the file (" + std::to_string(m_size) +
                                       " bytes)");
        return false;
    }

    auto* out = static_cast<unsigned char*>(dst);
    std::size_t done = 0;
    while (done < length)
    {
        // At most 1 GB per call, within the DWORD of ReadFile and the ssize_t of pread.
        const std::size_t part = std::min<std::size_t>(length - done, std::size_t{1} << 30u);
        const std::uint64_t at = offset + done;
#if defined(_WIN32)
        OVERLAPPED position{};
        position.Offset = static_cast<DWORD>(at & 0xFFFFFFFFu);
        position.OffsetHigh = static_cast<DWORD>(at >> 32u);
        DWORD got = 0;
        const bool ok = ReadFile(m_handle, out + done, static_cast<DWORD>(part), &got, &position) != FALSE;
        const std::size_t read = ok ? std::size_t{got} : 0;
#else
        const ssize_t got = pread(m_handle, out + done, part, static_cast<off_t>(at));
        if (got < 0 && errno == EINTR)
            continue;
        const bool ok = got >= 0;
        const std::size_t read = ok ? static_cast<std::size_t>(got) : 0;
#endif
        if (!ok || read == 0)
        {
            err.set(Errc::read_failed, "'" + m_path + "': cannot read " + std::to_string(length) +
                                           " bytes at offset " + std::to_string(offset) +
                                           (ok ? std::string(": the file is shorter now") : ": " + last_error_text()));
            return false;
        }
        done += read;
    }
    return true;
}

} // namespace uofiles
