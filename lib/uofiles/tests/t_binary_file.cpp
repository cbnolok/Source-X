#include <doctest/doctest.h>
#include "test_files.h"
#include <uofiles/binary_file.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <ostream>
#include <string>
#include <thread>
#include <vector>

using uofiles::BinaryFile;
using uofiles_test::TempFile;

namespace
{

// Byte i of the test files: the low byte of i * 7 + i / 251, so that no two nearby ranges are equal.
std::uint8_t pattern_byte(std::uint64_t i)
{
    return static_cast<std::uint8_t>((i * 7u + i / 251u) & 0xFFu);
}

std::vector<std::uint8_t> pattern(std::size_t size)
{
    std::vector<std::uint8_t> bytes(size);
    for (std::size_t i = 0; i < size; ++i)
        bytes[i] = pattern_byte(i);
    return bytes;
}

} // namespace

TEST_CASE("uofiles: BinaryFile reads the bytes at an offset, and nothing past the end")
{
    const std::vector<std::uint8_t> bytes = pattern(1000);
    TempFile file(bytes);
    BinaryFile in;
    uofiles::Error err;
    CHECK_FALSE(in.is_open());
    REQUIRE_MESSAGE(in.open(file.path(), err), err.message);
    CHECK(in.is_open());
    CHECK(in.size() == 1000);
    CHECK(in.path() == file.path());

    std::array<std::uint8_t, 100> out{};
    for (std::uint64_t offset : {0u, 1u, 499u, 900u})
    {
        CAPTURE(offset);
        REQUIRE_MESSAGE(in.read_at(offset, out.data(), out.size(), err), err.message);
        for (std::size_t i = 0; i < out.size(); ++i)
            CHECK(out[i] == bytes[offset + i]);
    }
    CHECK(in.read_at(1000, out.data(), 0, err));       // nothing, at the end

    err.clear();
    CHECK_FALSE(in.read_at(901, out.data(), out.size(), err));
    CHECK(err.code == uofiles::Errc::read_failed);
    CHECK(err.message.find("end past the file") != std::string::npos);
    CHECK_FALSE(in.read_at(~std::uint64_t{0} - 10, out.data(), out.size(), err));
    CHECK_FALSE(in.read_at(1001, out.data(), 0, err));

    in.close();
    CHECK_FALSE(in.is_open());
    CHECK(in.size() == 0);
    err.clear();
    CHECK_FALSE(in.read_at(0, out.data(), 1, err));
    CHECK(err.code == uofiles::Errc::read_failed);
}

TEST_CASE("uofiles: BinaryFile opens what it can, and an empty file")
{
    BinaryFile in;
    uofiles::Error err;
    const std::string missing = (std::filesystem::temp_directory_path() / "uofiles_test_no_such_file.bin").string();
    CHECK_FALSE(in.open(missing, err));
    CHECK(err.code == uofiles::Errc::open_failed);
    CHECK(err.message.find(missing) != std::string::npos);
    CHECK_FALSE(in.is_open());

    TempFile empty(std::vector<std::uint8_t>{});
    REQUIRE(in.open(empty.path(), err));
    CHECK(in.size() == 0);
    std::uint8_t byte = 0;
    CHECK(in.read_at(0, &byte, 0, err));
    CHECK_FALSE(in.read_at(0, &byte, 1, err));

    // Opening another file closes the first.
    TempFile other(pattern(10));
    REQUIRE(in.open(other.path(), err));
    CHECK(in.size() == 10);
    REQUIRE(in.read_at(9, &byte, 1, err));
    CHECK(byte == pattern_byte(9));
}

TEST_CASE("uofiles: BinaryFile reads from several threads at once")
{
    // Each thread reads its own sequence of ranges; a read that took another thread's position would get other bytes.
    const std::vector<std::uint8_t> bytes = pattern(1 << 20);
    TempFile file(bytes);
    BinaryFile in;
    uofiles::Error open_err;
    REQUIRE(in.open(file.path(), open_err));

    constexpr unsigned kThreads = 8;
    std::vector<unsigned> wrong(kThreads, 0);
    std::vector<std::thread> threads;
    for (unsigned t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&in, &bytes, &wrong, t]() {
            std::uint32_t lcg = 1000u + t;
            std::vector<std::uint8_t> out(4096);
            uofiles::Error err;
            for (int i = 0; i < 2000; ++i)
            {
                lcg = lcg * 1103515245u + 12345u;
                const std::size_t length = 1 + (lcg >> 8) % out.size();
                lcg = lcg * 1103515245u + 12345u;
                const std::uint64_t offset = (lcg >> 4) % (bytes.size() - length + 1);
                if (!in.read_at(offset, out.data(), length, err) ||
                    !std::equal(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(length),
                                bytes.begin() + static_cast<std::ptrdiff_t>(offset)))
                    ++wrong[t];
            }
        });
    }
    for (std::thread& thread : threads)
        thread.join();
    for (unsigned t = 0; t < kThreads; ++t)
    {
        CAPTURE(t);
        CHECK(wrong[t] == 0);
    }
}

#if !defined(_WIN32)
TEST_CASE("uofiles: BinaryFile reads past 4 GB")
{
    // A sparse file of 5 GB + 16 bytes: the 64-bit offsets of pread (a 32-bit off_t would wrap). Not on Windows, where
    //  the gap would be written out as zeros.
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "uofiles_test_sparse_5gb.bin";
    const std::uint64_t kFar = 5ull << 30u;
    {
        std::FILE* out = std::fopen(path.string().c_str(), "wb");
        REQUIRE(out != nullptr);
        std::fclose(out);
        std::error_code ec;
        std::filesystem::resize_file(path, kFar, ec);
        REQUIRE_MESSAGE(!ec, ec.message());
        out = std::fopen(path.string().c_str(), "r+b");
        REQUIRE(out != nullptr);
        REQUIRE(fseeko(out, static_cast<off_t>(kFar), SEEK_SET) == 0);
        const std::vector<std::uint8_t> tail = pattern(16);
        REQUIRE(std::fwrite(tail.data(), 1, tail.size(), out) == tail.size());
        std::fclose(out);
    }
    BinaryFile in;
    uofiles::Error err;
    REQUIRE_MESSAGE(in.open(path.string(), err), err.message);
    CHECK(in.size() == kFar + 16);
    std::array<std::uint8_t, 24> got{};
    REQUIRE_MESSAGE(in.read_at(kFar - 8, got.data(), got.size(), err), err.message);
    for (std::size_t i = 0; i < 8; ++i)
        CHECK(got[i] == 0);
    for (std::size_t i = 0; i < 16; ++i)
        CHECK(got[8 + i] == pattern_byte(i));
    in.close();
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}
#endif
