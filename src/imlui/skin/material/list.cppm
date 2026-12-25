// List items and collapsible section headers (expanders).
export module imlui.skin.material.list;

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

/// One- or two-line list item. Its trailing icon is an icon button with `o.trailingButton`.
ListItemResult listItem(const char* id, const ListItemOptions& o);
/// The size of listItem() with the same options (`o.width` resolved like itemWidth(): 0 is the natural 320dp).
[[nodiscard]] ImVec2 listItemSize(const ListItemOptions& o);

/// Collapsible section header; toggles `*open`. Returns true when clicked.
bool expander(const char* id, std::string_view title, std::string_view supporting, bool* open, float width = -1.0f);
/// The size of expander() with the same `supporting` text and `width`.
[[nodiscard]] ImVec2 expanderSize(std::string_view supporting, float width = -1.0f);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// Material 3's line heights of a list row's text: a headline (bodyLarge, or titleMedium for an expander) on a 24dp
/// line, the supporting text (bodyMedium) on a 20dp line. ImGui's own lines are the font size (16 and 14dp), which
/// packed two lines into 30dp of a 72dp row instead of 44dp.
constexpr float headlineLine = 24.0f, supportingLine = 20.0f;

/// Where the text of a row centered on `cy` goes: the headline's and the supporting text's tops, each line's text
/// centered (its cap height) in its line, the lines stacked and centered on `cy`.
struct RowLines {
    float headline;
    float supporting;
};
RowLines rowLines(float cy, TextStyle headline, bool two) {
    const float head = dp(headlineLine), sub = two ? dp(supportingLine) : 0.0f;
    const float top = cy - (head + sub) * 0.5f;
    return {draw::textTop(headline, top + head * 0.5f), draw::textTop(TextStyle::BodyMedium, top + head + sub * 0.5f)};
}

} // namespace

ImVec2 listItemSize(const ListItemOptions& o) {
    return {layout::itemWidth(o.width, dp(320)), controlHeight(o.supporting.empty() ? 16 : 32)};
}

ImVec2 expanderSize(std::string_view supporting, float width) {
    return {layout::itemWidth(width, dp(320)), controlHeight(supporting.empty() ? 8 : 24)};
}

ListItemResult listItem(const char* id, const ListItemOptions& o) {
    const Scheme& s = widgets::scheme();
    const bool two = !o.supporting.empty();
    const ImVec2 size = listItemSize(o);
    const float w = size.x, h = size.y;
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float pad = controlPadding(16);
    // The trailing icon as a button: a 40dp circle around it, pressed in the rest of the row's end too.
    const bool button = o.trailingButton && showsIcon(o.trailingIcon);
    const float buttonW = button ? std::min(pad + dp(12) + dp(20), w * 0.5f) : 0.0f;
    ListItemResult res;
    if (button) ImGui::BeginGroup();
    res.clicked = widgets::navButton(id, {w - buttonW, h});
    const bool dis = widgets::itemDisabled();
    const ImGuiID iid = ImGui::GetItemID();
    bool hov = ImGui::IsItemHovered();
    const bool act = ImGui::IsItemActive();
    const bool focused = widgets::focusVisible();
    widgets::TrailingButton end;
    if (button) {
        end = widgets::trailingButton({p.x + w - buttonW, p.y}, {buttonW, h});
        ImGui::EndGroup();
        res.trailingClicked = end.clicked;
        res.trailing = end.rect;
        hov = hov || end.hovered;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rnd = dp(widgets::shape().medium);
    float st = motion::animate(iid + 3, o.selected ? 1.0f : 0.0f, 18.0f);
    if (st > 0.01f) {
        // Disabled: the disabled container, faded in with its own (12%) alpha like the enabled one (navigationItem).
        const Color sel = dis ? md::disabledContainer() : s.secondaryContainer;
        draw::fillRoundRect(dl, p, {p.x + w, p.y + h}, rnd, sel.withAlpha(sel.a * st));
    }
    if (!dis) drawStateLayer(dl, {p, {p.x + w, p.y + h}, rnd}, s.onSurface, {iid, hov, act, focused});

    const float cy = p.y + h * 0.5f;
    float x = p.x + pad;
    Color fg = dis ? md::disabledContent() : (o.selected ? s.onSecondaryContainer : s.onSurface);
    Color sub = dis ? md::disabledContent() : s.onSurfaceVariant;
    if (showsIcon(o.leadingIcon)) {
        draw::drawIcon(dl, o.leadingIcon, {x + dp(12), cy}, 24.0f, o.selected ? fg : sub);
        x += dp(24) + dp(16);
    }
    float right = p.x + w - pad;
    if (showsIcon(o.trailingIcon)) {
        const ImVec2 c{right - dp(12), cy};
        if (button) {
            const float r = std::min(dp(20), h * 0.5f);
            if (!dis)
                drawStateLayer(dl, {{c.x - r, c.y - r}, {c.x + r, c.y + r}, r}, sub,
                               {end.id, end.hovered, end.pressed, end.focused});
            if (end.focused) focusRing(dl, {c.x - r, c.y - r}, {c.x + r, c.y + r}, r);
        }
        draw::drawIcon(dl, o.trailingIcon, c, 24.0f, sub);
        right -= dp(24) + dp(16);
    }
    // The headline and supporting text share what is left with the trailing text, 16dp apart; each is cut with an
    // ellipsis, and the trailing text yields first (fitRowText).
    const float textW =
        std::max(text::rowLineWidth(TextStyle::BodyLarge, o.headline, o.headlineSpans),
                 two ? text::rowLineWidth(TextStyle::BodyMedium, o.supporting, o.supportingSpans) : 0.0f);
    const float trailW = o.trailingText.empty() ? 0.0f : draw::measure(TextStyle::LabelSmall, o.trailingText).x;
    const text::RowTextFit fit = text::fitRowText(right - x, textW, trailW, dp(16));
    if (fit.trailing > 0) {
        const std::string trailing = draw::fitText(TextStyle::LabelSmall, o.trailingText, fit.trailing);
        draw::drawTextV(dl, TextStyle::LabelSmall, right - draw::measure(TextStyle::LabelSmall, trailing).x, cy, sub,
                        trailing);
    }
    const RowLines lines = rowLines(cy, TextStyle::BodyLarge, two);
    text::drawRowLine(dl, TextStyle::BodyLarge, {x, lines.headline}, fit.text, fg, o.headline, o.headlineSpans);
    if (two)
        text::drawRowLine(dl, TextStyle::BodyMedium, {x, lines.supporting}, fit.text, sub, o.supporting,
                          o.supportingSpans);
    if (focused) focusRing(dl, p, {p.x + w, p.y + h}, rnd);
    return res;
}

bool expander(const char* id, std::string_view title, std::string_view supporting, bool* open, float width) {
    const Scheme& s = widgets::scheme();
    const bool two = !supporting.empty();
    const ImVec2 size = expanderSize(supporting, width);
    const float w = size.x, h = size.y;
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = widgets::navButton(id, size);
    if (clicked) *open = !*open;
    const bool dis = widgets::itemDisabled();
    const ImGuiID iid = ImGui::GetItemID();
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool focused = widgets::focusVisible();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rnd = dp(widgets::shape().medium);
    if (!dis) drawStateLayer(dl, {p, {p.x + w, p.y + h}, rnd}, s.onSurface, {iid, hov, act, focused});
    const float cy = p.y + h * 0.5f;
    const Color fg = dis ? md::disabledContent() : s.onSurface;
    const float pad = controlPadding(16);
    // The title and supporting text end 16dp before the expand icon, cut with an ellipsis.
    const float room = w - 2.0f * pad - dp(24) - dp(16);
    const RowLines lines = rowLines(cy, TextStyle::TitleMedium, two);
    draw::drawTextFit(dl, TextStyle::TitleMedium, {p.x + pad, lines.headline}, room, fg, title);
    if (two)
        draw::drawTextFit(dl, TextStyle::BodyMedium, {p.x + pad, lines.supporting}, room,
                          dis ? md::disabledContent() : s.onSurfaceVariant, supporting);
    draw::drawIcon(dl, *open ? "expand_less" : "expand_more", {p.x + w - pad - dp(12), cy}, 24.0f,
                   dis ? md::disabledContent() : s.onSurfaceVariant);
    if (focused) focusRing(dl, p, {p.x + w, p.y + h}, rnd);
    return clicked;
}

} // namespace imlui::md
