// Sphere-side tests of the uofiles library (lib/uofiles): the library against Sphere's own readers.
#include <doctest/doctest.h>
#include "../../src/common/CUOInstall.h"
#include <ostream>
#include <string>
#include <uofiles/uop_hash.h>

TEST_CASE("uofiles: uop_hash agrees with Sphere's HashFileName")
{
    // HashFileName (CUOInstall.cpp) is the hash Sphere matches the map UOP entries with: an implementation
    //  independent of the library's. Every length from 0 to 40 covers the empty name, the tails of 1 to 12 bytes
    //  and several 12-byte rounds.
    std::string name;
    for (int length = 0; length <= 40; ++length)
    {
        CAPTURE(name);
        CHECK(uofiles::uop_hash(name) == HashFileName(CSString(name.c_str())));
        name.push_back(static_cast<char>('a' + (length * 7) % 26));
    }
    for (const char* real_name : {"build/map0legacymul/00000000.dat", "build/map5legacymul/00000011.dat",
                                  "build/multicollection/000126.bin", "build/multicollection/housing.bin",
                                  "build/artlegacymul/00012345.tga", "build/gumpartlegacymul/00001234.tga"})
    {
        CAPTURE(real_name);
        CHECK(uofiles::uop_hash(real_name) == HashFileName(CSString(real_name)));
    }
}
