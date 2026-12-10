// Fluent segmented control: a group of Fluent UI React v9 ToggleButtons (secondary, medium) joined edge to edge, for
// Skin::segmented. Fluent 2 has no segmented control; v9's TabList is navigation (and TabBar's look), so a choice of
// one value in a form draws as the toggle buttons a v9 app would group for it.
//
// One neutralStroke1 border around the group (the control radius on its outer corners) and a 1dp neutralStroke1
// divider between segments; each segment is a secondary button (neutralBackground1, the Hover and Pressed fills,
// faded over durationFaster), the selected one a checked ToggleButton (neutralBackground1Selected). A checked
// ToggleButton's fill alone hardly shows in a row of them (in dark, grey 22 next to grey 16), so the selection is
// marked the way v9's TabList marks its selected tab: the label in body1Strong (Semibold) and neutralForeground1 (the
// others body1, Regular, in neutralForeground2) and a 3dp compoundBrandStroke indicator along the segment's bottom,
// 12dp in from its sides (at most a quarter of its width), sliding to the new segment over durationSlow along
// curveDecelerateMax. `icons` show on every segment, 6dp from the label (as a button's). Disabled:
// neutralBackgroundDisabled, neutralStrokeDisabled, neutralForegroundDisabled (the indicator too). Keyboard focus: the
// focus rectangle around the segment.
//
// Height: controlHeight. Width: equal segments, each paddingX + icon + spacing + the widest label + paddingX (room for
// an icon whether or not one shows, like md's); `width` resolves like layout::itemWidth. Same IDs, return value and
// trailing item as Skin::segmented.
export module imlui.skin.fluent.segmented;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.button;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::fluent {

/// A segmented control (Skin::segmented's parameters): one of `items` selected; returns whether `*current` changed.
/// Draws nothing without items.
bool segmented(const Look& look, const char* id, const std::vector<std::string>& items, int* current, float width,
               const std::vector<std::string>& icons);
/// The size segmented() takes with `items` and `width`; {0, 0} without items.
[[nodiscard]] ImVec2 segmentedSize(const Look& look, const std::vector<std::string>& items, float width);

/// What a segment is drawn with in `state`: the selected one a checked ToggleButton's fill, its label body1Strong in
/// neutralForeground1 and the indicator compoundBrandStroke (Hover, Pressed); the others a secondary button's fill and
/// their label body1 in neutralForeground2 (Hover, Pressed), no indicator.
struct SegmentColors {
    ControlColors box; ///< the fill, and the label's color in `text`
    TextStyle style;
    Color indicator; ///< transparent on an unselected segment
};
[[nodiscard]] SegmentColors segmentColors(const Look& look, State state, bool selected);
/// The selection indicator's thickness and its inset from the segment's sides, dp (TabList's).
inline constexpr float segmentIndicatorThickness = 3.0f;
inline constexpr float segmentIndicatorInset = 12.0f;

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

std::string_view iconAt(const std::vector<std::string>& icons, std::size_t i) {
    return i < icons.size() ? std::string_view{icons[i]} : std::string_view{};
}

/// The height, and the width (`width` resolved): equal segments as wide as the widest label with room for an icon
/// (the size function doesn't get the icons, so every segment keeps the room, like md's).
ImVec2 segmentedLayout(const Look& look, const std::vector<std::string>& items, float width) {
    float widest = 0;
    for (const std::string& item : items)
        widest = std::max(widest, draw::measure(strongStyle, item).x);
    const float segment = widest + dp(iconSize(look)) + buttonIconSpacing(look) + 2.0f * paddingX(look);
    return {layout::itemWidth(width, segment * static_cast<float>(items.size())), controlHeight(look)};
}

} // namespace

SegmentColors segmentColors(const Look& look, State state, bool selected) {
    const Colors& c = look.colors;
    if (!selected) {
        ControlColors box = controlColors(look, Fill::Standard, state);
        switch (state) {
        case State::Rest: box.text = c.neutralForeground2; break;
        case State::Hover: box.text = c.neutralForeground2Hover; break;
        case State::Pressed: box.text = c.neutralForeground2Pressed; break;
        case State::Disabled: break;
        }
        return {box, bodyStyle, Color{0, 0, 0, 0}};
    }
    Color indicator = c.compoundBrandStroke;
    switch (state) {
    case State::Hover: indicator = c.compoundBrandStrokeHover; break;
    case State::Pressed: indicator = c.compoundBrandStrokePressed; break;
    case State::Disabled: indicator = c.neutralForegroundDisabled; break;
    case State::Rest: break;
    }
    return {toggleColors(look, Fill::Standard, state), strongStyle, indicator};
}

ImVec2 segmentedSize(const Look& look, const std::vector<std::string>& items, float width) {
    if (items.empty()) return {0.0f, 0.0f};
    return segmentedLayout(look, items, width);
}

bool segmented(const Look& look, const char* id, const std::vector<std::string>& items, int* current, float width,
               const std::vector<std::string>& icons) {
    if (items.empty()) return false;
    const ImVec2 size = segmentedLayout(look, items, width);
    const float w = size.x, h = size.y;
    const int n = static_cast<int>(items.size());
    // At least a pixel: ImGui takes a 0 size as the available width, which would stack every segment's hit box over
    // the whole row.
    const float segW = std::max(1.0f, w / static_cast<float>(n));
    const float radius = controlRadius(look);
    const float stroke = strokeWidth(look);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool changed = false;
    bool disabled = false;
    // The focused segment: its focus rect goes on after the loop, so the next segment doesn't paint over it.
    std::optional<std::pair<ImVec2, ImVec2>> ring;
    // The selected segment's indicator, its ends from the group's left edge.
    std::optional<std::pair<float, float>> indicator;
    Color indicatorColor;
    for (int i = 0; i < n; ++i) {
        const float x0 = std::round(p.x + segW * static_cast<float>(i));
        const float x1 = i == n - 1 ? p.x + w : std::round(p.x + segW * static_cast<float>(i + 1));
        const ImVec2 a{x0, p.y}, b{x1, p.y + h};
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        if (invisibleButton("##seg", {std::max(1.0f, x1 - x0), h}) && *current != i) {
            *current = i;
            changed = true;
        }
        const ItemState item = itemState();
        ImGui::PopID();
        const State state = stateOf(item);
        disabled = state == State::Disabled;
        const bool sel = *current == i;
        const SegmentColors sc = segmentColors(look, state, sel);
        const ControlColors box =
            fadedColors(item.id, state, [&](State st) { return segmentColors(look, st, sel).box; });

        // The outer corners only: the first segment's left ones, the last's right ones.
        ImDrawFlags corners = ImDrawFlags_RoundNone;
        if (i == 0) corners |= ImDrawFlags_RoundLeft;
        if (i == n - 1) corners |= ImDrawFlags_RoundRight;
        const float inset = stroke;
        const ImVec2 fa{a.x + (i == 0 ? inset : 0.0f), a.y + inset}, fb{b.x - (i == n - 1 ? inset : 0.0f), b.y - inset};
        draw::fillRoundRect(dl, fa, fb, std::max(0.0f, radius - inset), box.fill, corners);
        const auto idx = static_cast<std::size_t>(i);
        const Content c = buttonContent(look, items[idx], iconAt(icons, idx), sc.style);
        drawButtonContent(dl, c, a.x + (b.x - a.x - c.width) * 0.5f, p.y + h * 0.5f, box.text, box.text, sc.style);
        if (sel) {
            const float in = std::min(dp(segmentIndicatorInset), (x1 - x0) * 0.25f);
            indicator = std::pair{x0 - p.x + in, x1 - p.x - in};
            indicatorColor = sc.indicator;
        }
        if (i > 0 && stroke > 0)
            draw::vLine(dl, x0, p.y, p.y + h, disabled ? look.colors.neutralStrokeDisabled : look.colors.neutralStroke1,
                        stroke);
        if (item.focused) ring = std::pair{a, b};
    }
    if (stroke > 0)
        draw::strokeRoundRect(dl, p, {p.x + w, p.y + h}, radius,
                              disabled ? look.colors.neutralStrokeDisabled : look.colors.neutralStroke1, stroke);
    if (indicator && indicatorColor.a > 0) {
        // It slides like TabList's (in dp, relative to the group: no lag when the group moves, none on a zoom).
        const ImGuiID key = ImGui::GetID("##ind");
        const float scale = dpiScale();
        const float i0 = p.x + dp(imlui::motion::tween(key, indicator->first / scale, motion::durationSlow,
                                                       motion::curveDecelerateMax));
        const float i1 = p.x + dp(imlui::motion::tween(key + 1, indicator->second / scale, motion::durationSlow,
                                                       motion::curveDecelerateMax));
        const float th = std::max(1.0f, std::round(dp(segmentIndicatorThickness)));
        const float bottom = p.y + h - stroke;
        if (i1 - i0 >= 1.0f) draw::fillRoundRect(dl, {i0, bottom - th}, {i1, bottom}, th * 0.5f, indicatorColor);
    }
    if (ring) drawFocusRect(dl, ring->first, ring->second, radius, look);
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({w, h});
    return changed;
}

} // namespace imlui::fluent
