/**
* @file housing.h
* @brief The tables of the house customization tool: housing.bin and the txt files of the Classic Client.
*
* The tool offers its pieces in seven tables, one per tile type: 1 stairs, 2 roof, 3 door, 4 floor, 5 wall,
*  6 teleporter, 7 misc. A piece is a row of a table: its category (a row of the tool's window), its group (a sub-row
*  of the category; the Style column of the txt files), the feature mask a client needs to place it, the cliloc of
*  its name, and its tiles in three lists of {slot, id}: solid (the tiles of the piece), multi (the stair multis of
*  the stairs) and window (the wall tiles with a window).
*
* housing.bin, in MultiCollection.uop as "build/multicollection/housing.bin" (the Enhanced Client, Kingdom Reborn and
*  the Classic Clients from 7.0 on), little-endian u32s:
*    tile_type_count, then per tile type: tile_type, piece_count, then per piece: category, group, feature_mask,
*    tooltip_cliloc, then the solid, multi and window lists, each a count n and n x {slot, id}.
*  The file is consumed exactly. A repeated tile type replaces the earlier one, and the tile types other than 1 to 7
*  are skipped, as the client does (UODynamapper, docs/client_research/ghidra-housing/results/uosa_housing.md).
*
* The txt files (doors.txt, misc.txt, floors.txt, teleprts.txt, roof.txt, walls.txt, stairs.txt), tab-separated:
*  - lines end at LF, and the CR before it is whitespace; a UTF-8 BOM at the start is skipped; empty and
*    whitespace-only lines are skipped;
*  - the first line gives the column types, the second the column names, with as many cells;
*  - each further line is a piece. Its cells are the text between the tabs, trimmed of spaces, tabs, CR, VT and FF.
*    They are taken by column name: Category, Style, TID, FeatureMask, and the tile columns of the table
*    (housing_text_columns). A missing column reads as an empty cell; of two columns with one name, the last counts;
*  - a line with another number of cells than the header ends the table, and is reported. The 7.0.20 misc.txt ends
*    this way: its last line has spaces in place of a tab;
*  - a number is ASCII digits only, up to 4294967295. A tile cell that is empty or 0 is an unused slot. A cell that
*    is not a number is reported and left out (0 in Category, Style and TID).
*  On the 2024 and 2026 Classic Clients, which ship both forms, most pieces have the same tiles in the same slots and
*  the same mask; a few floors, walls and misc pieces have their slots in another order, the misc categories are
*  numbered differently from 16 on, and a few walls and misc pieces are in one form only.
*
* The feature masks differ in one value: housing.bin marks the pieces that need no expansion with 0x1, which the
*  client always grants (it checks (flags & mask) != 0), and the txt files with 0. housing_text_feature_mask()
*  gives the txt value of a housing.bin mask.
*/

#ifndef UOFILES_HOUSING_H
#define UOFILES_HOUSING_H

#include "error.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace uofiles
{

/// The tile types of housing.bin, one per table.
enum class HousingTileType : std::uint8_t
{
    stairs = 1,
    roof = 2,
    door = 3,
    floor = 4,
    wall = 5,
    teleporter = 6,
    misc = 7
};
inline constexpr std::size_t kHousingTileTypeCount = 7;

/// The lists of slots of a piece, in their housing.bin order.
enum class HousingList : std::uint8_t
{
    solid = 0,
    multi = 1,
    window = 2
};
inline constexpr std::size_t kHousingListCount = 3;

struct HousingSlot
{
    std::uint32_t slot = 0;     ///< From 1: the column of the txt files, the variant of the piece.
    std::uint32_t id = 0;       ///< A tile id (solid, window) or a multi id (multi).
};

/// How the feature mask of a piece was given.
enum class HousingMask : std::uint8_t
{
    given,      ///< housing.bin, or a number in the FeatureMask cell.
    empty,      ///< A txt file with an empty FeatureMask cell, or no FeatureMask column: feature_mask is 0.
    invalid     ///< A txt file whose FeatureMask cell is not a number: feature_mask is 0.
};

struct HousingPiece
{
    std::uint32_t category = 0;
    std::uint32_t group = 0;            ///< The Style column of the txt files.
    std::uint32_t feature_mask = 0;     ///< As the source gives it (see housing_text_feature_mask).
    std::uint32_t tooltip_cliloc = 0;   ///< The TID column of the txt files.
    std::uint32_t first_slot = 0;       ///< Its first slot in HousingTable::slots: the solid, multi, then window ones.
    std::array<std::uint32_t, kHousingListCount> slot_count{};
    std::uint32_t line = 0;             ///< The line in a txt file (from 1); 0 from housing.bin.
    HousingMask mask = HousingMask::given;
};

/// One table. The slots of all its pieces are in one vector, piece after piece.
struct HousingTable
{
    bool present = false;               ///< The source has the table (it may have no pieces).
    std::vector<HousingPiece> pieces;
    std::vector<HousingSlot> slots;

    /// One list of the slots of a piece of this table.
    std::span<const HousingSlot> list(const HousingPiece& piece, HousingList which) const noexcept;
    void clear() noexcept;
};

/// The seven tables, by tile type.
struct HousingTables
{
    std::array<HousingTable, kHousingTileTypeCount> tables;

    HousingTable& operator[](HousingTileType type) noexcept
    {
        return tables[static_cast<std::size_t>(type) - 1];
    }
    const HousingTable& operator[](HousingTileType type) const noexcept
    {
        return tables[static_cast<std::size_t>(type) - 1];
    }
};

/// Decodes housing.bin into out, replacing every table (those it lacks are left not present). Fails (bad_format) on
///  truncated data or bytes after the last tile type, and then leaves out empty.
bool decode_housing_bin(std::span<const std::uint8_t> bytes, HousingTables& out, Error& err);

/// The txt value of a housing.bin feature mask: 0 for a mask with bit 0x1 (no expansion needed, always granted).
constexpr std::uint32_t housing_text_feature_mask(std::uint32_t bin_mask) noexcept
{
    return ((bin_mask & 1u) != 0) ? 0u : bin_mask;
}

/// A tile column of a txt file, and where its cells go.
struct HousingTextColumn
{
    std::string_view name;
    HousingList list = HousingList::solid;
    std::uint32_t slot = 0;
};

/// The txt file of a table ("doors.txt").
std::string_view housing_text_file_name(HousingTileType type) noexcept;
/// The tile columns of a table, in the order of the txt file.
std::span<const HousingTextColumn> housing_text_columns(HousingTileType type) noexcept;

/// A line or a cell of a txt file that was not read.
struct HousingTextIssue
{
    enum class Kind : std::uint8_t
    {
        not_a_number,   ///< The cell of `column` is not a number: left out (in FeatureMask: the mask is invalid).
        column_count    ///< The line has `cells` cells and the header `columns`: the table ends before it.
    };
    Kind kind = Kind::not_a_number;
    std::uint32_t line = 0;
    std::uint32_t cells = 0;
    std::uint32_t columns = 0;
    std::string column;
};

/// Parses the text of a txt file into table (replacing it) and issues (replacing them). Fails (bad_format) when the
///  text has no two header lines with as many cells.
bool parse_housing_text(std::string_view text, HousingTileType type, HousingTable& table,
                        std::vector<HousingTextIssue>& issues, Error& err);
/// Reads and parses a txt file (up to 16 MB).
bool read_housing_text(const std::string& path, HousingTileType type, HousingTable& table,
                       std::vector<HousingTextIssue>& issues, Error& err);

} // namespace uofiles

#endif // UOFILES_HOUSING_H
