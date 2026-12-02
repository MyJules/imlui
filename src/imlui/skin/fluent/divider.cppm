// Fluent divider: a 1dp neutralStroke2 line across `width` (0: the available width), with md::divider's insets and
// size. Inside a menu (a popup window but a modal: a menu, a submenu, a dropdown) it is Fluent 2's MenuDivider: the
// line runs across the whole menu, its sides included, with 4dp and the menu list's 2dp gap above and below it (11dp
// with the rows' half gaps: the line 5dp from the top), and the insets don't apply.
export module imlui.skin.fluent.divider;

import std;

import imgui;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.runtime.layout_box;
import imlui.widgets.common;
import imlui.widgets.text;

export namespace imlui::fluent {

/// Draws a divider (md::divider's parameters: insets in dp, `width` 0 for the available width).
void divider(const Look& look, float insetStart, float insetEnd, float width);
/// The size of divider() `width` wide: 1dp high, like md::dividerSize (in a menu, menuDividerHeight).
[[nodiscard]] ImVec2 dividerSize(const Look& look, float width);

/// A divider's height in a menu, dp, and where its line lies from its top.
inline constexpr float menuDividerHeight = 11.0f;
inline constexpr float menuDividerLine = 5.0f;

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

/// Whether the current window is a menu's: a popup (a menu, a submenu, a dropdown), not a modal dialog.
bool inMenu() {
    const ImGuiWindow* w = ImGui::GetCurrentContext()->CurrentWindow;
    return w && (w->Flags & ImGuiWindowFlags_Popup) != 0 && (w->Flags & ImGuiWindowFlags_Modal) == 0;
}

} // namespace

ImVec2 dividerSize(const Look&, float width) {
    if (inMenu()) return {md::dividerSize(width).x, dp(menuDividerHeight)};
    return md::dividerSize(width);
}

void divider(const Look& look, float insetStart, float insetEnd, float width) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (inMenu()) {
        // Across the whole menu (its rows' highlights lie inside its sides).
        const float w = width > 0.0f ? width : layout::availableWidth();
        ImGui::Dummy({w, dp(menuDividerHeight)});
        const float x0 = ImGui::GetWindowPos().x, x1 = x0 + ImGui::GetWindowSize().x;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->PushClipRect({x0, p.y}, {x1, p.y + dp(menuDividerHeight)}, true);
        md::hLine(dl, x0, x1, p.y + dp(menuDividerLine), look.colors.neutralStroke2, std::max(1.0f, std::round(dp(1))));
        dl->PopClipRect();
        return;
    }
    const float w = width > 0.0f ? width : layout::availableWidth();
    const ImVec2 size = dividerSize(look, w);
    ImGui::Dummy(size);
    md::hLine(ImGui::GetWindowDrawList(), p.x + dp(insetStart), p.x + w - dp(insetEnd), p.y, look.colors.neutralStroke2,
              size.y);
}

} // namespace imlui::fluent
