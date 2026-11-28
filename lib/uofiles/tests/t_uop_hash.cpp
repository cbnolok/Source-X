#include <doctest/doctest.h>
#include <ostream>
#include <uofiles/uop_hash.h>

// Expected values:
//  - lookup3.c (Bob Jenkins, 2006), driver5(): hashlittle2("Four score and seven years ago", 30, &c = 0, &b = 0)
//    gives c = 0x17770551, b = 0xce7226e6;
//  - the hashes in the entry table of the 2024 Classic Client MultiCollection.uop, each tied to its name by the
//    multi id that the entry payload starts with (no hash code involved); housing.bin is the one entry that is not
//    a multi;
//  - the empty name: the clients' variant, as the HashFileName Sphere had (src/common/CUOInstall.cpp until 2026-11-28),
//    returns c << 32.

TEST_CASE("uofiles: uop_hash matches the lookup3 reference vector")
{
    CHECK(uofiles::uop_hash("Four score and seven years ago") == 0xCE7226E617770551ull);
}

TEST_CASE("uofiles: uop_hash matches the names of a real MultiCollection.uop")
{
    CHECK(uofiles::uop_hash("build/multicollection/000000.bin") == 0x665FF35AC79D382Bull);
    CHECK(uofiles::uop_hash("build/multicollection/000001.bin") == 0xC0F9572E70EE2C15ull);
    CHECK(uofiles::uop_hash("build/multicollection/000007.bin") == 0x934E3B8FAAACA546ull);
    CHECK(uofiles::uop_hash("build/multicollection/000126.bin") == 0xCA56456DE56F3D20ull);
    CHECK(uofiles::uop_hash("build/multicollection/008001.bin") == 0x97EDEECB0D3BA173ull);
    CHECK(uofiles::uop_hash("build/multicollection/008490.bin") == 0x605EC9DF3B343E20ull);
    CHECK(uofiles::uop_hash("build/multicollection/housing.bin") == 0x126D1E99DDEDEE0Aull);
}

TEST_CASE("uofiles: uop_hash of the empty name")
{
    CHECK(uofiles::uop_hash("") == 0xDEADBEEF00000000ull);
}

TEST_CASE("uofiles: uop_hash is case-sensitive")
{
    CHECK(uofiles::uop_hash("build/multicollection/000126.bin") != uofiles::uop_hash("build/MultiCollection/000126.bin"));
}
