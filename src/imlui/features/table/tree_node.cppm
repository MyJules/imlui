// TreeNode: a collapsible ImGui tree node, as a typed element.
export module imlui.features.table.tree_node;

import std;

import imgui;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.features.table.look;
import imlui.features.table.neutral;
import imlui.theme.typography;
import imlui.theme.font_scope;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.types.ui_state;

export namespace imlui {

/// An ImGui tree node whose children render inside it.
///
/// Props:   text = "" (positional), expanded = false (open when it first appears; not written back)
class TreeNode final : public Element {
public:
    static void declare(TypeBuilder<TreeNode>& type);

    void render(Frame& frame) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);
    /// Open when the node first appears; ImGui keeps the open state afterwards.
    [[nodiscard]] bool expanded() const;
    void setExpanded(bool expanded);

    /// Its open state, once it rendered (`keepUiState` over a hot reload).
    [[nodiscard]] std::optional<UiState> saveUiState() const override;
    /// Opens or closes it on its first render as it was.
    void restoreUiState(const UiState& state) override;

private:
    std::string m_text;
    bool m_expanded = false;
    std::optional<bool> m_open;        ///< open on the last render (unset: never rendered)
    std::optional<bool> m_restoreOpen; ///< the open state restoreUiState() gave, for the next render
};

} // namespace imlui

module :private;

namespace imlui {

void TreeNode::declare(TypeBuilder<TreeNode>& type) {
    type.doc("An ImGui tree node (`bodyLarge`) whose children render inside it while open (not stacked: no "
             "`spacing` / `align`). `TreeNode { \"Files\" }` sets `text`.")
        .property("text", &TreeNode::text, &TreeNode::setText)
        .doc("The label. The positional value: `TreeNode { \"Files\" }`.")
        .property("expanded", &TreeNode::expanded, &TreeNode::setExpanded)
        .doc("Open when the node first appears (`false`). ImGui keeps the open state afterwards; it isn't written "
             "back.")
        .defaultProperty("text");
}

void TreeNode::render(Frame& frame) {
    ImGuiTreeNodeFlags f = ImGuiTreeNodeFlags_SpanAvailWidth;
    if (m_expanded) f |= ImGuiTreeNodeFlags_DefaultOpen;
    const FontScope fs{TextStyle::BodyLarge};
    if (m_restoreOpen) {
        ImGui::SetNextItemOpen(*m_restoreOpen, ImGuiCond_Always);
        m_restoreOpen.reset();
    }
    const table::TableLook& look = table::tableLook();
    // As wide as the space its container gives it: ImGui's item goes on to the window's edge, over what a Row has
    // beside it.
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const float workRight = window->WorkRect.Max.x;
    window->WorkRect.Max.x = std::max(ImGui::GetCursorScreenPos().x, std::min(workRight, layout::boxRight()));
    const bool open = look.beginTree(m_text, f);
    window->WorkRect.Max.x = workRight;
    windows::noteStorage(ImGui::GetItemID()); // where ImGui keeps whether it was toggled open
    m_open = open;
    if (open) {
        frame.renderChildren();
        look.endTree();
    }
}

const std::string& TreeNode::text() const { return m_text; }
void TreeNode::setText(std::string text) { m_text = std::move(text); }
bool TreeNode::expanded() const { return m_expanded; }
void TreeNode::setExpanded(bool expanded) { m_expanded = expanded; }

std::optional<UiState> TreeNode::saveUiState() const {
    if (!m_open) return std::nullopt;
    UiState state;
    state.open = m_open;
    return state;
}

void TreeNode::restoreUiState(const UiState& state) { m_restoreOpen = state.open; }

} // namespace imlui
