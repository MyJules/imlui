// The terminal's table look (imlui_feature_look(table terminal)): linked into a program that has both the table and the
// terminal skin, or a skin built on it (BASE terminal). One row of cells each: the header a bold block, the selected
// row in secondaryContainer, the row or header with the keyboard focus the accent block every control has
// (imlui.skin.terminal.tui), the sort order an arrow. Rules between the rows would take rows of their own: there are
// none. A tree is "▾ label" and "▸ label", its children two columns in.
export module imlui.features.table.looks.terminal;

import std;

import imgui;
import imlui.color;
import imlui.features.linked;
import imlui.features.table.look;
import imlui.skin.terminal.tui;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::table {

/// Tables and trees in character cells (see above).
class TerminalTableLook : public TableLook {
public:
    [[nodiscard]] TableChrome chrome() const override;
    void headerCell(std::string_view text, float rowH, const TableHeaderOptions& o) const override;
    void cell(std::string_view text, float rowH, std::optional<Color> color, float align) const override;
    bool beginTree(const std::string& text, ImGuiTreeNodeFlags flags) const override;
    void endTree() const override;
};

} // namespace imlui::table

export namespace imlui::table::looks::terminal {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "table", .skin = "terminal", .make = &make};

} // namespace imlui::table::looks::terminal

module :private;

namespace imlui::table {

namespace {

/// A cell's text on one row, in the middle of `rowH`, with `mark` after it.
void tuiCellText(std::string_view text, float rowH, Color color, TextStyle style, float align, std::string_view mark) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    // A column's edges may lie within a cell (the columns share the width): the text keeps to the whole ones.
    const float left = tui::snap(p).x;
    const float room = tui::cols(tui::count(p.x + std::max(0.0f, ImGui::GetContentRegionAvail().x) - left));
    const float markW = mark.empty() ? 0.0f : tui::cols(2), textW = tui::textWidth(text, style);
    ImGui::Dummy({textW + markW, rowH});
    const Color c = widgets::itemDisabled() ? tui::dim() : color; // of the item just submitted
    const float shown = std::min(textW, std::max(0.0f, room - markW));
    const float x = left + tui::cols(static_cast<int>(static_cast<float>(tui::count(room - shown - markW)) * align));
    const float y = tui::snap({p.x, p.y + std::floor((rowH / tui::cellH - 1.0f) * 0.5f) * tui::cellH}).y;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::putFit(dl, x, y, shown, c, text, style);
    tui::put(dl, x + shown + tui::cellW, y, c, mark, style);
}

} // namespace

TableChrome TerminalTableLook::chrome() const {
    const Scheme& s = widgets::scheme();
    return {.border = tui::none,
            .header = s.secondaryContainer,
            .selectedText = s.onSecondaryContainer,
            .cellPaddingX = tui::cellW,
            .headerHeight = tui::cellH,
            .headerHovered = s.surfaceContainerHighest,
            .headerPressed = s.secondaryContainer,
            .rowHeight = tui::cellH,
            .rowStep = tui::cellH,
            .focused = s.primary,
            .focusedText = s.onPrimary};
}

void TerminalTableLook::headerCell(std::string_view text, float rowH, const TableHeaderOptions& o) const {
    const Scheme& s = widgets::scheme();
    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, s.surfaceContainerHigh.u32());
    tuiCellText(text, rowH,
                o.focused      ? s.onPrimary
                : o.descending ? s.primary
                               : s.onSurfaceVariant,
                tui::bold, o.align,
                !o.descending   ? ""
                : *o.descending ? "↓"
                                : "↑");
}

void TerminalTableLook::cell(std::string_view text, float rowH, std::optional<Color> color, float align) const {
    tuiCellText(text, rowH, color.value_or(widgets::scheme().onSurface), tui::plain, align, {});
}

bool TerminalTableLook::beginTree(const std::string& text, ImGuiTreeNodeFlags flags) const {
    // The nodes and what they show follow one another, without the empty row between a page's controls.
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {tui::cellW, 0.0f});
    constexpr std::array hidden{ImGuiCol_Text, ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive,
                                ImGuiCol_NavCursor};
    for (const ImGuiCol c : hidden)
        ImGui::PushStyleColor(c, tui::none.vec4());
    const bool open = TableLook::beginTree(text, flags); // ImGui's item, drawn here
    ImGui::PopStyleColor(static_cast<int>(hidden.size()));

    const tui::State st = tui::itemState();
    const tui::Ink ink = tui::inkIn(st, tui::plainInk());
    const ImVec2 a = tui::snap(ImGui::GetItemRectMin());
    const float width = tui::fit(ImGui::GetItemRectMax().x - a.x);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    tui::fill(dl, a, {a.x + width, a.y + tui::cellH}, ink.bg);
    tui::put(dl, a.x, a.y, ink.mark, (flags & ImGuiTreeNodeFlags_Leaf) != 0 ? " " : open ? "▾" : "▸");
    tui::putFit(dl, a.x + tui::cols(2), a.y, width - tui::cols(2), ink.fg, text);
    if (!open) ImGui::PopStyleVar();
    return open;
}

void TerminalTableLook::endTree() const {
    TableLook::endTree();
    ImGui::PopStyleVar();
}

} // namespace imlui::table

namespace imlui::table::looks::terminal {

std::unique_ptr<FeatureLook> make() { return std::make_unique<TerminalTableLook>(); }

} // namespace imlui::table::looks::terminal
