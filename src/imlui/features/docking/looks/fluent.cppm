// Fluent's dock look (imlui_feature_look(docking fluent)): linked into a program that has both the docking and the
// Fluent skin, or a skin built on it (BASE fluent). The areas Windows dock into and their tab bars, as Fluent 2 draws a
// pane and a TabList (Fluent UI React v9's `react-tabs`, size medium, appearance `subtle`).
//
// An area is a neutralBackground1 pane with the overlay radius (borderRadiusXLarge, 8dp: a Window's corners) on
// neutralBackground3, which a DockSpace and a floating group paint under their areas (on the app's neutralBackground2
// the white panes barely stood out in light), no stroke (Fluent's surfaces have a transparent one), the gaps between
// areas just that background; a floating group of areas has a floating Window's shadow28. Its tabs are TabList tabs: no
// fill at rest, subtleBackgroundHover / Pressed (the control radius) under a hovered or pressed one, which also shows
// the pending indicator (neutralStroke1Hover / Pressed); the label in body text, neutralForeground2 (Hover, Pressed)
// unselected and Semibold (body1Strong) neutralForeground1 selected; the selected tab's indicator a 3dp
// (strokeWidthThicker) compoundBrandStroke pill 12dp inside the tab's sides; the focus rectangle inside the tab. No
// divider under the tab bar (TabList has none). A hovered splitter shows a 3dp neutralStrokeAccessibleHover pill, a
// dragged one compoundBrandStroke. Drawn with the active FluentSkin's colors and tokens (a subclass's included), else
// with the theme's Fluent ones.
export module imlui.features.docking.looks.fluent;

import std;

import imgui;
import imlui.color;
import imlui.features.docking.look;
import imlui.features.linked;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.chrome;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.skin.fluent.tabs;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::docking {

/// Fluent 2's panes and TabList (see above).
class FluentDockLook : public DockLook {
public:
    [[nodiscard]] DockChrome chrome() const override;
    void tab(ImDrawList* dl, const DockTab& tab) const override;
    /// A floating group's shadow28, a floating Window's.
    void floatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const override;
};

/// The splitter handle's length, dp: hovered and dragged.
inline constexpr float fluentDockHandleLength = 32.0f;
inline constexpr float fluentDockHandleActiveLength = 48.0f;

} // namespace imlui::docking

export namespace imlui::docking::looks::fluent {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "docking", .skin = "fluent", .make = &make};

} // namespace imlui::docking::looks::fluent

module :private;

namespace imlui::docking {

using namespace imlui::fluent;

namespace {

/// The active skin's Fluent look: a FluentSkin's (its subclass's colors and tokens), else the theme's Fluent ones (a
/// skin built on Fluent's looks that isn't a FluentSkin).
Look activeFluentLook() {
    if (const auto* fluentSkin = dynamic_cast<const FluentSkin*>(&skin())) return fluentSkin->look();
    return {themeTokens(), themeColors()};
}

/// A pill `thickness` pixels high along the bottom of [x0, x1] at `bottom`.
void drawBar(ImDrawList* dl, float x0, float x1, float bottom, float thickness, Color color) {
    if (x1 - x0 < 1.0f) return;
    draw::fillRoundRect(dl, {x0, bottom - thickness}, {x1, bottom}, thickness * 0.5f, color);
}

} // namespace

DockChrome FluentDockLook::chrome() const {
    const Look look = activeFluentLook();
    const Colors& c = look.colors;
    const float indicator = std::max(1.0f, std::round(dp(tabIndicatorThickness)));
    const ImVec4& windowBg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    // The panes lie on neutralBackground3, a step darker than the app's neutralBackground2 (Teams' panes on its
    // canvas), in light and dark. A theme that sets the app's background (ImGui's WindowBg) keeps it under them.
    const std::optional<Color> under =
        applicationBackground(look) ? std::optional<Color>{c.neutralBackground3} : std::nullopt;
    return {.pane = c.neutralBackground1,
            .paneRounding = overlayRadius(look),
            .background = under.value_or(Color{windowBg.x, windowBg.y, windowBg.z, windowBg.w}),
            .dockSpace = under,
            .divider = Color{0, 0, 0, 0},
            .dividerSize = 0.0f,
            .indicator = c.compoundBrandStroke,
            .indicatorSize = indicator,
            .indicatorInset = dp(tabIndicatorInset),
            .indicatorRounding = indicator * 0.5f,
            .handle = c.neutralStrokeAccessibleHover,
            .handleActive = c.compoundBrandStroke,
            .handleSize = indicator,
            .handleLength = dp(fluentDockHandleLength),
            .handleActiveLength = dp(fluentDockHandleActiveLength)};
}

void FluentDockLook::tab(ImDrawList* dl, const DockTab& tab) const {
    const Look look = activeFluentLook();
    const Colors& c = look.colors;
    const State state = tab.pressed ? State::Pressed : tab.hovered ? State::Hover : State::Rest;
    const float radius = controlRadius(look);
    if (state != State::Rest)
        draw::fillRoundRect(dl, tab.min, tab.max, radius, controlColors(look, Fill::Subtle, state).fill);
    // The pending indicator: where a hovered or pressed unselected tab's would be.
    if (!tab.selected && state != State::Rest) {
        const float inset = std::min(dp(tabIndicatorInset), (tab.max.x - tab.min.x) * 0.25f);
        drawBar(dl, tab.min.x + inset, tab.max.x - inset, tab.max.y,
                std::max(1.0f, std::round(dp(tabIndicatorThickness))),
                state == State::Pressed ? c.neutralStroke1Pressed : c.neutralStroke1Hover);
    }
    const TabColors colors = tabColors(look, state, tab.selected);
    const TextStyle style = tab.selected ? tabSelectedStyle : bodyStyle;
    // Centered in its room when it fits (ImGui sized the tab for its own font), else cut with an ellipsis.
    const float room = tab.labelMax - tab.labelMin, w = draw::measure(style, tab.label).x;
    const float x = w < room ? std::round(tab.labelMin + (room - w) * 0.5f) : tab.labelMin;
    draw::drawTextFit(dl, style, {x, draw::textTop(style, (tab.min.y + tab.max.y) * 0.5f)}, room, colors.label,
                      tab.label);
    if (tab.closeButton) {
        const ImVec2 center{(tab.closeMin.x + tab.closeMax.x) * 0.5f, (tab.closeMin.y + tab.closeMax.y) * 0.5f};
        const float side = tab.closeMax.x - tab.closeMin.x;
        if (tab.closeHovered || tab.closePressed)
            draw::fillRoundRect(
                dl, {center.x - side * 0.5f - dp(2), center.y - side * 0.5f - dp(2)},
                {center.x + side * 0.5f + dp(2), center.y + side * 0.5f + dp(2)}, radius,
                controlColors(look, Fill::Subtle, tab.closePressed ? State::Pressed : State::Hover).fill);
        draw::drawIcon(dl, "dismiss", center, std::min(side / dp(1.0f), iconSize(look) - 4.0f), colors.label);
    }
    if (tab.focused) {
        // Inside the tab: its tab bar clips what lies outside.
        const float in = std::round(dp(look.tokens.focusOffset));
        drawFocusRect(dl, {tab.min.x + in, tab.min.y + in}, {tab.max.x - in, tab.max.y - in}, radius, look);
    }
}

void FluentDockLook::floatingFrame(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius) const {
    drawShadow(dl, a, b, radius, activeFluentLook().colors.shadow28);
}

} // namespace imlui::docking

namespace imlui::docking::looks::fluent {

std::unique_ptr<FeatureLook> make() { return std::make_unique<FluentDockLook>(); }

} // namespace imlui::docking::looks::fluent
