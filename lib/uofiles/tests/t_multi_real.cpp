#include "test_files.h"
#include <algorithm>
#include <doctest/doctest.h>
#include <iterator>
#include <ostream>
#include <string>
#include <tuple>
#include <uofiles/multi.h>

// Cross-checks on real client files, run only when the environment variables name a client directory:
//  UOFILES_CC_DIR (a Classic Client with multi.idx/multi.mul and MultiCollection.uop, 2024 or later),
//  UOFILES_EC_DIR (an Enhanced Client), UOFILES_KR_DIR (the Kingdom Reborn client).
// The oracle is the other file: multi.mul and MultiCollection.uop are two independent encodings of the same multis.
//  The known differences, found with a separate script reading both files: in the 2024 and 2026 Classic Clients,
//  every part of the MultiCollection multis 8001-8479 has tile 0 (multi.mul has the real tiles), and multis 126
//  and 127 lack 206 not-drawn parts of tile 1 that multi.mul has (and list the other parts in another order).

using uofiles::MultiCollectionDialect;
using uofiles::MultiComponent;
using uofiles::ReadStatus;

namespace
{

constexpr std::uint32_t kIdsToScan = 0x10000;

auto key(const MultiComponent& c)
{
    return std::make_tuple(c.tile, c.x, c.y, c.z, c.flags, c.flags2);
}

bool same(const std::vector<MultiComponent>& a, const std::vector<MultiComponent>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](const MultiComponent& l, const MultiComponent& r) { return key(l) == key(r); });
}

std::vector<MultiComponent> sorted(std::vector<MultiComponent> parts)
{
    std::sort(parts.begin(), parts.end(), [](const MultiComponent& l, const MultiComponent& r) { return key(l) < key(r); });
    return parts;
}

// Reads every multi of the package: each must decode, start with its own id, and the package must hold nothing
//  else than the multis and housing.bin. Returns the number of multis.
std::size_t read_every_multi(const uofiles::MultiCollectionFile& collection)
{
    std::size_t multis = 0;
    std::vector<std::uint8_t> payload;
    std::vector<MultiComponent> out;
    uofiles::Error err;
    for (std::uint32_t id = 0; id < kIdsToScan; ++id)
    {
        const uofiles::UopEntry* entry = collection.package().find(uofiles::multi_collection_entry_hash(id));
        if (entry == nullptr)
            continue;
        ++multis;
        REQUIRE_MESSAGE(collection.package().read(*entry, payload, err), err.message);
        std::uint32_t stored_id = 0;
        INFO("multi ", id);
        REQUIRE_MESSAGE(uofiles::decode_multi_collection(payload, collection.dialect(), out, err, &stored_id),
                        err.message);
        CHECK(stored_id == id);
        REQUIRE(collection.read(id, out, err) == ReadStatus::found);
    }
    const bool has_housing = collection.package().find(uofiles::kMultiCollectionHousingName) != nullptr;
    CHECK(multis + (has_housing ? 1u : 0u) == collection.package().entries().size());
    return multis;
}

} // namespace

TEST_CASE("uofiles: real Classic Client, multi.mul against MultiCollection.uop")
{
    const std::string idx_path = uofiles_test::client_file("UOFILES_CC_DIR", "multi.idx");
    if (idx_path.empty())
        return;   // UOFILES_CC_DIR unset
    uofiles::Error err;
    uofiles::MulMultiFile mul;
    REQUIRE_MESSAGE(mul.open(idx_path, uofiles_test::client_file("UOFILES_CC_DIR", "multi.mul"),
                             uofiles::MulMultiLayout::automatic, err), err.message);
    CHECK(mul.layout() == uofiles::MulMultiLayout::highseas16);
    uofiles::MultiCollectionFile collection;
    REQUIRE_MESSAGE(collection.open(uofiles_test::client_file("UOFILES_CC_DIR", "MultiCollection.uop"), err),
                    err.message);

    std::size_t both = 0, only_mul = 0, only_collection = 0, equal = 0, tile0 = 0, fewer_tile1 = 0;
    std::vector<MultiComponent> m, u;
    uofiles::ReadScratch scratch;
    for (std::uint32_t id = 0; id < kIdsToScan; ++id)
    {
        const bool in_mul = mul.has(id);
        const bool in_collection = collection.has(id);
        if (!in_mul || !in_collection)
        {
            only_mul += in_mul ? 1u : 0u;
            only_collection += in_collection ? 1u : 0u;
            continue;
        }
        ++both;
        INFO("multi ", id);
        REQUIRE(mul.read(id, m, err, &scratch) == ReadStatus::found);
        REQUIRE(collection.read(id, u, err, &scratch) == ReadStatus::found);
        if (same(m, u))
        {
            ++equal;
            continue;
        }
        if (id >= 8001 && id <= 8479)
        {
            CHECK(std::all_of(u.begin(), u.end(), [](const MultiComponent& c) { return c.tile == 0; }));
            for (MultiComponent& c : m)
                c.tile = 0;
            CHECK(same(m, u));
            ++tile0;
            continue;
        }
        if (id == 126 || id == 127)
        {
            const std::vector<MultiComponent> ms = sorted(m), us = sorted(u);
            std::vector<MultiComponent> extra;
            std::set_difference(ms.begin(), ms.end(), us.begin(), us.end(), std::back_inserter(extra),
                                [](const MultiComponent& l, const MultiComponent& r) { return key(l) < key(r); });
            CHECK(extra.size() == m.size() - u.size());
            CHECK(std::all_of(extra.begin(), extra.end(), [](const MultiComponent& c) {
                return c.tile == 1 && c.flags == 0 && c.flags2 == 0;
            }));
            ++fewer_tile1;
            continue;
        }
        FAIL_CHECK("multi.mul and MultiCollection.uop differ");
    }
    MESSAGE("multis in both files: ", both, " (equal ", equal, ", tile 0 ", tile0, ", fewer tile 1 parts ",
            fewer_tile1, "), only in multi.mul: ", only_mul, ", only in MultiCollection.uop: ", only_collection);
    CHECK(both > 0);
    CHECK(only_mul == 0);

    CHECK(read_every_multi(collection) == both + only_collection);
    std::vector<std::uint8_t> housing;
    REQUIRE(collection.read_housing(housing, err) == ReadStatus::found);
    CHECK(housing.size() == collection.package().find(uofiles::kMultiCollectionHousingName)->size);
}

TEST_CASE("uofiles: real Enhanced Client MultiCollection.uop")
{
    const std::string path = uofiles_test::client_file("UOFILES_EC_DIR", "MultiCollection.uop");
    if (path.empty())
        return;   // UOFILES_EC_DIR unset
    uofiles::MultiCollectionFile collection;
    uofiles::Error err;
    REQUIRE_MESSAGE(collection.open(path, err), err.message);
    CHECK(read_every_multi(collection) > 0);
}

TEST_CASE("uofiles: real Kingdom Reborn MultiCollection.uop")
{
    const std::string path = uofiles_test::client_file("UOFILES_KR_DIR", "MultiCollection.uop");
    if (path.empty())
        return;   // UOFILES_KR_DIR unset
    uofiles::MultiCollectionFile collection;
    uofiles::Error err;
    REQUIRE_MESSAGE(collection.open(path, err, MultiCollectionDialect::kingdom_reborn), err.message);
    CHECK(read_every_multi(collection) > 0);

    // The parts have no flag2 byte: read as the later layout, the multis with parts do not decode.
    REQUIRE(collection.open(path, err, MultiCollectionDialect::standard));
    std::size_t failed = 0;
    std::vector<MultiComponent> out;
    for (std::uint32_t id = 0; id < kIdsToScan; ++id)
        failed += (collection.read(id, out, err) == ReadStatus::failed) ? 1u : 0u;
    CHECK(failed > 0);
}
