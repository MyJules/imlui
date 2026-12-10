// Material tabs header (primary and secondary) with a sliding indicator.
export module imlui.skin.material.tabs;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.theme.icons;
import imlui.skin.material.common;

export namespace imlui::md {

/// Material tabs header. `current` 0-based. `secondary` = secondary tabs style. Returns true when changed.
bool tabs(const char* id, const std::vector<TabInfo>& items, int* current, bool secondary = false, float width = -1.0f);
/// The size tabs() takes with the same arguments: controlHeight + 8dp high (48dp), + 24dp (64dp) for primary tabs
/// with an icon; `width` resolved like itemWidth() (natural: 90dp a tab). {0, 0} without items.
[[nodiscard]] ImVec2 tabsSize(const std::vector<TabInfo>& items, bool secondary = false, float width = -1.0f);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// Primary tabs with an icon put it above the label.
bool stackedTabs(const std::vector<TabInfo>& items, bool secondary) {
    if (secondary) return false;
    return std::ranges::any_of(items, [](const TabInfo& t) { return showsIcon(t.icon); });
}

} // namespace

ImVec2 tabsSize(const std::vector<TabInfo>& items, bool secondary, float width) {
    if (items.empty()) return {0.0f, 0.0f};
    return {layout::itemWidth(width, dp(90) * static_cast<float>(items.size())),
            controlHeight(stackedTabs(items, secondary) ? 24 : 8)};
}

bool tabs(const char* id, const std::vector<TabInfo>& items, int* current, bool secondary, float width) {
    if (items.empty()) return false;
    const Scheme& s = widgets::scheme();
    const bool stacked = stackedTabs(items, secondary);
    const ImVec2 size = tabsSize(items, secondary, width);
    const float w = size.x, h = size.y;
    const float tw = w / static_cast<float>(items.size());
    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool changed = false;
    // The indicator's ends relative to the bar's left edge, so it doesn't lag behind when the bar moves (scrolling,
    // resizing); none while no tab is selected.
    std::optional<std::pair<float, float>> indicator;
    bool indicatorDisabled = false; // the selected tab is disabled: M3's disabled content color
    // The focused tab's rect: its ring goes on after the loop, so the next tab doesn't paint over its right edge.
    std::optional<std::pair<ImVec2, ImVec2>> ring;
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const ImVec2 a{p.x + tw * static_cast<float>(i), p.y};
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        if (widgets::navButton("##tab", {tw, h}) && *current != i) {
            *current = i;
            changed = true;
        }
        const bool dis = widgets::itemDisabled();
        const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
        const ImGuiID tid = ImGui::GetItemID();
        const bool focused = widgets::focusVisible();
        ImGui::PopID();
        const bool sel = i == *current;
        Color fg =
            dis ? widgets::disabledContent() : (sel ? (secondary ? s.onSurface : s.primary) : s.onSurfaceVariant);
        if (!dis)
            drawStateLayer(dl, {a, {a.x + tw, a.y + h}, 0.0f}, sel ? s.primary : s.onSurface, {tid, hov, act, focused});
        const auto& t = items[static_cast<std::size_t>(i)];
        ImVec2 ts = draw::measure(TextStyle::TitleSmall, t.label);
        const bool ic = showsIcon(t.icon);
        float contentW = ts.x;
        // A label wider than its tab is clipped to it rather than running into the next one.
        dl->PushClipRect(a, {a.x + tw, a.y + h}, true);
        if (stacked) {
            // Material's 64dp layout, centered in the tab.
            const float dy = (h - dp(64)) * 0.5f;
            if (ic) draw::drawIcon(dl, t.icon, {a.x + tw * 0.5f, a.y + dy + dp(10) + dp(12)}, 24.0f, fg);
            draw::drawText(dl, TextStyle::TitleSmall, {a.x + (tw - ts.x) * 0.5f, a.y + dy + dp(38)}, fg, t.label);
        } else {
            const float iw = ic ? dp(24) + dp(8) : 0.0f;
            contentW = ts.x + iw;
            float x = a.x + (tw - contentW) * 0.5f;
            if (ic) draw::drawIcon(dl, t.icon, {x + dp(12), a.y + h * 0.5f}, 24.0f, fg);
            draw::drawText(dl, TextStyle::TitleSmall, {x + iw, draw::textTop(TextStyle::TitleSmall, a.y + h * 0.5f)},
                           fg, t.label);
        }
        dl->PopClipRect();
        if (focused) ring = std::pair{a, ImVec2{a.x + tw, a.y + h}};
        if (sel) {
            indicatorDisabled = dis;
            contentW = std::max(contentW, dp(24));
            const float left = tw * static_cast<float>(i);
            if (secondary)
                indicator = std::pair{left, left + tw};
            else
                indicator = std::pair{left + (tw - contentW) * 0.5f, left + (tw + contentW) * 0.5f};
        }
    }
    draw::hLine(dl, p.x, p.x + w, p.y + h - dp(1), s.surfaceVariant, dp(1));
    // Sliding indicator: its ends in dp, so a zoom or a monitor change moves it with the tabs at once instead of
    // sliding it over; they settle within a quarter pixel (pixelEpsilon, converted to dp).
    const ImGuiID k = ImGui::GetID("##ind");
    if (indicator) {
        const float scale = dpiScale(), epsilon = motion::pixelEpsilon / scale;
        const float x0 = p.x + dp(motion::animate(k, indicator->first / scale, 16.0f, epsilon));
        const float x1 = p.x + dp(motion::animate(k + 1, indicator->second / scale, 16.0f, epsilon));
        float ih = secondary ? dp(2) : dp(3);
        if (x1 > x0)
            draw::fillRoundRect(dl, {x0, p.y + h - ih}, {x1, p.y + h}, secondary ? 0.0f : dp(3),
                                indicatorDisabled ? widgets::disabledContent() : s.primary, ImDrawFlags_RoundTop);
    }
    if (ring) focusRing(dl, ring->first, ring->second, 0.0f);
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({w, h});
    return changed;
}

} // namespace imlui::md
