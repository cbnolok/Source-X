#if !defined(_WIN32) && !defined(_FILE_OFFSET_BITS)
#   define _FILE_OFFSET_BITS 64    // 64-bit off_t for fseeko on 32-bit POSIX targets
#endif

#include "uofiles/binary_file.h"
#include <cerrno>
#include <system_error>

#if defined(_WIN32)
#   include <share.h>
#else
#   include <sys/types.h>
#endif

namespace uofiles
{

namespace
{

int seek64(std::FILE* file, std::uint64_t offset, int origin) noexcept
{
#if defined(_WIN32)
    return _fseeki64(file, static_cast<long long>(offset), origin);
#else
    return fseeko(file, static_cast<off_t>(offset), origin);
#endif
}

long long tell64(std::FILE* file) noexcept
{
#if defined(_WIN32)
    return _ftelli64(file);
#else
    return static_cast<long long>(ftello(file));
#endif
}

std::string errno_text(int error_number)
{
    return std::generic_category().message(error_number);
}

} // namespace

BinaryFile::~BinaryFile()
{
    close();
}

bool BinaryFile::open(const std::string& path, Error& err)
{
    close();
    errno = 0;
#if defined(_WIN32)
    std::FILE* file = _fsopen(path.c_str(), "rb", _SH_DENYWR);
#else
    std::FILE* file = std::fopen(path.c_str(), "rb");
#endif
    if (file == nullptr)
    {
        err.set(Errc::open_failed, "cannot open '" + path + "': " + errno_text(errno));
        return false;
    }

    long long size = -1;
    if (seek64(file, 0, SEEK_END) == 0)
        size = tell64(file);
    if (size < 0)
    {
        err.set(Errc::read_failed, "cannot get the size of '" + path + "'");
        std::fclose(file);
        return false;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    m_file = file;
    m_size = static_cast<std::uint64_t>(size);
    m_path = path;
    return true;
}

void BinaryFile::close() noexcept
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_file != nullptr)
    {
        std::fclose(m_file);
        m_file = nullptr;
    }
    m_size = 0;
    m_path.clear();
}

bool BinaryFile::read_at(std::uint64_t offset, void* dst, std::size_t length, Error& err) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_file == nullptr)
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
    if (length == 0)
        return true;
    if (seek64(m_file, offset, SEEK_SET) != 0 || std::fread(dst, 1, length, m_file) != length)
    {
        err.set(Errc::read_failed, "'" + m_path + "': cannot read " + std::to_string(length) + " bytes at offset " +
                                       std::to_string(offset));
        return false;
    }
    return true;
}

} // namespace uofiles
