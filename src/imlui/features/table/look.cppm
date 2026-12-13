// The table feature's skin interface (docs/extending.md, "Feature looks"): what a skin implements to draw a Table its
// own way, TableLook, a FeatureLook (imlui.features.linked). The skins imlui ships have one each (looks/material.cppm,
// looks/fluent.cppm, linked when a program has both the table and that skin); a skin without one draws with its base's
// (imlui_skin(<name> BASE <base>)), else with the neutral look (imlui.features.table.neutral). Also the table's chrome
// (its rules, selection, focus, padding and heights), how a header cell is drawn, and the line of a TreeNode, which is
// in the feature too.
export module imlui.features.table.look;

import std;

import imgui;
import imlui.color;
import imlui.features.linked;

export namespace imlui::table {

/// The feature's name, what FEATURES takes and what its looks are registered under.
inline constexpr std::string_view featureName = "table";

/// How a table's header cell looks.
struct TableHeaderOptions {
    float align = 0.0f; ///< the label's place across the cell: 0 start, 0.5 center, 1 end
    /// The rows are sorted by this column, and which way (its arrow); unset: they aren't.
    std::optional<bool> descending = std::nullopt;
    bool focused = false; ///< it has the keyboard focus, in a look that shows it (TableChrome::focused)
};

/// A Table's look: what the element draws itself around the cells. Sizes are pixels (dp-scaled).
struct TableChrome {
    Color border;           ///< the rules between rows (TableBorderLight and TableBorderStrong)
    Color header;           ///< ImGuiCol_Header: the selected row's background
    Color selectedText;     ///< the selected row's text
    float cellPaddingX = 0; ///< pixels
    float headerHeight = 0; ///< pixels
    Color headerHovered;    ///< the background of a header cell that sorts, under the mouse
    Color headerPressed;    ///< ... and pressed
    float rowHeight = 0;    ///< the rows' height when the Table sets no `rowHeight`, pixels; 0: its 52dp
    float rowStep = 0;      ///< the rows' heights are whole multiples of it, pixels, rounded down (a terminal's cells)
    /// The background of the row, or of the header that sorts, with the keyboard focus; its text is then in
    /// `focusedText`. Unset: ImGui's outline around it.
    std::optional<Color> focused = std::nullopt;
    Color focusedText{};
};

/// How a skin draws a Table: its chrome, and the text of its header and body cells (inside ImGui::BeginTable, one
/// item each, as wide as the whole text: what fitting a column to its content measures), and a TreeNode.
class TableLook : public FeatureLook {
public:
    [[nodiscard]] virtual TableChrome chrome() const = 0;
    /// A header cell's text, vertically centered in `rowH`, with the sort arrow when the rows are sorted by it.
    virtual void headerCell(std::string_view text, float rowH, const TableHeaderOptions& o) const = 0;
    /// A body cell's text (`color`: the selected or the focused row's, else the look's own). `align`: the text's place
    /// across the cell (0 start, 0.5 center, 1 end).
    virtual void cell(std::string_view text, float rowH, std::optional<Color> color, float align) const = 0;
    /// A TreeNode's own line, one ImGui tree node (its ID "###tree", `flags`) at the cursor: what it shows follows
    /// when it is open (true), then endTree(). Default: ImGui's.
    virtual bool beginTree(const std::string& text, ImGuiTreeNodeFlags flags) const;
    /// After an open node's content. Default: ImGui::TreePop().
    virtual void endTree() const;
};

} // namespace imlui::table

module :private;

namespace imlui::table {

bool TableLook::beginTree(const std::string& text, ImGuiTreeNodeFlags flags) const {
    // The ID of "<text>###tree" (ImGui hashes only from the "###"), and the text formatted into ImGui's own buffer:
    // no label string built every frame, and the text may change without changing the ID.
    return ImGui::TreeNodeEx("###tree", flags, "%s", text.c_str());
}

void TableLook::endTree() const { ImGui::TreePop(); }

} // namespace imlui::table
