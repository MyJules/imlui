// Grid: children in a table with `columns` cells per row, as a typed element.
export module imlui.ui.elements.grid;

import std;

import lua;
import imgui;
import imlui.controls;
import imlui.runtime.owned_windows;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.ui.renderer;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.culling;
import imlui.ui.elements.stack_props;
import imlui.runtime.layout_box;
import imlui.runtime.layout_cache;

export namespace imlui {

/// A table-based grid: the children fill `columns` equal-width cells per row. A hidden child keeps its empty
/// cell; non-visual children take none. At most 511 columns (ImGui's limit); more are reported. Cells out of view
/// are culled by whole rows unless `cull = false`. A negative spacing is reported and taken as 0 (NaN or infinity:
/// 8).
///
/// Props:   columns = 2, spacing = 8, border = false, clip = true, padding = 0, paddingLeft, paddingTop, paddingRight,
///          paddingBottom (Padding: around the table)
/// Raw:     width (padding included), cull (default true)
class Grid final : public Element, public Padding {
public:
    static void declare(TypeBuilder<Grid>& type);

    void render(Frame& frame) override;

    [[nodiscard]] int columns() const;
    void setColumns(int columns);
    [[nodiscard]] float spacing() const; ///< dp between cells
    void setSpacing(float spacing);
    [[nodiscard]] bool border() const;
    void setBorder(bool border);
    [[nodiscard]] bool clip() const;
    void setClip(bool clip);

private:
    int m_columns = 2;
    float m_spacing = 8.0f; ///< as set; spacingToUse() is what render() uses
    bool m_border = false;
    bool m_clip = true; ///< false: ImGuiTableFlags_NoClip, the cells draw past their columns
    std::string m_message; ///< the buffer the `columns` error is formatted into (see render)
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

constexpr int gridMaxColumns = 511; // BeginTable() asserts columns < IMGUI_TABLE_MAX_COLUMNS (512)
constexpr float defaultSpacing = 8.0f;

/// The spacing render() uses for `spacing` (dp): at least 0 (ImGui's cell padding), the default for NaN or infinity.
[[nodiscard]] float spacingToUse(float spacing) {
    return std::isfinite(spacing) ? std::max(spacing, 0.0f) : defaultSpacing;
}

/// Lets the current table's first and last columns clip `pad` pixels past its left and right edges, as far as the
/// view it is in shows, like the columns between: each of those clips half the spacing past its cell, into the gap
/// (ImGui's cell spacing), but ImGui cuts the outer ones at the table's edges. What a cell there draws past its
/// rect (a focus ring, an outlined field's notch, an anti-aliased edge) would be cut where the same in a middle cell
/// isn't. Called before the first row: the columns' clip rects are made from the table's inner clip rect then
/// (TableUpdateLayout). Not for a table with borders: its outer columns are padded inside it.
void widenOuterClip(float pad) {
    ImGuiTable* table = ImGui::GetCurrentContext()->CurrentTable;
    if (!table || pad <= 0.0f) return;
    // As BeginTable makes it (the table's rect clipped to the view's), from the rect made wider.
    ImRect wide = table->WorkRect;
    wide.Min.x -= pad;
    wide.Max.x += pad;
    wide.ClipWithFull(table->HostClipRect);
    table->InnerClipRect.Min.x = wide.Min.x;
    table->InnerClipRect.Max.x = wide.Max.x;
}

} // namespace

void Grid::declare(TypeBuilder<Grid>& type) {
    type.doc("A table-based grid: the children fill the cells left to right, `columns` per row, in columns of equal "
             "width. A hidden child keeps its empty cell; non-visual children take none.\n"
             "Natural size: fills the available width (raw `width`, padding included: the cells share it less the "
             "padding).");
    type.fillsWidth(); // an unset width fills
    paddingProps(type, "0")
        .property("columns", &Grid::columns, &Grid::setColumns)
        .doc("The column count (2), 1 to 511 (ImGui's table limit): a larger value is reported and capped.")
        .property("spacing", &Grid::spacing, &Grid::setSpacing)
        .doc("The gap between cells (dp), 8 by default. A negative one is reported and 0 is used (8 for NaN or "
             "infinity).")
        .property("border", &Grid::border, &Grid::setBorder)
        .doc("Draws cell borders (`false`).")
        .property("clip", &Grid::clip, &Grid::setClip)
        .doc("Clips each cell to its column (`true`), which reaches half the spacing past the cell on each side: the "
             "first and last columns as far past the grid's sides, within the view. `false` lets what a cell draws "
             "reach past it, into the gap and the next cell (a hover that grows a card, a shadow); the view the grid "
             "is in still clips it.")
        .rawProperty<bool>("cull")
        .doc("`false` renders every cell. By default (`true`) a row of cells out of view is skipped like a stack's "
             "child: its height is kept, and the last row always renders.");
}

void Grid::render(Frame& frame) {
    if (m_columns > gridMaxColumns) {
        // On every frame while it lasts: formatted into a buffer that keeps its capacity, and passed on (a copy)
        // only when it isn't recorded already (what reportError would find, and drop).
        m_message.clear();
        std::format_to(std::back_inserter(m_message), "Grid: columns = {}, at most {} are allowed", m_columns,
                       gridMaxColumns);
        if (std::ranges::find(luaui::errors(), m_message) == luaui::errors().end()) luaui::reportError(m_message);
    }
    const int cols = std::clamp(m_columns, 1, gridMaxColumns);
    ImGuiTableFlags f = ImGuiTableFlags_SizingStretchSame;
    if (m_border) f |= ImGuiTableFlags_Borders;
    if (!m_clip) f |= ImGuiTableFlags_NoClip;
    const float pad = frame.dp(spacingToUse(m_spacing)) * 0.5f;
    // The grid's own width, padding included: the table is that less the padding, inside it.
    const Insets in = insets(frame);
    const float left = ImGui::GetCursorScreenPos().x;
    const float outerWidth = frame.resolvedWidth();
    const float width = in.any() ? std::max(1.0f, outerWidth - in.left - in.right) : outerWidth;
    const std::optional<float> bottom = paddedBottom(in); // read at the grid's top
    const ImVec2 content = beginInlinePadding(in);
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {pad, pad});
    Renderer& r = Renderer::of(frame.renderer());
    if (ImGui::BeginTable("##grid", cols, f, {width, 0.0f})) {
        windows::noteTable(); // its ImGui table: removed once it is gone
        if (m_clip && !m_border) widenOuterClip(pad);
        // Not frame.forEachChild(): that skips hidden children, and a hidden child keeps its (empty) cell here,
        // so the other cells don't move when it toggles. Non-visual children (timers, dialogs) take no cell.
        //
        // Culling, by whole rows: a row whose height on the last frames (kept in the layout cache under a key made
        // from its first cell's child) puts it out of view is made that tall (cull::reserveTableRow) and its cells
        // aren't entered, so the rows after it start where they would. A row is measured as the distance to the
        // next row's top, so the last row is never culled. A row whose cells held the active item, the nav focus,
        // an open popup or a non-visual element is pinned (cull::pin) and renders on the next frame too.
        Renderer::Culling culling{r, frame.node(), width};
        int cell = cols;        // cells taken in the current row; `cols`: the next visual child starts a row
        bool rowCulled = false; // the current row is culled: its cells are skipped
        bool rowEstimated = false;    // ... at an estimated height (never measured): its height isn't recorded
        float knownRowHeights = 0.0f; // the heights of the rows laid out so far, but estimated ones
        int knownRows = 0;
        std::uint64_t rowProvisional = 0; // Renderer::provisionals() when the current row started
        ImGuiID rowKey = 0;     // the current row's key in the layout cache
        float rowTop = 0.0f;    // its top (screen y)
        cull::Watch rowWatch;   // ImGui's state when it started (pins)
        const auto endRow = [&] {
            if (rowKey != 0 && !rowCulled && cull::held(rowWatch)) cull::pin(rowKey);
        };
        r.forEachChild(frame.node(), Renderer::Memo::Reuse, [&](const Renderer::ChildRef& child) {
            if (!culling.next(child)) {
                r.render(child);
                return;
            }
            if (cell == cols) {
                cell = 0;
                if (!culling.pins()) {
                    ImGui::TableNextRow();
                } else {
                    endRow();
                    const ImGuiID last = rowKey;
                    const float lastTop = rowTop;
                    rowTop = cull::nextTableRow();
                    if (last != 0 && !rowEstimated) {
                        // Provisional when a cell held something laid out by an unsettled size, or the row was.
                        layout::recordSize(last, {0.0f, rowTop - lastTop}, r.provisionals() != rowProvisional);
                        knownRowHeights += rowTop - lastTop;
                        ++knownRows;
                    }
                    rowKey = ImGui::GetID(reinterpret_cast<const void*>(static_cast<std::uintptr_t>(
                        culling.key(child, false)))); // not the child's own ID: GetID hashes it again
                    rowCulled = false;
                    rowEstimated = false;
                    rowProvisional = r.provisionals();
                    if (culling.cullsBelow() && !cull::pinned(rowKey)) {
                        // Its settled height (only on a frame the grid culls in view too), else, for a row below
                        // the view, its last one once the frame's converging renders are taken: nothing in view is
                        // placed after it (Renderer::skipOutOfView).
                        std::optional<ImVec2> size;
                        if (culling.culls())
                            size = layout::settledSize(rowKey);
                        else
                            layout::unsettle(rowKey); // from another width: it settles again
                        if (!size && cull::belowView(rowTop)) {
                            size = layout::lastSize(rowKey);
                            if (size && r.takeConvergeRenders(cols))
                                size.reset(); // rendered: its height settles
                            else if (size) {
                                r.noteProvisional();
                                r.requestConvergeFrame(); // the rest settle on the next frames
                            }
                        }
                        if (size && cull::outOfView(rowTop, rowTop + size->y)) {
                            cull::reserveTableRow(size->y);
                            rowCulled = true;
                        } else if (!size && knownRows > 0 && cull::belowView(rowTop) && !layout::lastSize(rowKey) &&
                                   !r.takeConvergeRenders(cols)) {
                            // Never measured (a long grid's first frame), below the view, past this frame's
                            // converging renders: the average height of the rows so far, measured on a later frame
                            // (asked for). A cell holding a non-visual element still renders (below).
                            cull::reserveTableRow(knownRowHeights / static_cast<float>(knownRows));
                            rowCulled = true;
                            rowEstimated = true;
                            r.noteProvisional();
                            r.requestConvergeFrame();
                        }
                    }
                    if (!rowCulled) rowWatch = cull::watch();
                }
            }
            ++cell;
            if (rowCulled) {
                // In a row laid out at an estimate, a cell whose subtree holds a non-visual element (a Dialog, a
                // Timer) renders anyway, in its column, so it pins what it holds (Renderer::holdsNonVisual).
                if (!rowEstimated || !culling.holdsNonVisual(child.node())) return;
                ImGui::TableSetColumnIndex(cell - 1);
            } else {
                ImGui::TableNextColumn();
            }
            layout::Box cellBox = layout::regionBox(); // the cell is the child's box
            if (bottom) cellBox.bottom = *bottom - pad; // a fill height and its cell's padding end at the bottom one
            const layout::BoxScope box{cellBox};
            r.render(child);
        });
        if (culling.pins()) endRow();
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
    endInlinePadding(in, left, content.y, content.x + width);
}

int Grid::columns() const { return m_columns; }
void Grid::setColumns(int columns) { m_columns = columns; }
float Grid::spacing() const { return m_spacing; }
void Grid::setSpacing(float spacing) {
    // The sync calls the setter only on a changed value, but NaN never equals itself: report it once.
    const bool same = spacing == m_spacing || (std::isnan(spacing) && std::isnan(m_spacing));
    m_spacing = spacing;
    if (!same && spacingToUse(spacing) != spacing)
        luaui::reportError(std::format("Grid.spacing: {} dp is not a number >= 0, {} is used",
                                       static_cast<double>(spacing), static_cast<double>(spacingToUse(spacing))));
}
bool Grid::border() const { return m_border; }
void Grid::setBorder(bool border) { m_border = border; }
bool Grid::clip() const { return m_clip; }
void Grid::setClip(bool clip) { m_clip = clip; }

} // namespace imlui
