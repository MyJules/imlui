// Fluent tabs: Fluent 2's TabList (size medium, horizontal), for Skin::tabs. The two Material variants are TabList's
// two rectangular appearances:
//
//   primary   -> `transparent` (TabList's default): no fill; a hovered or pressed tab shows the pending indicator
//                (neutralStroke1Hover / Pressed) where the selected one has its active indicator.
//   secondary -> `subtle`: the same, with the subtle fills on a hovered or pressed tab (the control radius).
//
// A tab: 12dp above and below a 20dp content line (controlHeight + 12dp, 44dp; the 12dp scaled by the density), its
// content centered, the icon (iconSize, 20dp) 6dp before the label. The label in body text, the selected one Semibold
// (body1Strong); the room for each tab is measured Semibold, so selecting one doesn't move the others. Unselected,
// icon and label are neutralForeground2 (Hover, Pressed); selected, the icon compoundBrandForeground1 and the label
// neutralForeground1 (their Hover and Pressed tokens). The selected tab's indicator: a 3dp (strokeWidthThicker)
// compoundBrandStroke pill along the tab's bottom edge, 12dp in from its sides (Hover, Pressed; disabled
// neutralForegroundDisabled), sliding to the new tab. Width: the tabs share it equally, like md's; natural, each tab
// as wide as the widest tab's content plus 12dp on each side (Tab's 10dp padding and the content's 2dp). Selection,
// IDs and the return value are md's.
export module imlui.skin.fluent.tabs;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::fluent {

/// Draws a tab bar (Skin::tabs' parameters); returns true when the user picked another tab.
bool tabs(const Look& look, const char* id, const std::vector<TabInfo>& items, int* current, bool secondary,
          float width);
/// The size tabs() takes with the same arguments.
[[nodiscard]] ImVec2 tabsSize(const Look& look, const std::vector<TabInfo>& items, bool secondary, float width);

/// The selected tab's label style: Fluent's body1Strong (14dp Semibold).
inline constexpr TextStyle tabSelectedStyle = TextStyle::LabelLarge;
/// The indicator's thickness, dp (strokeWidthThicker), and how far it lies inside the tab's sides (spacingHorizontalM).
inline constexpr float tabIndicatorThickness = 3.0f;
inline constexpr float tabIndicatorInset = 12.0f;
/// Between a tab's edge and its content, dp: Tab's padding (spacingHorizontalMNudge) and the content's.
inline constexpr float tabPaddingX = 12.0f;

/// A tab's content colors: its icon and its label.
struct TabColors {
    Color icon, label;
};
[[nodiscard]] TabColors tabColors(const Look& look, State state, bool selected);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr float barExtra = 12.0f; // dp over controlHeight: 12dp above and below a 20dp line, with the control's 32dp
constexpr float iconGap = 6.0f;   // dp between the icon and the label (spacingHorizontalSNudge)

struct TabsLayout {
    float w = 0, h = 0, tabW = 0;
};

/// A tab's content in `style`: the icon, the gap, the label.
Content tabContent(const Look& look, const TabInfo& t, TextStyle style) {
    Content c = content(look, t.label, t.icon, style);
    if (c.iconPx > 0 && !t.label.empty()) {
        c.width += dp(iconGap) - c.gap;
        c.gap = dp(iconGap);
    }
    return c;
}

TabsLayout tabsLayout(const Look& look, const std::vector<TabInfo>& items, float width) {
    TabsLayout l;
    float widest = 0;
    for (const TabInfo& t : items)
        widest = std::max(widest, tabContent(look, t, tabSelectedStyle).width);
    const float n = static_cast<float>(std::max<std::size_t>(1, items.size()));
    l.w = layout::itemWidth(width, (widest + 2.0f * dp(tabPaddingX)) * n);
    l.h = controlHeight(look) + dp(barExtra * look.tokens.density);
    l.tabW = l.w / n;
    return l;
}

/// The indicator's color for its tab's state (the active one; the pending one is neutralStroke1's).
Color indicatorColor(const Look& look, State state, bool selected) {
    const Colors& c = look.colors;
    if (!selected) return state == State::Pressed ? c.neutralStroke1Pressed : c.neutralStroke1Hover;
    switch (state) {
    case State::Hover: return c.compoundBrandStrokeHover;
    case State::Pressed: return c.compoundBrandStrokePressed;
    case State::Disabled: return c.neutralForegroundDisabled;
    case State::Rest: break;
    }
    return c.compoundBrandStroke;
}

void drawTabBar(ImDrawList* dl, float x0, float x1, float bottom, Color color) {
    if (x1 - x0 < 1.0f) return;
    const float th = std::max(1.0f, std::round(dp(tabIndicatorThickness)));
    draw::fillRoundRect(dl, {x0, bottom - th}, {x1, bottom}, th * 0.5f, color);
}

} // namespace

TabColors tabColors(const Look& look, State state, bool selected) {
    const Colors& c = look.colors;
    switch (state) {
    case State::Disabled: return {c.neutralForegroundDisabled, c.neutralForegroundDisabled};
    case State::Hover:
        return selected ? TabColors{c.compoundBrandForeground1Hover, c.neutralForeground1}
                        : TabColors{c.neutralForeground2Hover, c.neutralForeground2Hover};
    case State::Pressed:
        return selected ? TabColors{c.compoundBrandForeground1Pressed, c.neutralForeground1}
                        : TabColors{c.neutralForeground2Pressed, c.neutralForeground2Pressed};
    case State::Rest: break;
    }
    return selected ? TabColors{c.compoundBrandForeground1, c.neutralForeground1}
                    : TabColors{c.neutralForeground2, c.neutralForeground2};
}

ImVec2 tabsSize(const Look& look, const std::vector<TabInfo>& items, bool, float width) {
    if (items.empty()) return {0.0f, 0.0f}; // tabs() draws nothing, as Material's
    const TabsLayout l = tabsLayout(look, items, width);
    return {l.w, l.h};
}

bool tabs(const Look& look, const char* id, const std::vector<TabInfo>& items, int* current, bool secondary,
          float width) {
    if (items.empty()) return false;
    const TabsLayout l = tabsLayout(look, items, width);
    const float radius = controlRadius(look);
    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool changed = false;
    // The selected tab's indicator ends relative to the bar's left edge, and its state; none while no tab is selected.
    std::optional<std::pair<float, float>> indicator;
    State selectedState = State::Rest;
    // The focused tab's rect: its focus rect goes on after the loop, so the next tab doesn't paint over it.
    std::optional<std::pair<ImVec2, ImVec2>> ring;
    const float inset = std::min(dp(tabIndicatorInset), l.tabW * 0.25f);
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const ImVec2 a{p.x + l.tabW * static_cast<float>(i), p.y};
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        if (invisibleButton("##tab", {l.tabW, l.h}) && *current != i) {
            *current = i;
            changed = true;
        }
        const ItemState item = itemState();
        ImGui::PopID();
        const bool sel = i == *current;
        const State state = stateOf(item);
        const ImVec2 b{a.x + l.tabW, a.y + l.h};

        if (secondary) draw::fillRoundRect(dl, a, b, radius, controlColors(look, Fill::Subtle, state).fill);
        // The pending indicator: where a hovered or pressed unselected tab's would be.
        if (!sel && (state == State::Hover || state == State::Pressed))
            drawTabBar(dl, a.x + inset, b.x - inset, b.y, indicatorColor(look, state, false));
        const TabColors colors = tabColors(look, state, sel);
        const TextStyle style = sel ? tabSelectedStyle : bodyStyle;
        const Content c = tabContent(look, items[static_cast<std::size_t>(i)], style);
        // A label wider than its tab is clipped to it rather than running into the next one.
        dl->PushClipRect(a, b, true);
        const float x = std::round(a.x + (l.tabW - c.width) * 0.5f), cy = a.y + l.h * 0.5f;
        if (c.iconPx > 0) draw::drawIcon(dl, c.icon, {x + c.iconPx * 0.5f, cy}, c.iconDp, colors.icon);
        if (!c.text.empty())
            draw::drawText(dl, style, {x + c.iconPx + c.gap, draw::textTop(style, cy)}, colors.label, c.text);
        dl->PopClipRect();
        if (item.focused) ring = std::pair{a, b};
        if (sel) {
            const float left = l.tabW * static_cast<float>(i);
            indicator = std::pair{left + inset, left + l.tabW - inset};
            selectedState = state;
        }
    }
    if (indicator) {
        // The sliding indicator, its ends relative to the bar's left edge (no lag when the bar moves) and in dp (none
        // when the zoom or the monitor changes), like md's.
        const ImGuiID key = ImGui::GetID("##ind");
        const float scale = dpiScale();
        // v9's TabList: the indicator slides over durationSlow along curveDecelerateMax.
        const float x0 = p.x + dp(imlui::motion::tween(key, indicator->first / scale, motion::durationSlow,
                                                       motion::curveDecelerateMax));
        const float x1 = p.x + dp(imlui::motion::tween(key + 1, indicator->second / scale, motion::durationSlow,
                                                       motion::curveDecelerateMax));
        drawTabBar(dl, x0, x1, p.y + l.h, indicatorColor(look, selectedState, true));
    }
    if (ring) drawFocusRect(dl, ring->first, ring->second, radius, look);
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({l.w, l.h});
    return changed;
}

} // namespace imlui::fluent
