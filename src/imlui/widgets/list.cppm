// List items and collapsible section headers (expanders).
export module imlui.widgets.list;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.theme.icons;
import imlui.widgets.common;

export namespace imlui::md {

/// One- or two-line list item. Returns true when clicked.
bool listItem(const char* id, const ListItemOptions& o);
/// The size of listItem() with the same options (`o.width` resolved like itemWidth(): 0 is the natural 320dp).
[[nodiscard]] ImVec2 listItemSize(const ListItemOptions& o);

/// Collapsible section header; toggles `*open`. Returns true when clicked.
bool expander(const char* id, std::string_view title, std::string_view supporting, bool* open, float width = -1.0f);
/// The size of expander() with the same `supporting` text and `width`.
[[nodiscard]] ImVec2 expanderSize(std::string_view supporting, float width = -1.0f);

} // namespace imlui::md

module :private;

namespace imlui::md {

ImVec2 listItemSize(const ListItemOptions& o) {
    return {itemWidth(o.width, dp(320)), controlHeight(o.supporting.empty() ? 16 : 32)};
}

ImVec2 expanderSize(std::string_view supporting, float width) {
    return {itemWidth(width, dp(320)), controlHeight(supporting.empty() ? 8 : 24)};
}

bool listItem(const char* id, const ListItemOptions& o) {
    const Scheme& s = scheme();
    const bool two = !o.supporting.empty();
    const ImVec2 size = listItemSize(o);
    const float w = size.x, h = size.y;
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = navButton(id, size);
    const bool dis = itemDisabled();
    const ImGuiID iid = ImGui::GetItemID();
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool focused = focusVisible();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rnd = dp(shape().medium);
    float st = animate(iid + 3, o.selected ? 1.0f : 0.0f, 18.0f);
    if (st > 0.01f) {
        // Disabled: the disabled container, faded in with its own (12%) alpha like the enabled one (navigationItem).
        const Color sel = dis ? disabledContainer() : s.secondaryContainer;
        fillRoundRect(dl, p, {p.x + w, p.y + h}, rnd, sel.withAlpha(sel.a * st));
    }
    float layer = dis ? 0.0f : stateLayer(iid, hov, act);
    if (layer > 0) fillRoundRect(dl, p, {p.x + w, p.y + h}, rnd, s.onSurface.withAlpha(layer));

    const float cy = p.y + h * 0.5f;
    const float pad = controlPadding(16);
    float x = p.x + pad;
    Color fg = dis ? disabledContent() : (o.selected ? s.onSecondaryContainer : s.onSurface);
    Color sub = dis ? disabledContent() : s.onSurfaceVariant;
    if (hasIcon(o.leadingIcon)) {
        drawIcon(dl, o.leadingIcon, {x + dp(12), cy}, 24.0f, o.selected ? fg : sub);
        x += dp(24) + dp(16);
    }
    float right = p.x + w - pad;
    if (hasIcon(o.trailingIcon)) {
        drawIcon(dl, o.trailingIcon, {right - dp(12), cy}, 24.0f, sub);
        right -= dp(24) + dp(16);
    }
    // The headline and supporting text share what is left with the trailing text, 16dp apart; each is cut with an
    // ellipsis, and the trailing text yields first (fitRowText).
    const float textW = std::max(measure(TextStyle::BodyLarge, o.headline).x,
                                 two ? measure(TextStyle::BodyMedium, o.supporting).x : 0.0f);
    const float trailW = o.trailingText.empty() ? 0.0f : measure(TextStyle::LabelSmall, o.trailingText).x;
    const RowTextFit fit = fitRowText(right - x, textW, trailW, dp(16));
    if (fit.trailing > 0) {
        const std::string trailing = fitText(TextStyle::LabelSmall, o.trailingText, fit.trailing);
        drawTextV(dl, TextStyle::LabelSmall, right - measure(TextStyle::LabelSmall, trailing).x, cy, sub, trailing);
    }
    const float hh = measure(TextStyle::BodyLarge, "Ag").y, sh = measure(TextStyle::BodyMedium, "Ag").y;
    const float total = hh + (two ? sh : 0.0f);
    const float y = cy - total * 0.5f;
    drawTextFit(dl, TextStyle::BodyLarge, {x, y}, fit.text, fg, o.headline);
    if (two) drawTextFit(dl, TextStyle::BodyMedium, {x, y + hh}, fit.text, sub, o.supporting);
    if (focused) focusRing(dl, p, {p.x + w, p.y + h}, rnd);
    return clicked;
}

bool expander(const char* id, std::string_view title, std::string_view supporting, bool* open, float width) {
    const Scheme& s = scheme();
    const bool two = !supporting.empty();
    const ImVec2 size = expanderSize(supporting, width);
    const float w = size.x, h = size.y;
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = navButton(id, size);
    if (clicked) *open = !*open;
    const bool dis = itemDisabled();
    const ImGuiID iid = ImGui::GetItemID();
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool focused = focusVisible();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rnd = dp(shape().medium);
    float layer = dis ? 0.0f : stateLayer(iid, hov, act);
    if (layer > 0) fillRoundRect(dl, p, {p.x + w, p.y + h}, rnd, s.onSurface.withAlpha(layer));
    const float cy = p.y + h * 0.5f;
    const Color fg = dis ? disabledContent() : s.onSurface;
    const float pad = controlPadding(16);
    // The title and supporting text end 16dp before the expand icon, cut with an ellipsis.
    const float room = w - 2.0f * pad - dp(24) - dp(16);
    if (two) {
        float th = measure(TextStyle::TitleMedium, title).y, sh = measure(TextStyle::BodyMedium, supporting).y;
        float y = cy - (th + sh) * 0.5f;
        drawTextFit(dl, TextStyle::TitleMedium, {p.x + pad, y}, room, fg, title);
        drawTextFit(dl, TextStyle::BodyMedium, {p.x + pad, y + th}, room, dis ? disabledContent() : s.onSurfaceVariant,
                    supporting);
    } else {
        drawTextFit(dl, TextStyle::TitleMedium, {p.x + pad, textTop(TextStyle::TitleMedium, cy)}, room, fg, title);
    }
    drawIcon(dl, *open ? "expand_less" : "expand_more", {p.x + w - pad - dp(12), cy}, 24.0f,
             dis ? disabledContent() : s.onSurfaceVariant);
    if (focused) focusRing(dl, p, {p.x + w, p.y + h}, rnd);
    return clicked;
}

} // namespace imlui::md
