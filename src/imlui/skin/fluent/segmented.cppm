// Fluent segmented control: a group of Fluent UI React v9 ToggleButtons (secondary, medium) joined edge to edge, for
// md::segmented. Fluent 2 has no segmented control; v9's TabList is navigation (and TabBar's look), so a choice of
// one value in a form draws as the toggle buttons a v9 app would group for it.
//
// One neutralStroke1 border around the group (the control radius on its outer corners) and a 1dp neutralStroke1
// divider between segments; each segment is a secondary button (neutralBackground1, the Hover and Pressed fills), the
// selected one a checked ToggleButton (neutralBackground1Selected; the fill fades between segments). Labels in
// body1Strong (Semibold) and neutralForeground1; `icons` show on every segment, 6dp from the label (as a button's).
// Disabled: neutralBackgroundDisabled, neutralStrokeDisabled, neutralForegroundDisabled. Keyboard focus: the focus
// rectangle around the segment.
//
// Height: controlHeight. Width: equal segments, each paddingX + icon + spacing + the widest label + paddingX (room for
// an icon whether or not one shows, like md's); `width` resolves like md::itemWidth. Same IDs, return value and
// trailing item as md::segmented.
export module imlui.skin.fluent.segmented;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.button;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.fluent_colors;
import imlui.widgets.common;

export namespace imlui::fluent {

/// A segmented control (md::segmented's parameters): one of `items` selected; returns whether `*current` changed.
/// Draws nothing without items.
bool segmented(const Look& look, const char* id, const std::vector<std::string>& items, int* current, float width,
               const std::vector<std::string>& icons);
/// The size segmented() takes with `items` and `width`; {0, 0} without items.
[[nodiscard]] ImVec2 segmentedSize(const Look& look, const std::vector<std::string>& items, float width);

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
        widest = std::max(widest, md::measure(strongStyle, item).x);
    const float segment = widest + dp(iconSize(look)) + buttonIconSpacing(look) + 2.0f * paddingX(look);
    return {md::itemWidth(width, segment * static_cast<float>(items.size())), controlHeight(look)};
}

Color mixed(Color a, Color b, float t) { return mix(a, b, std::clamp(t, 0.0f, 1.0f)); }

} // namespace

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
        const float selT = md::animate(item.id + 7, sel ? 1.0f : 0.0f, 18.0f);

        const ControlColors off = controlColors(look, Fill::Standard, state);
        const ControlColors on = toggleColors(look, Fill::Standard, state);
        // The outer corners only: the first segment's left ones, the last's right ones.
        ImDrawFlags corners = ImDrawFlags_RoundCornersNone;
        if (i == 0) corners |= ImDrawFlags_RoundCornersLeft;
        if (i == n - 1) corners |= ImDrawFlags_RoundCornersRight;
        const float inset = stroke;
        const ImVec2 fa{a.x + (i == 0 ? inset : 0.0f), a.y + inset}, fb{b.x - (i == n - 1 ? inset : 0.0f), b.y - inset};
        md::fillRoundRect(dl, fa, fb, std::max(0.0f, radius - inset), mixed(off.fill, on.fill, selT), corners);
        const auto idx = static_cast<std::size_t>(i);
        const Content c = buttonContent(look, items[idx], iconAt(icons, idx));
        drawButtonContent(dl, c, a.x + (b.x - a.x - c.width) * 0.5f, p.y + h * 0.5f, off.text, off.text);
        if (i > 0 && stroke > 0)
            md::vLine(dl, x0, p.y, p.y + h, disabled ? look.colors.neutralStrokeDisabled : look.colors.neutralStroke1,
                      stroke);
        if (item.focused) ring = std::pair{a, b};
    }
    if (stroke > 0)
        md::strokeRoundRect(dl, p, {p.x + w, p.y + h}, radius,
                            disabled ? look.colors.neutralStrokeDisabled : look.colors.neutralStroke1, stroke);
    if (ring) drawFocusRect(dl, ring->first, ring->second, radius, look);
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({w, h});
    return changed;
}

} // namespace imlui::fluent
