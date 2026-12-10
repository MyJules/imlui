// Fluent element chrome: the looks elements draw themselves around the controls (Skin's chrome hooks), Fluent's.
// The backgrounds at an app's root (the ApplicationWindow, a Window, a ScrollView's corners), the NavigationBar and
// NavigationRail containers, the TopAppBar, the Table, the Separator's label and the Link.
export module imlui.skin.fluent.chrome;

import std;

import imgui;
import imlui.color;
import imlui.skin.base;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.widgets.common;
import imlui.widgets.surface;
import imlui.controls;

export namespace imlui::fluent {

/// Fluent's solid background, unless the theme overrides ImGui's WindowBg (`imgui = { WindowBg = ... }`).
[[nodiscard]] std::optional<Color> applicationBackground(const Look& look);
/// A Window: neutralBackground1 (a surface over the app's neutralBackground2), title bars (and a dock area's tab bar)
/// of the app's background, no visible border (Fluent's surfaces have a transparent stroke): a floating window has
/// windowShadow() instead.
[[nodiscard]] Skin::WindowChrome windowChrome(const Look& look);
/// A floating Window's `shadow28` (between a menu's shadow16 and a dialog's shadow64), with the window radius
/// (overlayRadius, ImGui's WindowRounding under Fluent).
void windowShadow(const Look& look);
/// The overlay radius.
[[nodiscard]] float scrollViewRounding(const Look& look);

// -- (C1) navigation containers
/// The NavigationBar's container: neutralBackground1 over the window's neutralBackground2.
[[nodiscard]] Color navigationBarColor(const Look& look);
/// The NavigationRail's container: the window's background, neutralBackground2.
[[nodiscard]] Color navigationRailColor(const Look& look);

// -- (C2) bars, tables, separators, links

/// WinUI's title/command bar: a 48dp top row (Small, Center); Medium and Large put the title below it in a
/// bar of 104dp and 128dp. The current surface's color, the title in the primary text color.
[[nodiscard]] Skin::TopAppBarChrome topAppBarChrome(const Look& look, TopAppBarVariant variant);
/// Fluent 2's Table / DataGrid (size medium): neutralStroke2 rules, the selected row in subtleBackgroundSelected with
/// primary text, 8dp cell padding (spacingHorizontalS), a 32dp header (its cells' minHeight; controlHeight) and 44dp
/// rows (TableCell's medium height; controlHeight + 12dp) unless the Table sets `rowHeight`.
[[nodiscard]] Skin::TableChrome tableChrome(const Look& look);
/// A table cell's horizontal padding, dp (spacingHorizontalS), and a row's height over controlHeight (44dp in all).
inline constexpr float tableCellPadding = 8.0f;
inline constexpr float tableRowExtra = 12.0f;
/// The secondary text color.
[[nodiscard]] Color separatorTextColor(const Look& look);
/// Fluent 2's Link: brandForegroundLink.
[[nodiscard]] std::optional<Color> linkColor(const Look& look);
/// A broken Image's placeholder: the standard control fill with its stroke, a broken-image icon (at most iconSize) in
/// the secondary text color.
void brokenImage(const Look& look, ImVec2 a, ImVec2 b, float radius);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

std::optional<Color> applicationBackground(const Look& look) {
    for (const auto& entry : theme().imguiColors)
        if (entry.first == ImGuiCol_WindowBg) return std::nullopt;
    return look.colors.neutralBackground2;
}

Skin::WindowChrome windowChrome(const Look& look) {
    const Colors& c = look.colors;
    return {.background = c.neutralBackground1,
            .titleBar = c.neutralBackground2,
            .titleBarActive = c.neutralBackground2,
            .border = c.transparentStroke,
            .borderSize = 0.0f};
}

void windowShadow(const Look& look) { drawWindowShadow(look.colors.shadow28, overlayRadius(look)); }

float scrollViewRounding(const Look& look) { return overlayRadius(look); }

// -- (C1) navigation containers
Color navigationBarColor(const Look& look) { return look.colors.neutralBackground1; }
Color navigationRailColor(const Look& look) { return look.colors.neutralBackground2; }

// -- (C2) bars, tables, separators, links

Skin::TopAppBarChrome topAppBarChrome(const Look& look, TopAppBarVariant variant) {
    const float row = dp(48);
    return {.rowHeight = row,
            .height = variant == TopAppBarVariant::Medium  ? dp(104)
                      : variant == TopAppBarVariant::Large ? dp(128)
                                                           : row,
            .background = widgets::surfaceColor(),
            .scrolledBackground = widgets::surfaceColor(), // Fluent's bar stays as it is
            .title = look.colors.neutralForeground1};
}

Skin::TableChrome tableChrome(const Look& look) {
    const Colors& c = look.colors;
    return {.border = c.neutralStroke2,
            .header = c.subtleBackgroundSelected,
            .selectedText = c.neutralForeground1,
            .cellPaddingX = dp(tableCellPadding),
            .headerHeight = controlHeight(look),
            .headerHovered = c.subtleBackgroundHover,
            .headerPressed = c.subtleBackgroundPressed,
            .rowHeight = controlHeight(look) + dp(tableRowExtra * look.tokens.density)};
}

Color separatorTextColor(const Look& look) { return look.colors.neutralForeground2; }
std::optional<Color> linkColor(const Look& look) { return look.colors.brandForegroundLink; }

void brokenImage(const Look& look, ImVec2 a, ImVec2 b, float radius) {
    const Colors& c = look.colors;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    drawControl(dl, a, b, radius, {c.neutralBackground1, c.neutralStroke1, c.neutralStroke1, c.neutralForeground2},
                strokeWidth(look));
    const float icon = std::min(iconSize(look) + 4.0f, std::min(b.x - a.x, b.y - a.y) / dp(1.0f) * 0.6f);
    draw::drawIcon(dl, "image_off", {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f}, icon, c.neutralForeground2);
}

} // namespace imlui::fluent
