# uofiles: design, audit and migration plan

The library starts with what Sphere could not read: `MultiCollection.uop` and the version 5 `mapNLegacyMUL.uop`
tables with empty slots. Sphere's other readers stay where they are for now. This file records the choices made,
the files Sphere reads and which of them have a newer variant, and the order in which the old readers can move
here later.

## 1. Constraints

- No Sphere dependency: no `CSFile`, `CSString`, `g_Log`, `ASSERT`, Sphere types or precompiled header. The sources
  skip Sphere's precompiled header, so a missing include fails the build.
- Errors are values (`Error`, `ReadStatus`). The caller decides whether a failure is fatal and how it is logged.
- Records are contiguous PODs with static_asserted layouts. There is no allocation per component, and multis and
  map chunks are indexed by their number.
- On-demand reads: opening a file reads its index or entry table, never all its records.
- Fields are read one by one, little-endian (`detail/bytes.h`). A struct is copied whole only where its layout is
  static_asserted to match the file (`MultiComponent`, the 16-byte High Seas record, on little-endian hosts).
- Portable to MSVC (`/W4 /WX`), MinGW-w64, GCC, Clang and Apple Clang, with no implicit narrowing.

## 2. Layout

```
include/uofiles/
  error.h          Errc, Error, ReadStatus
  binary_file.h    BinaryFile: read-only, 64-bit offsets, positioned reads (pread, ReadFile at an offset)
  detail/bytes.h   little-endian field loads from a byte pointer (the callers check the bounds first)
  uop_hash.h       uop_hash(): lookup3 hashlittle2, as the clients
  uop_codec.h      decode_uop_payload(), UopCompression: none, zlib, Mythic, zlib+BWT
  uop_package.h    UopPackage, UopEntry, UopReadBuffers
  multi.h          MulMultiFile, MultiCollectionFile, MultiFiles, MultiComponent, ReadScratch
  housing.h        HousingTables: housing.bin (decode_housing_bin) and the txt files (parse_housing_text)
  map.h            MapUopFile, MapUopChunk, map_uop_chunk_name/hash
src/               one .cpp per reader
tests/             doctest cases, test_files.h (hand-made bytes, temporary files, the real-client gates)
```

## 3. Choices, and the alternatives set aside

**Errors as values.** `bool`/`ReadStatus`, plus an `Error` with a code and a message that names the file and the
place in it. Exceptions were set aside because Sphere catches `CSError` around its loaders, and a second exception
hierarchy would have to be translated at each call. A logging callback would tie the library to one policy. A
`std::expected` return was set aside because Apple Clang's library support lags. The cost is one `Error` per call
site.

**The UOP entry table: a vector sorted by hash.** Lookup is a binary search (`find`). A hash map would cost more
memory per entry and is not faster at these sizes (113 to 900 entries). Two entries with the same hash fail the
open: a lookup by name could not tell them apart.

**Every UOP codec, as uocf reads them, with two more checks.** The entry's compression field is 0 (stored), 1 (zlib),
2 (Mythic) or 3 (zlib+BWT); `decode_uop_payload` reads all four the way uocf does (`compression.rs`, `codec.rs`),
including uocf's fallbacks: a Mythic payload inside a zlib stream or not, a zlib+BWT stage without its zlib layer.
uocf trusts the lengths; the library also checks that a nonzero zlib+BWT stage header (length ^ 0x8E2C9A3D) and
the entry's size field agree with the decoded length, so that a corrupt entry fails instead of giving a short or
long payload. The size field may be the decoded length (uocf's writer) or the stage length (the clients'). Every
reader that takes payloads from a package (the multis, `housing.bin`, the compressed map chunks) goes through
`UopPackage::read`, so each takes any codec. The alternative, reading only the codecs found in the files Sphere reads today (zlib, and
none for the maps), was set aside: the 2026 clients moved three packages to zlib+BWT, and the next ones may follow.

What the client files use (every package of the 7.0.20, 7.0.50, 2024 and 2026 Classic Clients, the 2024 and 2026
Enhanced Clients and Kingdom Reborn):

| Codec | Files |
|---|---|
| none | the map packages, `artLegacyMUL.uop`, the 2024 `gumpartLegacyMUL.uop`, a few Kingdom Reborn and Enhanced Client entries |
| zlib | everything else: `MultiCollection.uop` (with `housing.bin`), `tileart.uop`, the animations, the older `Interface.uop` and `LocalizedStrings.uop` |
| Mythic | no file |
| zlib+BWT | the 2026 Classic Client's `gumpartLegacyMUL.uop` (all 5556 entries), the 2026 Enhanced Client's `Interface.uop` (5580 of 7620) and `LocalizedStrings.uop` (all 8) |

uocf's notes say that no client package uses Mythic or zlib+BWT: that was true until the 2026 clients. Their zlib+BWT
entries differ from uocf's writer in three ways, all handled: the size field is the length of the inflated stage
(16396 bytes more than the payload), the stage header is the payload length ^ 0x8E2C9A3D (uocf writes 0), and the
15368 bytes between the coded bytes and the stage's last byte decode to zeros. The library decodes the three files
to the same bytes as uocf (the gated checks compare digests), and 4443 of the 4456 gumps that the 2024 client stores
plain under the same names are identical once decoded (the other 13 changed between the two clients).

**Indexes read whole, records on demand.** `multi.idx` takes 8 bytes per id in memory (68 KB for the 8480 ids of the
2024 client), and the UOP tables 40 bytes per entry. Opening `multi.idx`/`multi.mul` takes 0.15 ms instead of
0.07 ms, but each multi then needs one read instead of two seeks and two reads. The alternative, a positioned
read of the 12-byte index record per lookup, is still the better choice for `staidx` (see the risks).

**One component record for both multi sources.** `MultiComponent` has the layout of the High Seas multi.mul
record, which is also Sphere's `CUOMultiItemRec_HS`. The adapter checks the identical layout with a static_assert
and copies the components whole. The alternative was a library type with named flags (`drawn`, `flags2`) and a
field-by-field conversion in Sphere. That would cost a copy per component, for no gain: on the 2024 client,
which ships both files, every multi.mul record holds `flags = not_drawn ? 0 : 1` and `flags2` of the matching
MultiCollection part.

**Reusable buffers.** `ReadScratch` holds the stored, the intermediate (zlib+BWT stage) and the decoded bytes of
a read. Sphere's adapter keeps one
per thread (`thread_local`), so a multi load allocates only the components array that `CUOMulti` owns. Buffers kept
in the reader objects were set aside because they would make the `const` reads unsafe from several threads.

**`multi.mul` first, `MultiCollection.uop` for the ids it lacks.** This follows the maps, where `mapN.mul` is opened
before `mapNLegacyMUL.uop`. An ini setting was considered and set aside. Some multis of `MultiCollection.uop` are
worse than their multi.mul copy: in some, every part has tile 0, and others lack the hidden parts. So "UOP first"
would break houses that work today. `MultiFiles::set_priority` lets other projects choose otherwise.

**Verdata stays in Sphere.** `CUOMulti` still reads the verdata patches, and the multi.idx entries marked as patches
(bit 31 of the length), the old way. Moving verdata means moving its file ids too, and one of them is wrong (see
section 7). That is a behaviour decision of its own.

**The multi.mul layout comes from Sphere.** `CUOInstall::DetectMulVersions` decides the record size from entry 0.
The library could decide from all the entries (`detect_mul_multi_layout`, which decides every client measured),
but the adapter passes it Sphere's choice, so that no client reads differently than before.

**Every map package, any version, and no fallback.** Sphere's own UOP parser is gone: `MapUopFile` reads the
version 4 and 5 packages, cross-checked on the version 4 `map0xLegacyMUL.uop` of the 2026 Classic Client (113
chunks, the same blocks as a scan of its bytes). When uofiles can't read a package, Sphere logs why and treats the
map as missing, as when no file is found: map0 is then fatal, map1 falls back to the files of map0, another map
is disabled. The alternatives: keeping the old parser as a fallback would keep its bugs (section 7, 1 and 6) and a
second reader to maintain; reading the package anyway, with the chunks it could read, would leave holes in the map,
read as garbage before.

**Strict map open.** The entries must be exactly the chunks 0 to n-1, each of 1 to 4096 whole blocks. Anything
else fails the open, so that the map has no holes. A permissive reader would mask problems like the one found:
blocks silently read from the wrong place.

**Compressed map chunks: decoded whole, the last four kept.** No client compresses its map chunks, and their blocks
are read in place, 196 bytes at a time. A chunk stored with a codec cannot be read in place, so `read_block` decodes
it whole (802816 bytes for a full chunk) and keeps it in a cache of four chunks, which `MapUopFile` allocates only
for a package with a compressed chunk. Sphere loads the blocks around the players, and a chunk is 8 block columns
of a 512-block-high map, so the blocks of an area come from one or two chunks. The decoded length of a chunk is
checked when it is decoded; the last chunk is decoded at the open, since its length is the size of the map. The
alternatives: decoding every compressed chunk at the open would check them all up front, but cost the time of
decoding the whole map (90 MB for map0) at every start-up; keeping them all decoded would cost that memory. The
cache takes a mutex, so the reads of compressed chunks from several threads take turns, decoding included.

**Sphere keeps the `MapUopFile`, not a table.** `CUOInstall` holds a `MapUopFile` per UOP map, and
`CServerMapBlock::Load` reads each block with `read_block` (through `ReadMapUopBlock`): a constant-time lookup and a
positioned read, instead of the scan of a 256-row table and a seek and a read of the `CSFile`. Measured old against
new (the table scan with `CSFile`, against `read_block` with `pread`), per block of map0, Nightly build, best of 10:
in file order 610-920 ns against 310-460 ns, at random 790-820 ns against 470-480 ns, in 5x5 areas 675 ns against
375 ns (2024 and 2026 Classic Clients). Start-up, the six maps: 3.6 ms with the old parser, 0.57 ms with
`MapUopFile`, about the time of the version 5 table read by uofiles in the previous version (0.43 ms, then
copied into the table). Memory: 19 KB for the six packages (the entry tables and the chunks) and 2 KB of
pointers, against the 1 MB table. `m_Maps` keeps the package open too, as a `CSFile`, for the checks of
`CUOMapList` (open, size, extension): one more file descriptor per UOP map, no code changed there. The
alternative, a table filled by the library, was the previous version: it kept the scan and the 1 MB.

**House design: each table from its txt file, else from `housing.bin`.** `CUOInstall::ReadHouseDesignTables` reads
each of the 7 tables from its txt file when the install has one, so an install with the txt files reads what it
read before, and `housing.bin` is not opened. `housing.bin` fills only the tables whose txt file is missing: an
install whose client files come without them (the Enhanced Client and Kingdom Reborn ship only `housing.bin`), or
with some txt files deleted. Before, a missing table gave players nothing to place from it. Its feature masks are converted to the txt form: the client grants a piece when it has any bit of the
mask, and 0x1 means "no expansion" (always granted), while Sphere checks every bit (`IsValidItem`), so 0x1 becomes
0. The other masks are single bits, the same either way. The alternatives set aside:
- `housing.bin` first: it lacks 3 items of the txt files (section 4), numbers the misc categories differently, and
  the txt files are the form shards edit.
- `housing.bin` only when no txt file is there: an install missing one file would lose that table. For a complete
  install the two rules are the same.
- A txt file that is there but can't be read (no two header lines with as many cells) is not replaced by
  `housing.bin`: the error is logged and the table stays empty. The old reader skipped such a file without a word.
  Filling it from `housing.bin` would hide a broken edit behind other data.

**The txt files: a strict tab-separated reader, not `CSVFile`.** The tables are read by `parse_housing_text`
(lines, cells between the tabs, columns by name; the rules are in `housing.h`). The oracle is a copy of the old
`LoadValidItems` with `CSVFile` (`tests/src/t_HouseDesign.cpp`): on the stock files of the 2024, 2026, 7.0.20, Gold
and Mondain's Legacy clients both give the same items with the same masks (3143, 3176, 2966, 1968 and 2144 items).
On other files the new reader differs on purpose, each case tested:
- an empty cell is a cell. `CSVFile` dropped it, so the line had one cell less than the header, and the table
  ended there;
- quotes and brackets do not group cells;
- a number is digits only, up to 4294967295. The old one went through `Str_ToU`, whose base 10 falls into base 16
  (section 7): `12a` read as 202, `1.5` as 15, a FeatureMask `abc` as 2748;
- 0xA0 is not whitespace, and there is no limit of 64 columns or 4096 characters per line;
- the warnings name the line of the file, once per line, instead of `CSVFile`'s row index once per item; a new
  warning says where a table ends early. The last line of the 7.0.20 misc.txt has spaces in place of a tab: it
  ended the table before too, and nothing comes after it;
- the file is looked for with `OpenFile` as before, but opening no longer parses it: a file with a broken header
  in the preferred or the client path is read (and fails) instead of falling through to the CD path.
`CSVFile` is now used by the oracle only, and could be removed with it. Keeping `CSVFile` and its rules was set
aside: they are Sphere's, and the library takes no Sphere code.

**Inside Sphere, sources rather than a static library.** The INTERFACE target makes every Sphere target compile the
library with its own flags: the MSVC runtime, the sanitizers, `_NIGHTLYBUILD`, the warning set. A static library
would need its flags kept in step with every Sphere configuration. The standalone build is an ordinary static
library with its own `/W4 /WX` or `-Werror` set.

**`BinaryFile`: one positioned system read per `read_at`, unbuffered, no lock.** On POSIX it is `pread` on a
descriptor (64-bit `off_t`); on Windows `ReadFile` with the offset in an `OVERLAPPED`, on a handle opened with
`FILE_SHARE_READ`, the same sharing as `CSFile`'s `OF_SHARE_DENY_WRITE`. Several threads can read at once. It
was first a `FILE*` with a seek and a read behind a mutex. Measured on the map blocks (196 bytes each, Sphere's
most frequent read), the stdio buffer made random reads slower than `CSFile`'s unbuffered seek and read: each
seek drops the buffer, and the next read fills 4 KB of it. Map 0 of the 2024 Classic Client, Nightly build:

| map0 blocks read | `CSFile` seek + read | `FILE*` + mutex | `pread` |
|---|---|---|---|
| all, in file order | 600-1000 ns | 335 ns | 310-480 ns |
| 200000 at random | 770-1600 ns | 2090 ns | 460-520 ns |
| 5x5 areas (a view) | 670-1120 ns | 575 ns | 370-630 ns |

The ranges are the runs of a busy machine; within each run `pread` takes about half the time of `CSFile`.
The payloads that are read whole (multis, compressed chunks) do not use a buffer either. Memory mapping would
give zero-copy reads, but a 32-bit address space cannot map every map of a server; it can come later behind the
same `read_at`.

**Dialects are explicit.** The Kingdom Reborn `MultiCollection.uop` lacks the `flag2` byte. The caller names the
dialect: guessing it from a failed decode would turn a corrupt file into a wrong decode.

## 4. Audit: the client files Sphere reads at runtime, and their newer variants

Starting from the `VERFILE_*` list (`src/game/uo_files/uofiles_enums.h`), the mask `CServerConfig::Load` opens,
and `src/game/uo_files`:

| File | Sphere reads it in | Newer variant | Decision |
|---|---|---|---|
| `mapN.mul` / `mapNLegacyMUL.uop` | `CUOInstall::OpenFiles`, `CServerMapBlock::Load` | the version 5 UOP, with empty slots in its table (2026 CC map0/map1) | Added (`MapUopFile`). Sphere reads every map package through it, block by block; `mapN.mul` stays in Sphere. |
| `staidxN.mul` / `staticsN.mul` | `CServerStaticsBlock::LoadStatics` | none: the 2026 Classic Client still ships and updates them | Nothing to add. |
| `mapdifN`, `mapdiflN`, `stadifN`, `stadiflN`, `stadifiN` | `CServerMapDiffCollection::LoadMapDiffs` (UseMapDiffs) | none: the clients stopped applying the diffs at 6.0.14.3; 7.0 clients still ship stale stadif files | Nothing to add. |
| `tiledata.mul` | `CUOTiledata::Load` (whole, at start-up) | `tileart.uop`, the Enhanced Client's tile properties, which the Classic Clients ship too (7.0.20 to 2026); but the Classic Client still ships `tiledata.mul` and updates it | Nothing to add now (borderline: an install without `tiledata.mul`). |
| `multi.idx` / `multi.mul` | `CUOMulti::Load` | `MultiCollection.uop`: the 2024 and 2026 multi.mul are the same file, and the newer multis are only in the UOP | Added (`MultiCollectionFile`, `MultiFiles`). |
| `verdata.mul` | `CVerDataMul` | none: no current client ships it | Nothing to add. |
| `hues.mul` | listed in `VERFILE_*`, but not in the mask `OpenFiles` is called with | - | Not read. |
| `mobtypes.txt` | `CUOMobTypes` (UseMobTypes) | still a text file in the 2026 client | Borderline (an optional feature): left out. |
| `doors/misc/floors/teleprts/roof/walls/stairs.txt` | `CItemMultiCustom::LoadValidItems` (house design) | `housing.bin` in `MultiCollection.uop`, a binary form of the same 7 tables; the Classic Client still ships the txt files, the Enhanced Client and Kingdom Reborn ship only `housing.bin` | Added (`housing.h`): the txt files and `housing.bin`. Sphere reads each table from its txt file, else from `housing.bin` (section 3). |
| art, gumps, animations, sounds, textures, light, EC facets | never read by the server | - | Out of scope. |

`housing.bin` (zlib, about 41 KB): `u32 tile_type_count`, then per tile type `u32 tile_type`, `u32 piece_count`,
then per piece `u32 category, group, feature_mask, tooltip_cliloc` and three lists, each `u32 n` then n pairs
`{u32 slot, u32 id}`: solid tiles, multis, window tiles. The file is consumed exactly (UODynamapper,
`docs/client_research/ghidra-housing/results/uosa_housing.md`). The 2024 Classic Client's has the 7 tile types of
the 7 txt tables and 424 pieces (41060 bytes), the 2026 one's 429 (41568 bytes); the Enhanced Clients of the same
years have the same file. Kingdom Reborn's has 312 pieces (30924 bytes). Every mask is one bit: 0x1 (no expansion),
0x40, 0x80, 0x200, 0x10000, 0x40000, 0x80000 or 0x400000.

**The two forms compared.** Only the 2024 and 2026 Classic Clients ship both, and they are not identical (gated
checks: `tests/src/t_HouseDesign.cpp` and `tests/t_housing.cpp`, `UOFILES_CC_DIR`):
- The items Sphere takes from them: `housing.bin` gives 3140 of the 3143 items of the 2024 txt files (3173 of 3176
  in 2026), each with the same mask once 0x1 is read as 0. The 3 others are only in the txt files: 17369 and 17370
  (misc.txt) and 39890 (walls.txt). No item is only in `housing.bin`.
- Piece by piece (category, group, mask, the slots of each list, and the cliloc where the txt file has a TID
  column; doors, floors, teleprts and stairs.txt have none), 2024 client:

| Table | txt pieces | `housing.bin` pieces | Alike | The others |
|---|---|---|---|---|
| stairs | 19 | 19 | 19 | |
| roof | 36 | 36 | 36 | |
| doors | 37 | 37 | 37 | |
| floors | 58 | 58 | 56 | 2 pieces with their tiles in other slots |
| walls | 182 | 180 | 171 | 6 with their tiles in other slots; 5 txt and 3 `housing.bin` pieces with no match by their tiles |
| teleprts | 1 | 1 | 1 | |
| misc | 95 | 93 | 62 | 28 numbered in another category or group (from category 16 on), 3 with their tiles in other slots; 4 txt and 2 `housing.bin` pieces with no match |

  The 2026 client differs in walls (186, 184, 171) and misc (96, 94, 62).

## 5. Migration plan

Each step moves one reader. Every step keeps Sphere's behaviour, except the changes listed with it, each in the
Changelog. Each step is tested the way the multis and the maps were: a copy of the old Sphere reader is the oracle
in `tests/src/t_UOFiles.cpp`, on hand-made files and, gated, on every record of the real clients (7.0.50, 2024,
2026, and a pre-High Seas install where the step reads one).

### Step 1. Map terrain from UOP packages (done)

`CUOInstall` holds one `uofiles::MapUopFile` per UOP map, and `CServerMapBlock::Load` reads the blocks with
`read_block`. The 1 MB `MapAddress` table, its scan, Sphere's UOP parser and its name hash are gone, the version 4
path with them. The measurements are in section 3. Still to do: `block_count()` against the map size from the
ini, so that a smaller file is logged at start-up instead of failing at the first missing block.

### Step 2. Map terrain from `mapN.mul`

- Moves: the seek and read of `CServerMapBlock::Load` for MUL maps.
- API: `MapMulFile` with the same `read_block`/`block_count`, and a `MapTerrain` that holds one of the two, so
  that `CServerMapBlock::Load` has a single call. `mapN.mul` stays first when both exist, as today.

### Step 3. Statics

- Moves: `CServerStaticsBlock::LoadStatics` (the `staidxN.mul` record, then the `staticsN.mul` records).
- API: `StaticsFile::open(idx, mul, err)`, `read_block(block, std::vector<StaticRecord>&, err)`. `StaticRecord` is
  the 7-byte record (`u16 tile, u8 x, u8 y, i8 z, u16 hue`) decoded field by field into an aligned POD, since
  a 7-byte struct cannot be static_asserted portably without packing.
- Keep `staidx` on demand, a 12-byte positioned read per block (see the risks). Sphere keeps
  `CUOStaticItemRec`, and the adapter converts the records.

### Step 4. Map diffs (UseMapDiffs)

- Moves: the reading half of `CServerMapDiffCollection::LoadMapDiffs`, which reads the block lists of
  `mapdifl`/`stadifl` and the data of `mapdif`/`stadifi`/`stadif`.
- API: `MapDiffFiles::open(...)`, returning `{block id, terrain offset}` and `{block id, statics index}` lists.
  Sphere keeps the diff collection, its lookup, and the setting.
- Low priority: no client applies the diffs since 6.0.14.3.

### Step 5. `tiledata.mul`

- Moves: `CUOTiledata::Load` (read whole at start-up) and the layout detection by file size
  (`DetectMulVersions`, High Seas at 3188736 bytes and more).
- API: `TileData::open(path, layout, err)` with `terrain(id)` and `item(id)` as POD records (u64 flags in both
  layouts). Sphere keeps `CUOTerrainInfo`/`CUOItemInfo` and the verdata tiledata patches until step 6.
- Later, the same API over `tileart.uop`, if an install without `tiledata.mul` (the Enhanced Client) is wanted.

### Step 6. `verdata.mul`

- Moves: `CVerDataMul` (the sorted patch index) and `FindVerDataBlock`.
- API: `VerData::open(path, err)` and `find(file_id, block)`, with the standard file ids (multi.mul is 14).
  `MultiFiles` and `TileData` take an optional `const VerData*` and apply its patches, including the multi.idx
  entries marked with bit 31.
- The file ids: Sphere looked the patches up under its own numbers of the client files, which verdata numbers
  otherwise (`VERFILE_MULTI` is 0x0B, the verdata id of `gumpidx.mul`). fix/verdata-multi-id maps them
  (`VerDataFileId`, section 7, item 2); the library takes the verdata ids.

### Step 7. Optional files

- `mobtypes.txt`: a small text parser (`MobTypes`). Sphere keeps the setting.
- House design (done): `CItemMultiCustom::LoadValidItems` reads the tables with `parse_housing_text`, and
  `housing.bin` for those without a txt file (section 3). The tables from `housing.bin` hold the tile ids by slot,
  as the client's tool shows them, if Sphere's designer ever needs more than the set of valid items.

### What stays in Sphere

- Finding the client: the ini `MulFiles`, the registry, the preferred paths (`FindInstall`, `OpenFile`). The library
  takes paths.
- What is fatal and what is a warning, and the log messages.
- The settings: `UseMapDiffs`, `UseMobTypes`, the map list (`CUOMapList`).
- The caches (map blocks, `CUOMulti`), the script-visible structures (`CUOMapMeter`, `CUOStaticItemRec`,
  `CUOItemTypeRec*`, `CUOMultiItemRec_HS`), and the blocking and pathing code built on them.

## 6. Risks

**Behaviour.** A migrated reader must give the same bytes as the old one wherever the old one was right. The oracle
is a copy of the old reader, run over every record of real clients, not only the hand-made files. Where the old
reader is wrong (section 7), the new one differs on purpose. Each such difference is a Changelog entry, and the
old behaviour is kept until it is decided. The multi.mul layout is the example: Sphere's detection is still the
one used.

**Start-up time.** Measured so far, Nightly build, best of 15 or 30 rounds:

| | Old | New |
|---|---|---|
| Open `multi.idx`/`multi.mul` | 0.07 ms | 0.15 ms |
| Load all 16384 multi ids | 50-58 ms | 1.2 ms |
| Load the 800 multis with data | 1.0 ms | 0.49 ms |
| Read the tables of the six map packages | 3.3 ms | 0.43 ms |
| Open the six map packages, kept for the block reads | 3.6 ms | 0.57 ms |
| Read one map block | 600-920 ns | 310-480 ns |

`MultiCollection.uop` alone opens in about 0.2 ms, and its 862 multis load in 14.5 ms (zlib). Steps 3 and 5 are the
ones to watch: tiledata is read whole at start-up today, and statics are the most frequent reads at run time.

**Memory.** Today: 8 bytes per multi.idx entry (68 KB), 40 bytes per MultiCollection entry (35 KB), the per-thread
buffers, and 19 KB for the six map packages of a Classic Client. Step 1 freed Sphere's 1 MB `m_UopMapAddress`.
Reading `staidx` whole would cost about 9 MB for the six maps of the 2026 client (1.17 million blocks, 8 bytes
each), against nothing today. So step 3 keeps it on demand, unless measurement shows a gain that justifies the
memory.

**Threads.** `BinaryFile`'s reads are positioned system reads (`pread`, `ReadFile` at an offset): several threads
can read the same file at once, without a lock. Opening and closing must not race with reads. The only lock is
the one of the cache of compressed map chunks, which no client has.

**Windows, MSVC and MinGW.** The library is clean under GCC and Clang with `-Wconversion -Wshadow -Wpedantic
-Werror`, and every narrowing is an explicit cast. MinGW-w64 (GCC 16) builds it, and its tests pass under Wine.
It has not been built with MSVC here, so `/W4 /WX` (C4267, C4244, C4996) is still to be checked by the CI.
Paths are narrow strings: `CreateFileA` takes them in the ANSI code page, as `CSFile` does, so a path that is
not ASCII behaves as it does today. UTF-8 paths would need `CreateFileW` and a conversion. The 64-bit offsets go
in the `OVERLAPPED` of each `ReadFile`.

**Apple Clang.** The library uses C++20 features that Apple Clang 15 and later support: `std::span`,
`std::endian`, and `std::filesystem` (tests only). It avoids `std::format`, `std::expected` and ranges, whose
library support in Apple Clang came later. The doctest messages that stream std types include `<ostream>`.

**Big-endian hosts.** The field readers are endian-independent. The only whole-struct copy (16-byte High Seas
multi records) is guarded by `std::endian::native == std::endian::little`, and falls back to the field reader
otherwise.

## 7. Issues found in Sphere's readers (not fixed, except where noted)

1. **Map UOP tables with empty slots.** The old parser counts the declared entries down on every slot, the empty ones
   too, and misses the last chunks. `CServerMapBlock::Load` then reads their blocks at `block * 196`. On the 2026
   Classic Client, map0 misses chunks 109-111 and map1 misses chunks 28, 29 and 109-111: the server answers
   `SERV.MAP(7000,1000,0,0).TERRAIN` with `0fb00` and logs "invalid id 0xfb00", where the file has terrain 04,
   z -15. Fixed: every map package is read by this library.
2. **The verdata file id of multi.mul.** `VERFILE_MULTI` is 0x0B, the verdata id of `gumpidx.mul`, while multi.mul
   is 0x0E (UO SDK, uocf `verdata.rs`). A verdata multi patch (file 0x0E) is never applied. A gump index patch
   (file 0x0B) whose block number is a multi id is read as that multi. Repro: a verdata.mul with one entry
   `{file 0x0E, block 0x64}`, and multi 0x64 loads from multi.mul. No current client ships verdata.
3. **A failed multi.mul read keeps the record count.** `CUOMulti::Load` returns 0 when `ReadMulData` fails, but
   keeps `m_iItemQty` and the `new[]` array uninitialized. `GetItemCount()` then returns garbage components.
   Repro: a multi.idx entry whose offset is past the end of multi.mul. The adapter now zeroes the components.
4. **A length that is not a whole number of records.** `CUOMulti::Load` allocates `length / record size` records
   and reads `length` bytes into them. The `ASSERT` stops this in Debug and Nightly builds. In Release builds it
   is a heap overflow. Repro: a High Seas multi.idx entry of length 20. The adapter reads whole records only.
5. **The High Seas multi layout is decided from entry 0 only.** If multi 0 has no data, `ReadMulIndex` fails and a
   High Seas multi.mul is read as 12-byte records. Repro: a High Seas multi.idx with entry 0 `{0xFFFFFFFF, 0}`
   and entry 1 of 32 bytes: multi 1 loads as 2 shifted 12-byte records. An entry 0 of 48 bytes in a pre-High
   Seas file is misread the other way. The comment in `DetectMulVersions` notes the risk.
6. **More than 256 map chunks.** The old parser writes `m_UopMapAddress[index][x]` for every matching
   `x < declared count`, so a package with more than 256 chunks writes into the next map's row. Repro: a
   hand-made map package with 257 chunks. Fixed: the table is gone, and `MapUopFile` reads any number of chunks.
7. **32-bit offsets.** `CServerMapBlock::Load` keeps the block offset in a `dword`, the old UOP parser sought with
   `(int)` (gone with it), and `ReadMulIndex` computes `(int)(id * 12)`. A file over 2 GB would be misread. The real files are far
   from that (map0 is about 90 MB).
8. **Base 10 falls into base 16 in `cstr_to_num`** (`sphere_library/sstring.cpp`, used by `Str_ToU`, `Str_ToI` and
   the other `Str_To*`; the script expressions parse their numbers in `CExpression::GetSingle`). `case 10:` has no
   `break`: the decimal loop stops at the first character that is not a digit, and the hex loop goes on from there
   with the same accumulator. Base 10 is also the base of a number without a leading 0 when no base is given.
   `Str_ToU("12a", 10)` is 202 (12 * 16 + 10), `Str_ToI("abc")` is 2748, `Str_ToI("Bob")` is 11. It came with the
   rewrite of October 2025 (4cc071f7), which split one loop into the three cases; before, these gave 12, 0 and 0.
   The dots are skipped on purpose, as in `GetSingle` (`"1.5"` is 15). Not fixed, to be discussed first: a fix
   changes what some script values give, while the numbers (digits only, or hex with the leading 0) give the same.
   `<dTAG.x>` and `<hTAG.x>` of a word starting with a to f (`Bob` 11, `dead` 57005; 0 after a fix), a point with
   letters after the digits of a coordinate (`P=100a,200`: x 1610; 100 after a fix), the arguments of
   `BCRYPTHASH`, the UID of `FULLTRIGGER`, a dialog `tooltip`, a stone's `MEMBER`, a `STARTS` cliloc, a
   `ClientVersion` of four numbers with a letter (`7.0.1a.2`, rejected after a fix). The house design reader no
   longer uses it.
9. **The verdata patches sorted by a subtraction.** `CVerDataMul::QCompare` returned the difference of two sort
   indices as an `int`. The index is `(file id + 1) << 26 | block`, so the indices of hues.mul (32) and of map0.mul
   (0) differ by more than an int holds, and a file with patches of both was sorted out of order: Debug builds
   stopped loading it ("VerData: NOT Sorted!"), the others missed some patches. Repro: patches of tiledata 7, map0
   6, hues 10 and hues 11, in this order. Fixed (fix/verdata-multi-id): the indices are compared.
10. **verdata.mul read without checking its size.** `CVerDataMul::Load` allocated the patches for the count in the
    file, then took any read of at least one byte: a file shorter than its count loaded with the missing patches
    zeroed, and a corrupt count allocated up to 80 GB first. A file with no patches stopped the startup, since the
    read of its 0 bytes was taken for an error. Repro: a count of 3 and 2.5 patches. Fixed (fix/verdata-multi-id):
    both reads must return all the bytes asked, and the count is bounded by the file's length before any
    allocation.

Where the fixes are: 1 and 6 on this branch, with the library; 2, 9 and 10 on fix/verdata-multi-id (off dev: they
are in Sphere's own reader); 3, 4 and 5 on fix/multi-mul-load; 7 on fix/file-offsets. 8 is not fixed.

**File sizes stay `int`, by choice.** `CSFile::GetLength`, `Seek` and `GetPosition` keep returning an `int`: Sphere
doesn't need to read files over 2 GB. fix/file-offsets stays as it is: its `CSFile::ReadAt` takes a 64-bit offset,
and makes the reads of the client files exact too. `CVerDataMul::Load` bounds its count by `GetLength`, so a
verdata.mul over 2 GB would not load.
