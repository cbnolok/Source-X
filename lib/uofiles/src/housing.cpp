#include "uofiles/binary_file.h"
#include "uofiles/detail/bytes.h"
#include "uofiles/housing.h"
#include <algorithm>

namespace uofiles
{

namespace
{

constexpr std::size_t kPieceHeaderSize = 16;    // category, group, feature_mask, tooltip_cliloc
constexpr std::size_t kMinPieceSize = kPieceHeaderSize + 4 * kHousingListCount;   // and three empty lists
constexpr std::size_t kSlotSize = 8;            // slot, id
constexpr std::uint64_t kMaxTextSize = 16u << 20u;

// The tile columns of each txt file. The slots are those of housing.bin: the stairs columns start with Block, which
//  housing.bin keeps in slot 9 (uosa_housing.md, section 6).
constexpr HousingTextColumn kDoorColumns[] = {
    {"Piece1", HousingList::solid, 1}, {"Piece2", HousingList::solid, 2}, {"Piece3", HousingList::solid, 3},
    {"Piece4", HousingList::solid, 4}, {"Piece5", HousingList::solid, 5}, {"Piece6", HousingList::solid, 6},
    {"Piece7", HousingList::solid, 7}, {"Piece8", HousingList::solid, 8},
};
constexpr HousingTextColumn kFloorColumns[] = {
    {"F1", HousingList::solid, 1},   {"F2", HousingList::solid, 2},   {"F3", HousingList::solid, 3},
    {"F4", HousingList::solid, 4},   {"F5", HousingList::solid, 5},   {"F6", HousingList::solid, 6},
    {"F7", HousingList::solid, 7},   {"F8", HousingList::solid, 8},   {"F9", HousingList::solid, 9},
    {"F10", HousingList::solid, 10}, {"F11", HousingList::solid, 11}, {"F12", HousingList::solid, 12},
    {"F13", HousingList::solid, 13}, {"F14", HousingList::solid, 14}, {"F15", HousingList::solid, 15},
    {"F16", HousingList::solid, 16},
};
constexpr HousingTextColumn kRoofColumns[] = {
    {"North", HousingList::solid, 1},         {"East", HousingList::solid, 2},
    {"South", HousingList::solid, 3},         {"West", HousingList::solid, 4},
    {"NSCrosspiece", HousingList::solid, 5},  {"EWCrosspiece", HousingList::solid, 6},
    {"NDent", HousingList::solid, 7},         {"EDent", HousingList::solid, 8},
    {"SDent", HousingList::solid, 9},         {"WDent", HousingList::solid, 10},
    {"NTPiece", HousingList::solid, 11},      {"ETPiece", HousingList::solid, 12},
    {"STPiece", HousingList::solid, 13},      {"WTPiece", HousingList::solid, 14},
    {"XPiece", HousingList::solid, 15},       {"Extra Piece", HousingList::solid, 16},
};
constexpr HousingTextColumn kWallColumns[] = {
    {"South1", HousingList::solid, 1},            {"South2", HousingList::solid, 2},
    {"South3", HousingList::solid, 3},            {"Corner", HousingList::solid, 4},
    {"East1", HousingList::solid, 5},             {"East2", HousingList::solid, 6},
    {"East3", HousingList::solid, 7},             {"Post", HousingList::solid, 8},
    {"WindowS", HousingList::window, 1},          {"AltWindowS", HousingList::window, 2},
    {"WindowE", HousingList::window, 3},          {"AltWindowE", HousingList::window, 4},
    {"SecondAltWindowS", HousingList::window, 5}, {"SecondAltWindowE", HousingList::window, 6},
};
constexpr HousingTextColumn kStairsColumns[] = {
    {"Block", HousingList::solid, 9},       {"North", HousingList::solid, 1},
    {"East", HousingList::solid, 2},        {"South", HousingList::solid, 3},
    {"West", HousingList::solid, 4},        {"Squared1", HousingList::solid, 5},
    {"Squared2", HousingList::solid, 6},    {"Rounded1", HousingList::solid, 7},
    {"Rounded2", HousingList::solid, 8},    {"MultiNorth", HousingList::multi, 1},
    {"MultiEast", HousingList::multi, 2},   {"MultiSouth", HousingList::multi, 3},
    {"MultiWest", HousingList::multi, 4},
};

bool is_blank(char c) noexcept
{
    return (c == ' ') || (c == '\t') || (c == '\r') || (c == '\v') || (c == '\f');
}

std::string_view trim(std::string_view text) noexcept
{
    while (!text.empty() && is_blank(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && is_blank(text.back()))
        text.remove_suffix(1);
    return text;
}

// The cells of a line: the text between the tabs, trimmed.
void split_cells(std::string_view line, std::vector<std::string_view>& cells)
{
    cells.clear();
    for (;;)
    {
        const std::size_t tab = line.find('\t');
        cells.push_back(trim(line.substr(0, tab)));
        if (tab == std::string_view::npos)
            return;
        line.remove_prefix(tab + 1);
    }
}

// ASCII digits only, up to UINT32_MAX.
bool parse_number(std::string_view cell, std::uint32_t& out) noexcept
{
    if (cell.empty())
        return false;
    std::uint64_t value = 0;
    for (const char c : cell)
    {
        if ((c < '0') || (c > '9'))
            return false;
        value = value * 10u + static_cast<std::uint64_t>(c - '0');
        if (value > 0xFFFFFFFFu)
            return false;
    }
    out = static_cast<std::uint32_t>(value);
    return true;
}

// The non-blank lines of a text, with their line numbers (from 1).
class LineReader
{
public:
    explicit LineReader(std::string_view text) noexcept : m_text(text) {}

    bool next(std::string_view& line, std::uint32_t& number) noexcept
    {
        while (m_pos < m_text.size())
        {
            const std::size_t end = m_text.find('\n', m_pos);
            const std::size_t stop = (end == std::string_view::npos) ? m_text.size() : end;
            line = m_text.substr(m_pos, stop - m_pos);
            m_pos = (end == std::string_view::npos) ? m_text.size() : end + 1;
            ++m_line;
            if (!trim(line).empty())
            {
                number = m_line;
                return true;
            }
        }
        return false;
    }

private:
    std::string_view m_text;
    std::size_t m_pos = 0;
    std::uint32_t m_line = 0;
};

constexpr std::ptrdiff_t kNoColumn = -1;

// The index of the last column named name, or kNoColumn.
std::ptrdiff_t column_of(const std::vector<std::string_view>& names, std::string_view name) noexcept
{
    for (std::size_t i = names.size(); i > 0; --i)
    {
        if (names[i - 1] == name)
            return static_cast<std::ptrdiff_t>(i - 1);
    }
    return kNoColumn;
}

} // namespace

std::span<const HousingSlot> HousingTable::list(const HousingPiece& piece, HousingList which) const noexcept
{
    std::size_t first = piece.first_slot;
    for (std::size_t i = 0; i < static_cast<std::size_t>(which); ++i)
        first += piece.slot_count[i];
    const std::size_t count = piece.slot_count[static_cast<std::size_t>(which)];
    if ((first > slots.size()) || (count > slots.size() - first))
        return {};
    return std::span<const HousingSlot>(slots.data() + first, count);
}

void HousingTable::clear() noexcept
{
    present = false;
    pieces.clear();
    slots.clear();
}

bool decode_housing_bin(std::span<const std::uint8_t> bytes, HousingTables& out, Error& err)
{
    for (HousingTable& table : out.tables)
        table.clear();

    std::size_t pos = 0;
    auto fail = [&](const std::string& what) {
        err.set(Errc::bad_format, "housing.bin: " + what);
        for (HousingTable& table : out.tables)
            table.clear();
        return false;
    };
    auto remaining = [&]() noexcept { return bytes.size() - pos; };
    auto take_u32 = [&]() noexcept {
        const std::uint32_t value = detail::load_u32(bytes.data() + pos);
        pos += 4;
        return value;
    };

    if (remaining() < 4)
        return fail("no tile type count");
    const std::uint32_t type_count = take_u32();
    HousingTable skipped;   // the pieces of a tile type other than 1 to 7
    for (std::uint32_t t = 0; t < type_count; ++t)
    {
        if (remaining() < 8)
            return fail("tile type " + std::to_string(t) + " of " + std::to_string(type_count) + " is truncated");
        const std::uint32_t type = take_u32();
        const std::uint32_t piece_count = take_u32();
        const bool known = (type >= 1) && (type <= kHousingTileTypeCount);
        HousingTable& table = known ? out.tables[type - 1] : skipped;
        table.clear();      // a repeated tile type replaces the earlier one
        table.present = true;
        if (piece_count > remaining() / kMinPieceSize)
            return fail("the " + std::to_string(piece_count) + " pieces of tile type " + std::to_string(type) +
                        " are truncated");
        table.pieces.reserve(piece_count);
        for (std::uint32_t p = 0; p < piece_count; ++p)
        {
            if (remaining() < kMinPieceSize)
                return fail("piece " + std::to_string(p) + " of tile type " + std::to_string(type) + " is truncated");
            HousingPiece piece;
            piece.category = take_u32();
            piece.group = take_u32();
            piece.feature_mask = take_u32();
            piece.tooltip_cliloc = take_u32();
            if (table.slots.size() > 0xFFFFFFFFu - (remaining() / kSlotSize))
                return fail("too many slots");
            piece.first_slot = static_cast<std::uint32_t>(table.slots.size());
            for (std::size_t list = 0; list < kHousingListCount; ++list)
            {
                if (remaining() < 4)
                    return fail("piece " + std::to_string(p) + " of tile type " + std::to_string(type) +
                                " is truncated");
                const std::uint32_t count = take_u32();
                if (count > remaining() / kSlotSize)
                    return fail("the " + std::to_string(count) + " slots of piece " + std::to_string(p) +
                                " of tile type " + std::to_string(type) + " are truncated");
                piece.slot_count[list] = count;
                for (std::uint32_t k = 0; k < count; ++k)
                {
                    HousingSlot slot;
                    slot.slot = take_u32();
                    slot.id = take_u32();
                    table.slots.push_back(slot);
                }
            }
            table.pieces.push_back(piece);
        }
    }
    if (pos != bytes.size())
        return fail(std::to_string(remaining()) + " bytes after the last of " + std::to_string(type_count) +
                    " tile types");
    return true;
}

std::string_view housing_text_file_name(HousingTileType type) noexcept
{
    switch (type)
    {
        case HousingTileType::stairs:       return "stairs.txt";
        case HousingTileType::roof:         return "roof.txt";
        case HousingTileType::door:         return "doors.txt";
        case HousingTileType::floor:        return "floors.txt";
        case HousingTileType::wall:         return "walls.txt";
        case HousingTileType::teleporter:   return "teleprts.txt";
        case HousingTileType::misc:         return "misc.txt";
    }
    return {};
}

std::span<const HousingTextColumn> housing_text_columns(HousingTileType type) noexcept
{
    switch (type)
    {
        case HousingTileType::stairs:       return kStairsColumns;
        case HousingTileType::roof:         return kRoofColumns;
        case HousingTileType::door:         return kDoorColumns;
        case HousingTileType::floor:        return kFloorColumns;
        case HousingTileType::wall:         return kWallColumns;
        case HousingTileType::teleporter:   return kFloorColumns;
        case HousingTileType::misc:         return kDoorColumns;
    }
    return {};
}

bool parse_housing_text(std::string_view text, HousingTileType type, HousingTable& table,
                        std::vector<HousingTextIssue>& issues, Error& err)
{
    table.clear();
    issues.clear();
    if ((text.size() >= 3) && (static_cast<unsigned char>(text[0]) == 0xEF) &&
        (static_cast<unsigned char>(text[1]) == 0xBB) && (static_cast<unsigned char>(text[2]) == 0xBF))
        text.remove_prefix(3);

    LineReader lines(text);
    std::string_view line;
    std::uint32_t line_number = 0;
    std::vector<std::string_view> cells;
    std::vector<std::string_view> names;
    if (!lines.next(line, line_number))
    {
        err.set(Errc::bad_format, "no column types line");
        return false;
    }
    split_cells(line, cells);
    if (!lines.next(line, line_number))
    {
        err.set(Errc::bad_format, "no column names line");
        return false;
    }
    split_cells(line, names);
    if (names.size() != cells.size())
    {
        err.set(Errc::bad_format, "the column names (line " + std::to_string(line_number) + ") are " +
                                      std::to_string(names.size()) + ", the column types " +
                                      std::to_string(cells.size()));
        return false;
    }
    const std::size_t column_count = names.size();

    const std::ptrdiff_t category_column = column_of(names, "Category");
    const std::ptrdiff_t group_column = column_of(names, "Style");
    const std::ptrdiff_t tooltip_column = column_of(names, "TID");
    const std::ptrdiff_t mask_column = column_of(names, "FeatureMask");
    const std::span<const HousingTextColumn> tile_columns = housing_text_columns(type);
    std::vector<std::ptrdiff_t> tile_column_index;
    tile_column_index.reserve(tile_columns.size());
    for (const HousingTextColumn& column : tile_columns)
        tile_column_index.push_back(column_of(names, column.name));

    auto not_a_number = [&](std::string_view column) {
        HousingTextIssue issue;
        issue.kind = HousingTextIssue::Kind::not_a_number;
        issue.line = line_number;
        issue.column = std::string(column);
        issues.push_back(std::move(issue));
    };
    // A number column: empty or missing is 0, anything else not a number is reported and read as 0.
    auto read_number = [&](std::ptrdiff_t index, std::string_view column) -> std::uint32_t {
        if (index == kNoColumn)
            return 0;
        const std::string_view cell = cells[static_cast<std::size_t>(index)];
        std::uint32_t value = 0;
        if (!cell.empty() && !parse_number(cell, value))
            not_a_number(column);
        return value;
    };

    table.present = true;
    std::array<std::vector<HousingSlot>, kHousingListCount> lists;
    while (lines.next(line, line_number))
    {
        split_cells(line, cells);
        if (cells.size() != column_count)
        {
            HousingTextIssue issue;
            issue.kind = HousingTextIssue::Kind::column_count;
            issue.line = line_number;
            issue.cells = static_cast<std::uint32_t>(std::min<std::size_t>(cells.size(), 0xFFFFFFFFu));
            issue.columns = static_cast<std::uint32_t>(std::min<std::size_t>(column_count, 0xFFFFFFFFu));
            issues.push_back(std::move(issue));
            break;
        }

        HousingPiece piece;
        piece.line = line_number;
        piece.category = read_number(category_column, "Category");
        piece.group = read_number(group_column, "Style");
        piece.tooltip_cliloc = read_number(tooltip_column, "TID");
        const std::string_view mask_cell =
            (mask_column == kNoColumn) ? std::string_view() : cells[static_cast<std::size_t>(mask_column)];
        if (mask_cell.empty())
            piece.mask = HousingMask::empty;
        else if (parse_number(mask_cell, piece.feature_mask))
            piece.mask = HousingMask::given;
        else
        {
            piece.mask = HousingMask::invalid;
            piece.feature_mask = 0;
            not_a_number("FeatureMask");
        }

        for (std::size_t k = 0; k < tile_columns.size(); ++k)
        {
            if (tile_column_index[k] == kNoColumn)
                continue;
            const std::string_view cell = cells[static_cast<std::size_t>(tile_column_index[k])];
            if (cell.empty())
                continue;
            std::uint32_t id = 0;
            if (!parse_number(cell, id))
            {
                not_a_number(tile_columns[k].name);
                continue;
            }
            if (id != 0)
                lists[static_cast<std::size_t>(tile_columns[k].list)].push_back(HousingSlot{tile_columns[k].slot, id});
        }
        piece.first_slot = static_cast<std::uint32_t>(table.slots.size());
        for (std::size_t list = 0; list < kHousingListCount; ++list)
        {
            piece.slot_count[list] = static_cast<std::uint32_t>(lists[list].size());
            table.slots.insert(table.slots.end(), lists[list].begin(), lists[list].end());
            lists[list].clear();
        }
        table.pieces.push_back(piece);
    }
    return true;
}

bool read_housing_text(const std::string& path, HousingTileType type, HousingTable& table,
                       std::vector<HousingTextIssue>& issues, Error& err)
{
    table.clear();
    issues.clear();
    BinaryFile file;
    if (!file.open(path, err))
        return false;
    if (file.size() > kMaxTextSize)
    {
        err.set(Errc::bad_format, "'" + path + "': " + std::to_string(file.size()) + " bytes, more than " +
                                      std::to_string(kMaxTextSize));
        return false;
    }
    std::string text(static_cast<std::size_t>(file.size()), '\0');
    if (!text.empty() && !file.read_at(0, text.data(), text.size(), err))
        return false;
    if (!parse_housing_text(text, type, table, issues, err))
    {
        err.message = "'" + path + "': " + err.message;
        return false;
    }
    return true;
}

} // namespace uofiles
