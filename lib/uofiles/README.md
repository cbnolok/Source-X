# uofiles

Readers for the Ultima Online client data files. C++20, no dependency on Sphere: zlib is the only external library.
SphereServer uses it through thin adapters (`src/common/CUOMultiSource`, `OpenMapUop`, `ReadMapUopBlock` and
`CUOInstall::ReadHouseDesignTables` in `src/common/CUOInstall.cpp`); other projects can build it on its own.

What it reads today:

| File | Header | Notes |
|---|---|---|
| UOP packages (`*.uop`), versions 4 and 5 | `uop_package.h`, `uop_hash.h`, `uop_codec.h` | Entry table, lookup by name hash; payloads stored plain, zlib, Mythic or zlib+BWT. |
| `multi.idx` / `multi.mul` | `multi.h` (`MulMultiFile`, `read_mul_index`) | 12- and 16-byte (High Seas) records, layout given or detected from the index. |
| `MultiCollection.uop` | `multi.h` (`MultiCollectionFile`) | Classic/Enhanced Client and Kingdom Reborn dialects; `housing.bin` raw or decoded. |
| Both multi sources | `multi.h` (`MultiFiles`) | One call; `multi.mul` first by default. |
| `mapNLegacyMUL.uop` | `map.h` (`MapUopFile`) | The terrain blocks, by chunk, versions 4 and 5; compressed chunks decoded and cached. |
| `housing.bin`, `doors.txt` and the other house design tables | `housing.h` (`HousingTables`) | The 7 tables of the house customization tool, from `housing.bin` or from the tab-separated txt files, in one form: pieces and their tiles by slot. |

Every reader opens its file by reading only its index (or UOP entry table) and reads the records on demand.

The design, the audit of the files Sphere reads and the plan to move Sphere's other readers here are in
[DESIGN.md](DESIGN.md).

## Building

On its own:

```sh
cmake -S lib/uofiles -B build-uofiles -G Ninja
cmake --build build-uofiles
./build-uofiles/uofiles_tests
```

Options: `UOFILES_BUILD_TESTS` (on at the top level), `UOFILES_ZLIB_TARGET` (a zlib target to link; empty:
`find_package(ZLIB)`), `UOFILES_DOCTEST_SOURCE_DIR` (a doctest source tree; empty: `find_package(doctest)`).
The standalone build uses `/W4 /WX /permissive-` (MSVC) or `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror`.

Inside Sphere (`lib/CMakeLists.txt`), `UOFILES_INTERFACE_SOURCES` makes `uofiles` an INTERFACE target that carries
its sources, so that each Sphere target compiles them with its own flags (runtime library, sanitizers, warnings);
`uofiles_tests` carries the library tests into Sphere's doctest binary (`SphereSvrX64_* --test`).

## Using it

Errors are values: a call that can fail returns `false` or a `ReadStatus` and fills a `uofiles::Error`
(`error.h`) with a code and a message that names the file and the place in it. Only `std::bad_alloc` can escape.

```cpp
#include <uofiles/multi.h>

uofiles::MultiFiles multis;
uofiles::Error err;
if (!multis.mul().open("multi.idx", "multi.mul", uofiles::MulMultiLayout::automatic, err))
    log(err.message);
if (!multis.multi_collection().open("MultiCollection.uop", err))
    log(err.message);

std::vector<uofiles::MultiComponent> parts;   // 16-byte POD records, the High Seas multi.mul layout
uofiles::ReadScratch scratch;                 // reused buffers: no allocation per read once warm
switch (multis.read(0x64, parts, err, &scratch))
{
    case uofiles::ReadStatus::found:   /* parts holds the components */ break;
    case uofiles::ReadStatus::missing: /* no source has the id */ break;
    case uofiles::ReadStatus::failed:  log(err.message); break;
}
```

```cpp
#include <uofiles/map.h>

uofiles::MapUopFile map0;
if (!map0.open("map0LegacyMUL.uop", 0, err))
    log(err.message);
std::array<std::uint8_t, uofiles::kMapBlockSize> block;
if (map0.read_block(block_index, block, err) == uofiles::ReadStatus::found)
    /* a u32 header, then 64 cells of u16 tile, i8 z */;
```

```cpp
#include <uofiles/housing.h>

uofiles::HousingTables tables;                // from housing.bin: collection.read_housing(tables, err)
std::vector<uofiles::HousingTextIssue> issues;   // the cells and lines a txt file has that can't be read
if (!uofiles::read_housing_text("walls.txt", uofiles::HousingTileType::wall, tables[uofiles::HousingTileType::wall],
                                issues, err))
    log(err.message);
for (const uofiles::HousingPiece& piece : tables[uofiles::HousingTileType::wall].pieces)
    for (const uofiles::HousingSlot& slot : tables[uofiles::HousingTileType::wall].list(piece, uofiles::HousingList::window))
        /* slot.slot (WindowS is 1), slot.id; piece.feature_mask */;
```

The objects are not copyable. Reads are `const` and can run from several threads: each is a positioned system read
(`pread`, or `ReadFile` at an offset), unbuffered and without a lock. A `ReadScratch` must not be shared between
threads, and a file must not be opened or closed while another thread reads it.

## Tests

`tests/` holds doctest cases; `test_main.cpp` is used only by the standalone build.

- The files the tests read are built by hand, byte by byte, from the format references (`test_files.h`: `Bytes`,
  `make_uop`, `TempFile`), never with a writer of this library. Expected values come from the references (the
  hashes of the chunk and multi names are the ones found in the real tables), not from the code under test.
- Real-client checks are skipped unless an environment variable names a client directory:
  `UOFILES_CC_DIR` (a Classic Client, ideally 2024 or later, with `multi.idx`, `MultiCollection.uop` and the
  `mapNLegacyMUL.uop` files), `UOFILES_EC_DIR` (an Enhanced Client), `UOFILES_KR_DIR` (Kingdom Reborn).
  Sphere's house design checks also read `UOFILES_HOUSING_DIRS`: more client directories with the txt tables,
  separated by `;`.
  The codec checks read `UOFILES_CODEC_CC_DIR` (the 2026 Classic Client, whose `gumpartLegacyMUL.uop` uses
  zlib+BWT), `UOFILES_CODEC_EC_DIR` (the 2026 Enhanced Client: `Interface.uop`, `LocalizedStrings.uop`) and
  `UOFILES_CODEC_PLAIN_CC_DIR` (the 2024 Classic Client, whose gumps are stored plain). They take about 90 s in a
  Debug build. Sphere's tests also read `UOFILES_BENCH` (a number of rounds) to time the old readers against the
  new ones.
- The expected output of the Mythic and zlib+BWT decoders comes from uocf, the reference implementation:
  `codec_vectors.h` is generated by `tools/uocf_vectors` (Rust, with uocf as a path dependency), which also printed
  the digests of the real files the gated checks compare with. A few coded blocks are written by hand in
  `t_uop_codec.cpp`.

Sphere's own tests (`tests/src/t_UOFiles.cpp`, `tests/src/t_HouseDesign.cpp`) compare the library with copies of
the Sphere readers it replaces.

## References

- UOP: the client's `UOAssets` code as documented in the UODynamapper research notes
  (`docs/client_research/ghidra-uop-header`), and the uocf library (`lib/uocf`, Rust). The codecs: uocf's
  `src/uop_container/compression.rs`, `codec.rs` and `compression_algorithms_explained.md`.
- Multis and `housing.bin`: UODynamapper `docs/client_research/ghidra-housing/results/uosa_housing.md`, uocf
  `classic/multis`.
- The hash is Bob Jenkins' lookup3 `hashlittle2`, as the clients use it, and Sphere did in its own map parser.
