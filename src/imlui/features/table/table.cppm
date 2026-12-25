// Table: a data table with a header row and selectable rows, as a typed element. The rows are Lua data (a sequence of
// rows, each a list of cell values or a table of named fields) or a C++ list model, read through frame.node() every
// frame, and only those in view (ImGuiListClipper).
//
// Columns are strings (the title) or tables (Column below), read each frame like the rows. A column's `cell` function
// builds an element per row: the Lua side (src/resources/imlui/_dsl/containers.lua, ui.Table) builds a row's cells as
// one delegate, a Row whose child `c` is column c's cell, cached like a ListView's (imlui.ui.delegates). The Row itself
// never renders: the table renders its children, each in its column.
//
// Sorting changes the order the rows are shown in (m_order), not the rows: every index a script sees (currentRow,
// selectedRows, onRowClicked, a cell's) is one of `rows`. The order is kept while it is still right, which is checked
// on each frame for a table of at most alwaysChecked rows, and for a longer one when it got another list (or its C++
// model changed): comparing a hundred thousand neighbours on each frame would cost more than drawing the table.
//
// With a `height` the rows scroll in ImGui's own child window of the table, under the header (a frozen row), which
// scrolls by touch as a ScrollView does (imlui.ui.scroll_region), without the overscroll effect: it would pull the
// header along. The scrollbar is the table's own (beginScrollbar): ImGui's is as tall as that window, beside the header
// too, and would cut the header short.
export module imlui.features.table.table;

import std;

import lua;
import lua.stack_guard;
import imgui;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.controls;
import imlui.skin;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.runtime.focus_keys;
import imlui.runtime.layout_box;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.list_model;
import imlui.types.lua_convert;
import imlui.types.props;
import imlui.types.type_builder;
import imlui.types.type_info;
import imlui.ui.culling;
import imlui.ui.delegates;
import imlui.ui.scroll_indicator;
import imlui.ui.scroll_region;
import imlui.widgets.theme_access;
import imlui.features.table.look;
import imlui.features.table.neutral;
import imlui.features.table.sort_key;

export namespace imlui {

/// A data table with selectable rows, sorted by a click on a header.
///
/// Props:   rowHeight = 52, border = true, currentRow = 0 (1-based; 0 = none), selection = "single",
///          selectedRows = {}, sortable = false, sortColumn = 0, sortDescending = false, resizable = false
/// Raw:     columns (titles or column tables), rows (a list of rows or a C++ list model), key, width, height
/// Signals: onRowClicked(self, row)
/// Two-way: currentRow, selectedRows, sortColumn, sortDescending
///
/// A row that isn't a table renders empty and is reported as a script error (when it is in view). At most 511 columns
/// (ImGui's limit) are shown; more are reported. A rowHeight below 1 is reported and taken as 1 (NaN or infinity: 52).
class Table final : public Element {
public:
    /// What a click on a row selects.
    enum class Selection { None, Single, Multiple };

    static void declare(TypeBuilder<Table>& type);

    void render(Frame& frame) override;

    /// The titles of the columns shown when the table last rendered.
    [[nodiscard]] std::vector<std::string> columns() const;
    [[nodiscard]] double rowHeight() const; ///< dp
    void setRowHeight(double height);
    [[nodiscard]] bool border() const;
    void setBorder(bool border);
    [[nodiscard]] int currentRow() const;
    void setCurrentRow(int row);
    [[nodiscard]] Selection selection() const;
    void setSelection(Selection selection);
    /// The selected rows (1-based, ascending) of a table with Selection::Multiple.
    [[nodiscard]] const std::vector<int>& selectedRows() const;
    void setSelectedRows(std::vector<int> rows);
    [[nodiscard]] bool sortable() const;
    void setSortable(bool sortable);
    /// The column the rows are sorted by (1-based); 0: they are shown in their own order.
    [[nodiscard]] int sortColumn() const;
    void setSortColumn(int column);
    [[nodiscard]] bool sortDescending() const;
    void setSortDescending(bool descending);
    [[nodiscard]] bool resizable() const;
    void setResizable(bool resizable);

private:
    /// A column as its entry of `columns` says.
    struct Column {
        std::string title;
        std::string key;       ///< the row's field it shows; "": the row's value at the column's place
        float width = 0.0f;    ///< dp; 0: it shares what the others leave
        float setWidth = 0.0f; ///< the `width` (dp) ImGui was given: a resized column keeps the user's until it changes
        float align = 0.0f;    ///< 0 start, 0.5 center, 1 end
        bool sortable = true;
        bool format = false; ///< it has a `format` function
        bool cell = false;   ///< it has a `cell` function
    };
    /// The rows of one render: the value of `rows`, on the Lua stack.
    struct Rows {
        int index = 0; ///< its stack index
        std::size_t count = 0;
        const ListModel* model = nullptr; ///< when it is a C++ list model
    };
    /// What the user did while the table was drawn, handled once it is: the handlers may change anything.
    struct Input {
        int row = 0;        ///< the row clicked (1-based)
        std::size_t at = 0; ///< where it is shown
        int header = 0;     ///< the header clicked (1-based)
        bool selectAll = false;
    };

    /// Reads `columns`, on top of the stack (it stays there), into m_columns. False without any.
    bool readColumns(lua::State* state);
    /// Reads the column table on top of the stack (it stays there), `columns[number]`.
    void readColumn(lua::State* state, Column& column, std::size_t number);
    /// Pushes `rows` and returns what it holds.
    static Rows pushRows(const luaui::Node& node);
    /// How many rows there are now: a cell's handler may have removed some since pushRows().
    [[nodiscard]] static std::size_t countNow(lua::State* state, const Rows& rows);
    /// Pushes row `i` (0-based).
    static void pushRow(lua::State* state, const Rows& rows, std::size_t i);
    /// Pushes the value of column `c` (0-based) of the row on top of the stack.
    void pushValue(lua::State* state, std::size_t c) const;
    /// Makes `key` what row `i` (0-based) is sorted by.
    void readKey(lua::State* state, const Rows& rows, std::size_t i, SortKey& key) const;
    /// Brings m_order up to date with the rows and the sort.
    void updateOrder(const luaui::Node& node, const Rows& rows);
    /// Whether the rows are still sorted the way m_order shows them.
    [[nodiscard]] bool inOrder(lua::State* state, const Rows& rows) const;
    /// The row (0-based) shown at `at`, and where row `i` is shown.
    [[nodiscard]] std::size_t rowAt(std::size_t at) const;
    [[nodiscard]] std::optional<std::size_t> placeOf(std::size_t i, std::size_t count) const;

    /// Just after BeginTable(): keeps a gutter `width` (pixels) wide beside the rows free and, when `interact` (once a
    /// frame), draws the scrollbar in it, below the header, and scrolls by it.
    static void beginScrollbar(Frame& frame, float width, float headerHeight, bool interact);
    /// `rounding`: the radius (pixels) of the corners the header is in, its card's.
    void renderHeader(const Frame& frame, const table::TableChrome& chrome, float rounding, Input& input);
    void renderRows(Frame& frame, const Rows& rows, int columnsIndex, float rowHeight, const table::TableChrome& chrome,
                    Input& input);
    /// The text of column `c` (0-based) of the row at stack index `row`.
    void renderText(lua::State* state, std::size_t c, int row, int columnsIndex, float rowHeight,
                    std::optional<Color> color);
    /// The element the `cell` of column `c` (0-based) built, one of the row's at stack index `cells`.
    void renderElement(Frame& frame, int cells, std::size_t c, float rowHeight);
    void handle(const Input& input, std::size_t count);
    /// The selection after a click on row `row` (1-based), shown at `at`.
    void select(int row, std::size_t at, std::size_t count);

    std::vector<Column> m_columns;
    double m_rowHeight = 52.0; ///< as set; rowHeightToUse() is what render() uses
    bool m_border = true;
    int m_currentRow = 0;
    Selection m_selection = Selection::Single;
    std::vector<int> m_selected; ///< 1-based, ascending
    int m_anchor = 0;            ///< where a Shift + click's range starts: the last row clicked without Shift
    bool m_sortable = false;
    int m_sortColumn = 0;
    bool m_sortDescending = false;
    bool m_resizable = false;

    std::vector<std::uint32_t> m_order; ///< the row (0-based) shown at each place; empty: the rows' own order
    // What m_order was made or last checked for. The list itself is in `__sorted` (ui.Table), a weak table: a new list
    // may be at a collected one's address.
    std::uint64_t m_sortedRevision = 0;
    int m_sortedColumn = 0;
    std::string m_sortedKey;
    bool m_sortedDescending = false;

    std::vector<std::size_t> m_held; ///< rows (0-based) that render though out of view (cull::held)
    bool m_editing = false;          ///< a row held the active item last frame: the order stays meanwhile

    ImGuiID m_window = 0; ///< the scrolling rows' window and its scroll on the last frame (with a `height`)
    ImVec2 m_scroll;
    int m_scrollFrame = -1;

    std::string m_message; ///< the buffer error messages are formatted into (see reportFormatted)
};

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::Table::Selection> {
    static constexpr std::string_view name = "TableSelection";
    static constexpr std::string_view doc = "What a click on a Table's row selects.";
    static constexpr std::pair<imlui::Table::Selection, std::string_view> values[] = {
        {imlui::Table::Selection::None, "none"},
        {imlui::Table::Selection::Single, "single"},
        {imlui::Table::Selection::Multiple, "multiple"},
    };
};

module :private;

namespace imlui {

namespace {

constexpr std::size_t maxColumns = 511; // BeginTable() asserts columns < IMGUI_TABLE_MAX_COLUMNS (512)
constexpr double defaultRowHeight = 52.0;
/// The smallest row height used: ImGuiListClipper measures the rows by it, and at 0 (or close) every row is in view.
constexpr double minRowHeight = 1.0;
/// Up to this many rows, a sorted table's order is checked on each frame (an edit in place moves its row).
constexpr std::size_t alwaysChecked = 4096;
/// The most rows out of view that render because they hold something (as ListView's).
constexpr std::size_t maxHeld = 16;
/// How many rows' cell elements are kept built (as a ListView's default cacheSize).
constexpr int cacheSize = 256;
/// The element's weak table whose entry 1 is the list m_order was made for (ui.Table).
constexpr const char* sortedField = "__sorted";

/// The row height render() uses for `height` (dp): at least minRowHeight, the default for NaN or infinity.
[[nodiscard]] double rowHeightToUse(double height) {
    return std::isfinite(height) ? std::max(height, minRowHeight) : defaultRowHeight;
}

/// Reports an error (luaui::reportError) that a render meets on every frame while it lasts: formatted into `buffer`,
/// which keeps its capacity (no allocation once it has grown), and passed on, as a copy, only when it isn't
/// recorded already (what reportError would find, and drop).
template <class... Args>
void reportFormatted(std::string& buffer, std::format_string<Args...> format, Args&&... args) {
    buffer.clear();
    std::format_to(std::back_inserter(buffer), format, std::forward<Args>(args)...);
    if (std::ranges::find(luaui::errors(), buffer) == luaui::errors().end()) luaui::reportError(buffer);
}

/// Whether the item `id` has the keyboard focus and shows it.
[[nodiscard]] bool showsFocus(ImGuiID id) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    return g.NavId == id && g.NavCursorVisible;
}

/// Puts field `key` of the table on top of the stack into `out`, as text ("" for nil).
void readText(lua::State* state, const char* key, std::string& out) {
    out.clear();
    if (lua::getfield(state, -1, key) != lua::Type::Nil) {
        out = lua::pushToString(state, -1);
        lua::pop(state);
    }
    lua::pop(state);
}

/// Whether field `key` of the table on top of the stack is a function.
[[nodiscard]] bool hasFunction(lua::State* state, const char* key) {
    const bool is = lua::getfield(state, -1, key) == lua::Type::Function;
    lua::pop(state);
    return is;
}

} // namespace

void Table::declare(TypeBuilder<Table>& type) {
    type.doc(
        "A data table: a header and selectable rows, in an outlined card. It can sort its rows by a click on a "
        "header (`sortable`), let the user resize the columns (`resizable`), select several rows (`selection`) and "
        "scroll under its header (`height`).\n"
        "Natural size: fills the available width (raw `width`), as tall as all its `rows` (raw `height`: the rows "
        "scroll).");
    type.fillsWidth(); // an unset width fills
    type.property("rowHeight", &Table::rowHeight, &Table::setRowHeight)
        .doc("Every row's height (dp), 52 by default (unset, a skin may use its own: Fluent's 44dp). Below 1 it is "
             "reported and 1 is used (52 for NaN or infinity).")
        .property("border", &Table::border, &Table::setBorder)
        .doc("Wraps the table in an outlined card (`true`).")
        .property("currentRow", &Table::currentRow, &Table::setCurrentRow)
        .doc("Two-way. The selected row, 1-based; 0 (default) means none. With `selection = \"multiple\"`, the row "
             "clicked last.")
        .property("selection", &Table::selection, &Table::setSelection)
        .doc("What a click on a row selects: `\"single\"` (the default: `currentRow`), `\"multiple\"` "
             "(`selectedRows`, with Ctrl, Shift and Ctrl+A; a finger's tap adds or removes a row) or `\"none\"`.")
        .property("selectedRows", &Table::selectedRows, &Table::setSelectedRows)
        .doc("Two-way. The selected rows with `selection = \"multiple\"`: their 1-based indices in `rows`, ascending.")
        .property("sortable", &Table::sortable, &Table::setSortable)
        .doc("A click on a header sorts the rows by its column, a second one the other way round (`false`). `rows` "
             "itself isn't changed.")
        .property("sortColumn", &Table::sortColumn, &Table::setSortColumn)
        .doc("Two-way. The column the rows are sorted by, 1-based; 0 (default): they are shown in their own order.")
        .property("sortDescending", &Table::sortDescending, &Table::setSortDescending)
        .doc("Two-way. Sorts from the largest to the smallest (`false`).")
        .property("resizable", &Table::resizable, &Table::setResizable)
        .doc("The user can drag the edges between the headers to resize the columns; a double click on one fits the "
             "column to its content (`false`).")
        .signal<int>("onRowClicked", {"row"})
        .doc(
            "Called when a row is clicked, with its 1-based index in `rows` (after the rows are drawn: the handler may "
            "change `rows`).");
    type.rawProperty("columns", "(string|TableColumn)[]")
        .doc("The columns: a title each, or a table (`title`, `key`, `width`, `align`, `format`, `cell`, `sortable`). "
             "Nothing is drawn without columns. At most 511 are shown.");
    type.rawProperty("rows", "any[]|ListModel<any>")
        .doc(
            "The rows: a list (or a C++ list model) of rows, each a list of cell values or a table of the fields the "
            "columns' `key`s name. Values are converted to strings (`nil` is empty). Read while rendering: only the "
            "rows in view are drawn and read, so a long table costs what its visible rows do. A row that isn't a table "
            "draws empty and is reported.");
    type.rawProperty("key", "KeyFunction<any>", RawRead::ValueOnly)
        .doc("Keeps the elements the columns' `cell` functions built by key instead of by the row's index, as a "
             "ListView's `key` does.");
}

void Table::render(Frame& frame) {
    lua::State* state = frame.node().state();
    const int top = lua::gettop(state);
    frame.node().push("columns");
    if (!readColumns(state)) {
        lua::settop(state, top);
        return;
    }
    const int columnsIndex = lua::gettop(state);
    const Rows rows = pushRows(frame.node());
    updateOrder(frame.node(), rows);

    const int columnCount = static_cast<int>(m_columns.size());
    const table::TableChrome chrome = table::tableLook().chrome();
    // A skin's own row height (Fluent's DataGrid rows) unless the script set one.
    float rowH = chrome.rowHeight > 0 && !frame.node().has("rowHeight")
                     ? chrome.rowHeight
                     : frame.dp(static_cast<float>(rowHeightToUse(m_rowHeight)));
    if (chrome.rowStep > 0) rowH = std::max(1.0f, std::floor(rowH / chrome.rowStep)) * chrome.rowStep;
    const bool scrolls = frame.size("height") != 0.0f;
    const float height = scrolls ? std::max(chrome.headerHeight, frame.resolvedHeight()) : 0.0f;
    Input input;
    float rounding = 0.0f;
    if (m_border) {
        skin().beginCard("##tablecard", CardVariant::Outlined, frame.size("width"), Insets{}, height, std::nullopt,
                         -1.0f);
        windows::note(); // the card's child window, current until endCard()
        rounding = ImGui::GetCurrentWindow()->WindowRounding;
    }
    ImGui::PushStyleColor(ImGuiCol_TableBorderLight, chrome.border.vec4());
    ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, chrome.border.vec4());
    ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, ImVec4{0.0f, 0.0f, 0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_Header, chrome.header.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {chrome.cellPaddingX, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {frame.dp(8), 0});
    // ImGui opens the rows' window itself and takes no flags for it: a bar of no width is one not shown.
    const bool bars = scrolls && scrollbarFlags(std::nullopt) == ImGuiWindowFlags_None;
    const float barWidth = ImGui::GetStyle().ScrollbarSize;
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, scrolls ? 0.0f : barWidth);
    ImGuiTableFlags flags = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchSame |
                            ImGuiTableFlags_PadOuterX | ImGuiTableFlags_NoSavedSettings;
    if (m_resizable) flags |= ImGuiTableFlags_Resizable | ImGuiTableFlags_NoBordersInBodyUntilResize;
    if (scrolls) flags |= ImGuiTableFlags_ScrollY;
    const bool track = scrolls && ImGui::GetFrameCount() != m_scrollFrame;
    const ImGuiID view = ImGui::GetID("##table"); // its touch ID
    if (track) scroll_region::applyTouch(view, m_window, m_scroll);
    // A table with a border fills its card, which takes the size; a plain one takes it itself (unset: the available).
    const ImVec2 outerSize{m_border ? 0.0f : frame.resolvedWidth(), m_border ? 0.0f : height};
    if (ImGui::BeginTable("##table", columnCount, flags, outerSize)) {
        windows::noteTable(); // its ImGui table (and its rows' window): removed once it is gone
        // Before the touch is offered to the rows: a press on the bar is the bar's.
        if (bars && ImGui::GetScrollMaxY() > 0.0f) beginScrollbar(frame, barWidth, chrome.headerHeight, track);
        if (track) {
            m_scrollFrame = ImGui::GetFrameCount();
            m_window = ImGui::GetCurrentWindow()->ID;
            m_scroll = {ImGui::GetScrollX(), ImGui::GetScrollY()};
            const bool hovered =
                ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
            scroll_region::track(view, hovered, false, ImGui::GetScrollMaxY() > 0.0f);
        }
        ImGui::TableSetupScrollFreeze(0, scrolls ? 1 : 0);
        renderHeader(frame, chrome, rounding, input);
        ImGui::PopStyleVar(); // the scrollbar's: what scrolls in a cell has its own
        renderRows(frame, rows, columnsIndex, rowH, chrome, input);
        if (track) drawScrollIndicator(std::nullopt, chrome.headerHeight);
        ImGui::EndTable();
        // The rows' window is the last item then: a stop of its own, entered with Enter, as a ScrollView.
        if (scrolls && showsFocus(ImGui::GetItemID()))
            skin().scrollFocus(ImGui::GetWindowDrawList(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    } else {
        ImGui::PopStyleVar();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(4);
    if (m_border) skin().endCard();
    const std::size_t count = input.row > 0 || input.selectAll ? countNow(state, rows) : rows.count;
    lua::settop(state, top);
    handle(input, count);
}

bool Table::readColumns(lua::State* state) {
    const int columns = lua::gettop(state);
    if (!lua::istable(state, columns)) {
        if (!lua::isnil(state, columns))
            reportFormatted(m_message, "Table.columns: a list of titles or column tables expected, got a {}",
                            lua::typeName(state, columns));
        m_columns.clear();
        return false;
    }
    const auto given = static_cast<std::size_t>(std::max<lua::Integer>(0, lua::lastIndex(state, columns)));
    if (given > maxColumns) reportFormatted(m_message, "Table: {} columns, at most {} are shown", given, maxColumns);
    m_columns.resize(std::min(given, maxColumns));
    for (std::size_t c = 0; c < m_columns.size(); ++c) {
        Column& column = m_columns[c]; // its strings keep their buffers
        column.title.clear();
        column.key.clear();
        column.width = column.align = 0.0f;
        column.sortable = true;
        column.format = column.cell = false;
        if (lua::rawgeti(state, columns, static_cast<lua::Integer>(c) + 1) == lua::Type::Table) {
            readColumn(state, column, c + 1);
        } else if (lua::isstring(state, -1)) { // a number too
            column.title = lua::pushToString(state, -1);
            lua::pop(state);
        } else {
            reportFormatted(m_message, "Table.columns[{}]: a title or a column table expected, got a {}", c + 1,
                            lua::typeName(state, -1));
        }
        lua::pop(state);
    }
    return !m_columns.empty();
}

void Table::readColumn(lua::State* state, Column& column, std::size_t number) {
    readText(state, "title", column.title);
    readText(state, "key", column.key);
    if (lua::getfield(state, -1, "width") != lua::Type::Nil) {
        const double width = lua::type(state, -1) == lua::Type::Number ? lua::tonumber(state, -1) : -1.0;
        if (std::isfinite(width) && width >= 0.0)
            column.width = static_cast<float>(width);
        else
            reportFormatted(m_message, "Table.columns[{}].width: a number of dp >= 0 expected", number);
    }
    lua::pop(state);
    if (lua::getfield(state, -1, "align") != lua::Type::Nil) {
        const std::string_view align =
            lua::type(state, -1) == lua::Type::String ? lua::tostring(state, -1) : std::string_view{};
        if (align == "center")
            column.align = 0.5f;
        else if (align == "end")
            column.align = 1.0f;
        else if (align != "start")
            reportFormatted(m_message, R"(Table.columns[{}].align: "start", "center" or "end" expected)", number);
    }
    lua::pop(state);
    column.sortable = lua::getfield(state, -1, "sortable") == lua::Type::Nil || lua::toboolean(state, -1);
    lua::pop(state);
    column.format = hasFunction(state, "format");
    column.cell = hasFunction(state, "cell");
}

Table::Rows Table::pushRows(const luaui::Node& node) {
    lua::State* state = node.state();
    const lua::Type type = node.push("rows");
    Rows rows{.index = lua::gettop(state)};
    if (type != lua::Type::Table) rows.model = ListModel::fromLua(state, rows.index);
    rows.count = countNow(state, rows);
    return rows;
}

std::size_t Table::countNow(lua::State* state, const Rows& rows) {
    std::size_t count = 0;
    if (lua::istable(state, rows.index))
        // To the largest index, not the border `#rows` picks: a nil row (reported) doesn't hide the rows after it.
        count = static_cast<std::size_t>(std::max<lua::Integer>(0, lua::lastIndex(state, rows.index)));
    else if (const ListModel* model = ListModel::fromLua(state, rows.index)) // not rows.model: it may be gone
        count = model->count();
    return std::min(count, static_cast<std::size_t>(std::numeric_limits<int>::max()));
}

void Table::pushRow(lua::State* state, const Rows& rows, std::size_t i) {
    const auto index = static_cast<lua::Integer>(i) + 1;
    if (!rows.model) {
        lua::rawgeti(state, rows.index, index);
        return;
    }
    lua::pushinteger(state, index);
    lua::gettable(state, rows.index);
}

void Table::pushValue(lua::State* state, std::size_t c) const {
    if (const std::string& key = m_columns[c].key; key.empty())
        lua::rawgeti(state, -1, static_cast<lua::Integer>(c) + 1);
    else
        lua::getfield(state, -1, key.c_str()); // through a metatable too: a row may be a state
}

void Table::readKey(lua::State* state, const Rows& rows, std::size_t i, SortKey& key) const {
    key.kind = SortKey::Kind::None;
    pushRow(state, rows, i);
    if (lua::istable(state, -1)) {
        pushValue(state, static_cast<std::size_t>(m_sortColumn) - 1);
        key.assign(state, lua::gettop(state));
        lua::pop(state);
    }
    lua::pop(state);
}

std::size_t Table::rowAt(std::size_t at) const { return m_order.empty() ? at : m_order[at]; }

std::optional<std::size_t> Table::placeOf(std::size_t i, std::size_t count) const {
    if (i >= count) return std::nullopt;
    if (m_order.empty()) return i;
    const auto it = std::ranges::find(m_order, static_cast<std::uint32_t>(i));
    if (it == m_order.end()) return std::nullopt;
    return static_cast<std::size_t>(it - m_order.begin());
}

void Table::updateOrder(const luaui::Node& node, const Rows& rows) {
    lua::State* state = node.state();
    if (m_sortColumn < 1 || static_cast<std::size_t>(m_sortColumn) > m_columns.size()) {
        m_order.clear();
        m_sortedColumn = 0;
        return;
    }
    const std::string& field = m_columns[static_cast<std::size_t>(m_sortColumn) - 1].key;
    const lua::StackGuard guard{state};
    // Without its weak table (an element ui.Table didn't make) every list is another one.
    const bool known = node.pushRaw(sortedField) == lua::Type::Table;
    const int sorted = lua::gettop(state);
    const auto remember = [&] {
        if (!known) return;
        lua::pushvalue(state, rows.index);
        lua::rawseti(state, sorted, 1);
    };
    const std::uint64_t revision = rows.model ? rows.model->revision() : 0;
    if (m_sortedColumn == m_sortColumn && m_sortedDescending == m_sortDescending && m_sortedKey == field &&
        m_order.size() == rows.count) {
        if (m_editing) return; // a cell being edited doesn't move away from under the cursor
        bool same = false;
        if (known && revision == m_sortedRevision) {
            lua::rawgeti(state, sorted, 1);
            same = lua::rawequal(state, -1, rows.index);
            lua::pop(state);
        }
        if (!same) remember();
        m_sortedRevision = revision;
        if (same && (rows.model || rows.count > alwaysChecked)) return;
        if (inOrder(state, rows)) return;
    }
    std::vector<SortKey> keys(rows.count);
    for (std::size_t i = 0; i < rows.count; ++i)
        readKey(state, rows, i, keys[i]);
    m_order.resize(rows.count);
    std::iota(m_order.begin(), m_order.end(), std::uint32_t{0});
    // Equal rows keep their own order, in both directions.
    std::ranges::stable_sort(
        m_order, [&](std::uint32_t a, std::uint32_t b) { return compareKeys(keys[a], keys[b], m_sortDescending) < 0; });
    remember();
    m_sortedRevision = revision;
    m_sortedColumn = m_sortColumn;
    m_sortedKey = field;
    m_sortedDescending = m_sortDescending;
}

bool Table::inOrder(lua::State* state, const Rows& rows) const {
    SortKey last;
    SortKey key;
    for (std::size_t at = 0; at < m_order.size(); ++at) {
        readKey(state, rows, m_order[at], key);
        if (at > 0) {
            const int order = compareKeys(last, key, m_sortDescending);
            if (order > 0 || (order == 0 && m_order[at - 1] > m_order[at])) return false;
        }
        std::swap(last, key);
    }
    return true;
}

void Table::beginScrollbar(Frame& frame, float width, float headerHeight, bool interact) {
    ImGuiTable* table = ImGui::GetCurrentContext()->CurrentTable;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    // The columns and the lines between the rows are laid out in what is left, as beside ImGui's own bar.
    const float right = window->InnerRect.Max.x;
    const float left = std::max(table->WorkRect.Min.x, right - width);
    table->WorkRect.Max.x = std::min(table->WorkRect.Max.x, left);
    table->InnerClipRect.Max.x = std::max(table->InnerClipRect.Min.x, std::min(table->InnerClipRect.Max.x, left));
    if (!interact || table->HostSkipItems) return;

    // The header's line goes on to the table's edge, over the bar.
    const float top = window->InnerRect.Min.y + headerHeight;
    window->DrawList->AddLineH(left, right, top, ImGui::GetColorU32(ImGuiCol_TableBorderStrong), table->BorderSize,
                               ImDrawFlags_StrokeCenterBiased);
    const ImRect bar{{left, top + table->BorderSize}, {right, window->InnerRect.Max.y}};
    const auto visible = static_cast<ImS64>(bar.GetHeight());
    if (visible <= 0) return;
    auto scroll = static_cast<ImS64>(window->Scroll.y);
    const ImS64 before = scroll;
    const bool skip = std::exchange(window->SkipItems, false); // BeginTable() lets no item in before the first row
    ImGui::ScrollbarEx(bar, ImGui::GetWindowScrollbarID(window, ImGuiAxis_Y), ImGuiAxis_Y, &scroll, visible,
                       visible + static_cast<ImS64>(window->ScrollMax.y), ImDrawFlags_RoundNone);
    window->SkipItems = skip;
    if (scroll == before) return;
    ImGui::SetScrollY(static_cast<float>(scroll)); // the window has begun: from the next frame
    frame.requestFrame();
}

void Table::renderHeader(const Frame& frame, const table::TableChrome& chrome, float rounding, Input& input) {
    ImGuiTable* table = ImGui::GetCurrentContext()->CurrentTable;
    for (std::size_t c = 0; c < m_columns.size(); ++c) {
        Column& column = m_columns[c];
        const float width = std::floor(frame.dp(column.width));
        ImGui::TableSetupColumn(column.title.c_str(),
                                width > 0.0f ? ImGuiTableColumnFlags_WidthFixed : ImGuiTableColumnFlags_WidthStretch,
                                width);
        // ImGui takes the width of a new column only. One the user can't resize always has its own (a zoom changes
        // it), and one they can goes back to it when `width` changes; ImGui scales what they chose with the zoom.
        if (width > 0.0f && (!m_resizable || column.setWidth != column.width))
            table->Columns[static_cast<int>(c)].WidthRequest = width;
        column.setWidth = column.width;
    }
    const float headH = chrome.headerHeight;
    ImGui::TableNextRow(m_resizable ? ImGuiTableRowFlags_Headers : 0, headH);
    for (std::size_t c = 0; c < m_columns.size(); ++c) {
        if (!ImGui::TableNextColumn()) continue;
        const Column& column = m_columns[c];
        const int number = static_cast<int>(c) + 1;
        bool focused = false;
        if (m_sortable && column.sortable) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const ImRect cell = ImGui::TableGetCellBgRect(table, static_cast<int>(c));
            // The last header goes on over the scrollbar, to the table's edge.
            const bool last = c + 1 == m_columns.size() && cell.Max.x >= table->WorkRect.Max.x - 1.0f;
            const float right = last ? std::max(cell.Max.x, table->OuterRect.Max.x) : cell.Max.x;
            ImRect clip{cell.Min.x, cell.Min.y, right, cell.Min.y + headH};
            clip.ClipWithFull(table->HostClipRect); // not the column's, which ends before the scrollbar
            ImGui::PushClipRect(clip.Min, clip.Max, false);
            ImGui::PushID(number);
            ImGui::SetCursorScreenPos({cell.Min.x, p.y});
            if (ImGui::InvisibleButton("##sort", {std::max(1.0f, right - cell.Min.x), headH},
                                       ImGuiButtonFlags_EnableNav))
                input.header = number;
            const bool pressed = ImGui::IsItemActive();
            focused = chrome.focused && showsFocus(ImGui::GetItemID());
            if (pressed || focused || ImGui::IsItemHovered()) {
                const Color color = focused ? *chrome.focused : pressed ? chrome.headerPressed : chrome.headerHovered;
                ImDrawFlags corners = ImDrawFlags_RoundNone;
                if (c == 0) corners |= ImDrawFlags_RoundTopLeft;
                if (last) corners |= ImDrawFlags_RoundTopRight;
                ImGui::GetWindowDrawList()->AddRectFilled(cell.Min, {right, cell.Min.y + headH},
                                                          ImGui::ColorConvertFloat4ToU32(color.vec4()), rounding,
                                                          corners);
            }
            ImGui::PopClipRect();
            ImGui::SetCursorScreenPos(p);
            ImGui::PopID();
        }
        std::optional<bool> descending;
        if (m_sortedColumn == number) descending = m_sortedDescending;
        table::tableLook().headerCell(column.title, headH,
                                      {.align = column.align, .descending = descending, .focused = focused});
    }
}

void Table::renderRows(Frame& frame, const Rows& rows, int columnsIndex, float rowH, const table::TableChrome& chrome,
                       Input& input) {
    const luaui::Node& n = frame.node();
    lua::State* state = n.state();
    // The delegates of the columns with a `cell`: the rows resolved once, then asked for one by one.
    const bool elements = std::ranges::any_of(m_columns, &Column::cell) && delegates::count(n, cacheSize).has_value();
    const std::vector<std::size_t> heldBefore = std::exchange(m_held, {});
    m_editing = false;
    ImGuiID focused = 0;  // the row with the keyboard focus
    bool shrank = false;  // a cell's handler removed rows: the places of those gone stay empty until the next frame
    // Only the rows in view are submitted (and their cells read): every row is rowH tall, so the clipper measures the
    // first and skips the others' space.
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(rows.count));
    for (const std::size_t i : heldBefore)
        if (const auto at = placeOf(i, rows.count)) clipper.IncludeItemByIndex(static_cast<int>(*at));
    while (clipper.Step()) {
        for (int at = clipper.DisplayStart; at < clipper.DisplayEnd; ++at) {
            const std::size_t i = rowAt(static_cast<std::size_t>(at));
            const int number = static_cast<int>(i) + 1;
            const cull::Watch before = cull::watch();
            const int top = lua::gettop(state);
            pushRow(state, rows, i);
            const int row = top + 1;
            const bool isRow = lua::istable(state, row);
            if (!isRow) {
                if (i >= countNow(state, rows))
                    shrank = true;
                else
                    reportFormatted(m_message, "Table: rows[{}] is not a list of cells", number);
            }
            int cells = 0; // the stack index of the row's built cells; 0: none
            if (elements && isRow && delegates::pushRange(n, i + 1, i + 1) &&
                lua::rawgeti(state, -1, 1) == lua::Type::Table)
                cells = lua::gettop(state);
            // A click is handled after the table (handle()): this frame shows the selection it started with.
            const bool selected = m_selection == Selection::Multiple ? std::ranges::binary_search(m_selected, number)
                                  : m_selection == Selection::Single ? m_currentRow == number
                                                                     : false;
            ImGui::TableNextRow(0, rowH);
            std::optional<Color> textColor = selected ? std::optional<Color>{chrome.selectedText} : std::nullopt;
            for (std::size_t c = 0; c < m_columns.size(); ++c) {
                ImGui::TableNextColumn();
                if (c == 0) {
                    ImGui::PushID(number);
                    const ImVec2 p = ImGui::GetCursorScreenPos();
                    // Not a menu's row: a click doesn't close the Dialog the table is in.
                    ImGuiSelectableFlags flags = ImGuiSelectableFlags_SpanAllColumns |
                                                 ImGuiSelectableFlags_AllowOverlap |
                                                 ImGuiSelectableFlags_NoAutoClosePopups;
                    const bool focusShown = chrome.focused && showsFocus(ImGui::GetID("##row"));
                    if (focusShown) {
                        flags |= ImGuiSelectableFlags_Highlight; // drawn as the hovered one is
                        textColor = chrome.focusedText;
                        for (const ImGuiCol color : {ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive})
                            ImGui::PushStyleColor(color, chrome.focused->vec4());
                    }
                    if (ImGui::Selectable("##row", selected, flags, {0, rowH})) {
                        input.row = number;
                        input.at = static_cast<std::size_t>(at);
                    }
                    if (focusShown) ImGui::PopStyleColor(3);
                    if (ImGui::IsItemFocused() && !widgets::itemDisabled()) {
                        focused = ImGui::GetItemID();
                        // As a click with them: they add rows to the selection.
                        if (m_selection == Selection::Multiple)
                            focus_keys::activateWith(ImGuiMod_Ctrl | ImGuiMod_Shift);
                    }
                    ImGui::SetCursorScreenPos(p);
                    ImGui::PopID();
                }
                if (!m_columns[c].cell)
                    renderText(state, c, row, columnsIndex, rowH, textColor);
                else if (cells != 0)
                    renderElement(frame, cells, c, rowH);
                else
                    ImGui::Dummy({0.0f, rowH}); // the cursor moved
            }
            if (cull::held(before) && m_held.size() < maxHeld) {
                m_held.push_back(i);
                m_editing = m_editing || ImGui::GetCurrentContext()->ActiveId != 0;
            }
            lua::settop(state, top);
        }
    }
    if (shrank) frame.requestFrame(); // to show the rows there are now
    constexpr ImGuiKeyChord selectAll = ImGuiMod_Ctrl | ImGuiKey_A;
    input.selectAll = m_selection == Selection::Multiple && focused != 0 && focus_keys::takeChord(selectAll, focused) &&
                      ImGui::IsKeyChordPressed(selectAll, ImGuiInputFlags_None, focused);
}

void Table::renderText(lua::State* state, std::size_t c, int row, int columnsIndex, float rowH,
                       std::optional<Color> color) {
    const int top = lua::gettop(state);
    // Drawn from the Lua string, kept on the stack until then: no std::string per cell and frame.
    std::string_view text{""}; // not a null data(): ImGui takes a null text start for none
    if (lua::istable(state, row)) {
        lua::pushvalue(state, row);
        pushValue(state, c);
        if (m_columns[c].format) {
            const int value = lua::gettop(state);
            lua::rawgeti(state, columnsIndex, static_cast<lua::Integer>(c) + 1);
            lua::getfield(state, -1, "format");
            lua::pushvalue(state, value);
            lua::pushvalue(state, row);
            if (!luaui::safeRead(state, 2, 1)) lua::pushnil(state); // reported
        }
        if (!lua::isnil(state, -1)) text = lua::pushToString(state, -1);
    }
    table::tableLook().cell(text, rowH, color, m_columns[c].align);
    lua::settop(state, top);
}

void Table::renderElement(Frame& frame, int cells, std::size_t c, float rowH) {
    lua::State* state = frame.node().state();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    bool rendered = false;
    if (lua::rawgeti(state, cells, static_cast<lua::Integer>(c) + 1) == lua::Type::Table) {
        const luaui::Node node{state, -1};
        if (shown(node)) {
            const layout::BoxScope box{layout::regionBox()}; // the cell is the element's box
            Frame::Child child{frame, node};
            if (child.isVisual()) {
                const float room = ImGui::GetContentRegionAvail().x;
                const float h = child.expectedHeight(room, rowH);
                const float w = child.fillsWidth() ? room : child.expectedWidth(room);
                ImGui::SetCursorScreenPos({p.x + std::floor(std::max(0.0f, room - w) * m_columns[c].align),
                                           p.y + std::floor(std::max(0.0f, rowH - h) * 0.5f)});
            }
            rendered = child.render() && child.isVisual();
        }
    }
    if (!rendered) ImGui::Dummy({0.0f, 0.0f}); // the cursor moved
    // Every row is as tall as the others (the clipper counts on it): a taller element reaches past its row.
    ImVec2& reached = ImGui::GetCurrentWindow()->DC.CursorMaxPos;
    reached.y = std::min(reached.y, p.y + rowH);
    lua::pop(state);
}

void Table::handle(const Input& input, std::size_t count) {
    if (input.header > 0) {
        const bool moved = input.header != m_sortColumn;
        const bool descending = !moved && !m_sortDescending;
        const bool turned = descending != m_sortDescending;
        m_sortColumn = input.header;
        m_sortDescending = descending;
        if (moved) notify("sortColumn");
        if (turned) notify("sortDescending");
    }
    if (input.selectAll) {
        std::vector<int> all(count);
        std::iota(all.begin(), all.end(), 1);
        if (all != m_selected) {
            m_selected = std::move(all);
            notify("selectedRows");
        }
    }
    // Not a row that a cell's handler removed on the same frame.
    if (input.row > 0 && static_cast<std::size_t>(input.row) <= count) {
        if (m_selection == Selection::Multiple) select(input.row, input.at, count);
        if (m_selection != Selection::None) {
            m_currentRow = input.row;
            notify("currentRow");
        }
        emit("onRowClicked", input.row);
    }
}

void Table::select(int row, std::size_t at, std::size_t count) {
    const ImGuiIO& io = ImGui::GetIO();
    const auto anchor = m_anchor > 0 ? placeOf(static_cast<std::size_t>(m_anchor) - 1, count) : std::nullopt;
    std::vector<int> next;
    if (io.KeyShift && anchor) {
        // The rows between, as they are shown; with Ctrl, added to the ones selected.
        if (io.KeyCtrl) next = m_selected;
        for (std::size_t i = std::min(at, *anchor); i <= std::max(at, *anchor); ++i)
            if (rowAt(i) < count) next.push_back(static_cast<int>(rowAt(i)) + 1); // not one just removed
    } else {
        // A finger has no Ctrl: its taps add and remove rows.
        if (io.KeyCtrl || io.MouseSource == ImGuiMouseSource_TouchScreen) {
            next = m_selected;
            if (std::erase(next, row) == 0) next.push_back(row);
        } else {
            next.push_back(row);
        }
        m_anchor = row;
    }
    std::ranges::sort(next);
    next.erase(std::ranges::unique(next).begin(), next.end());
    if (next == m_selected) return;
    m_selected = std::move(next);
    notify("selectedRows");
}

std::vector<std::string> Table::columns() const {
    std::vector<std::string> titles;
    titles.reserve(m_columns.size());
    for (const Column& column : m_columns)
        titles.push_back(column.title);
    return titles;
}
double Table::rowHeight() const { return m_rowHeight; }
void Table::setRowHeight(double height) {
    // The sync calls the setter only on a changed value, but NaN never equals itself: report it once.
    const bool same = height == m_rowHeight || (std::isnan(height) && std::isnan(m_rowHeight));
    m_rowHeight = height;
    if (!same && rowHeightToUse(height) != height)
        luaui::reportError(std::format("Table.rowHeight: {} dp is not a number >= {}, {} is used", height, minRowHeight,
                                       rowHeightToUse(height)));
}
bool Table::border() const { return m_border; }
void Table::setBorder(bool border) { m_border = border; }
int Table::currentRow() const { return m_currentRow; }
void Table::setCurrentRow(int row) { m_currentRow = row; }
Table::Selection Table::selection() const { return m_selection; }
void Table::setSelection(Selection selection) { m_selection = selection; }
const std::vector<int>& Table::selectedRows() const { return m_selected; }
void Table::setSelectedRows(std::vector<int> rows) {
    std::ranges::sort(rows);
    rows.erase(std::ranges::unique(rows).begin(), rows.end());
    m_selected = std::move(rows);
}
bool Table::sortable() const { return m_sortable; }
void Table::setSortable(bool sortable) { m_sortable = sortable; }
int Table::sortColumn() const { return m_sortColumn; }
void Table::setSortColumn(int column) { m_sortColumn = column; }
bool Table::sortDescending() const { return m_sortDescending; }
void Table::setSortDescending(bool descending) { m_sortDescending = descending; }
bool Table::resizable() const { return m_resizable; }
void Table::setResizable(bool resizable) { m_resizable = resizable; }

} // namespace imlui
