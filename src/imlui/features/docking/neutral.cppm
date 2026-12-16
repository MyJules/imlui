// The docking feature's neutral look, and the look the dock areas draw with (dockLook()). The neutral look is what a
// skin with no dock look of its own and no base that has one draws with (a skin written from scratch,
// `imlui_skin(<name> ...)` without BASE): it draws only through the skin's core controls and chrome, the theme and the
// shared tokens of the theme's design, never in a design of its own, so the areas look like the skin's: each area is a
// pane of the skin's Window surface (Skin::windowChrome) with the overlay radius (`overlayRadius`) on the app's
// background (Skin::applicationBackground, else ImGui's WindowBg), the gaps just that background; a floating group has
// a floating Window's outline (or a 1px `outlineVariant` one when the skin's Windows have none). Its tabs are the
// skin's tabs' roles: a 1px `outlineVariant` divider under the tab bar, the label in Title Small, `onSurface` selected
// and `onSurfaceVariant` not, the shared `hoverFill` under a hovered tab or close button (pressed: pressedFill(), a
// stronger alpha; by default `onSurface` at 8%), the close button's cross in the label's color, the skin's own focus ring (Skin::focusRing) inside a focused tab; the
// selected tab's indicator a 2dp `primary` line under its whole width. A hovered splitter shows a `primary` pill
// (60% hovered), as thick as the tokens' `focusStrokeWidth` and 40dp long (48dp dragged).
export module imlui.features.docking.neutral;

import std;

import imgui;
import imlui.color;
import imlui.features.docking.look;
import imlui.features.looks;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::docking {

/// The neutral dock look (see above). Final: a skin that wants its own derives from DockLook, or from another skin's
/// look.
class NeutralDockLook final : public DockLook {
public:
    [[nodiscard]] DockChrome chrome() const override;
    void tab(ImDrawList* dl, const DockTab& tab) const override;
    void floatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const override;
};

/// The neutral look, one for the program.
[[nodiscard]] const NeutralDockLook& neutralDockLook();

/// The look the dock areas draw with: the active skin's (its own, else its base's: imlui.features.looks), else the
/// neutral one.
[[nodiscard]] const DockLook& dockLook();
/// The look the skin registered as `skin` draws the dock areas with (its own, a base's, else the neutral one).
[[nodiscard]] const DockLook& dockLookOf(std::string_view skin);

} // namespace imlui::docking

module :private;

namespace imlui::docking {

namespace {

/// A pixel line at least 1px thick, `v` dp.
float line(float v) { return std::max(1.0f, std::round(dp(v))); }

} // namespace

DockChrome NeutralDockLook::chrome() const {
    const Scheme& s = widgets::scheme();
    const SkinTokens tk = designTokens(theme());
    const ImVec4& windowBg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    return {.pane = skin().windowChrome().background,
            .paneRounding = dp(tk.overlayRadius),
            .background =
                skin().applicationBackground().value_or(Color{windowBg.x, windowBg.y, windowBg.z, windowBg.w}),
            .dockSpace = std::nullopt, // the app's background shows
            .divider = s.outlineVariant,
            .dividerSize = line(1),
            .indicator = s.primary,
            .indicatorSize = line(2),
            .indicatorInset = 0.0f,
            .indicatorRounding = 0.0f,
            .handle = s.primary.withAlpha(0.6f),
            .handleActive = s.primary,
            .handleSize = line(std::max(2.0f, tk.focusStrokeWidth)),
            .handleLength = dp(40),
            .handleActiveLength = dp(48)};
}

void NeutralDockLook::tab(ImDrawList* dl, const DockTab& tab) const {
    const Scheme& s = widgets::scheme();
    const SkinTokens tk = designTokens(theme());
    if (tab.pressed || tab.hovered)
        draw::fillRoundRect(dl, tab.min, tab.max, 0.0f, tab.pressed ? pressedFill(tk.hoverFill, tk.pressedAlphaScale) : tk.hoverFill);
    const Color fg = tab.selected ? s.onSurface : s.onSurfaceVariant;
    constexpr TextStyle style = TextStyle::TitleSmall;
    // Centered in its room when it fits (ImGui sized the tab for its own font), else cut with an ellipsis.
    const float room = tab.labelMax - tab.labelMin, w = draw::measure(style, tab.label).x;
    const float x = w < room ? std::round(tab.labelMin + (room - w) * 0.5f) : tab.labelMin;
    draw::drawTextFit(dl, style, {x, draw::textTop(style, (tab.min.y + tab.max.y) * 0.5f)}, room, fg, tab.label);
    if (tab.closeButton) {
        const ImVec2 c{(tab.closeMin.x + tab.closeMax.x) * 0.5f, (tab.closeMin.y + tab.closeMax.y) * 0.5f};
        const float side = tab.closeMax.x - tab.closeMin.x;
        if (tab.closeHovered || tab.closePressed)
            draw::fillCircle(dl, c, side * 0.5f + dp(2), tab.closePressed ? pressedFill(tk.hoverFill, tk.pressedAlphaScale) : tk.hoverFill);
        // A cross, not an icon: the skin's icon pack names its glyphs its own way.
        const float r = side * 0.25f, thickness = line(1.5f);
        const ImU32 col = widgets::col(fg);
        dl->AddLine({c.x - r, c.y - r}, {c.x + r, c.y + r}, col, thickness);
        dl->AddLine({c.x - r, c.y + r}, {c.x + r, c.y - r}, col, thickness);
    }
    if (tab.focused) {
        // Inside the tab: its tab bar clips what lies outside.
        const float in = dp(tk.focusStrokeWidth + tk.focusOffset);
        skin().focusRing(dl, {tab.min.x + in, tab.min.y + in}, {tab.max.x - in, tab.max.y - in}, 0.0f);
    }
}

void NeutralDockLook::floatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const {
    const Skin::WindowChrome w = skin().windowChrome();
    if (w.borderSize > 0)
        draw::strokeRoundRect(dl, a, b, radius, w.border, std::max(1.0f, std::round(w.borderSize)));
    else
        draw::strokeRoundRect(dl, a, b, radius, widgets::scheme().outlineVariant, line(1));
}

const NeutralDockLook& neutralDockLook() {
    static const NeutralDockLook look;
    return look;
}

const DockLook& dockLook() { return lookOf<DockLook>(featureName, neutralDockLook()); }

const DockLook& dockLookOf(std::string_view skin) {
    const auto* look = dynamic_cast<const DockLook*>(resolveLook(featureName, skin).look);
    return look ? *look : neutralDockLook();
}

} // namespace imlui::docking
