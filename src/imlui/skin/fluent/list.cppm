// Fluent list rows and expanders: a list row (WinUI's ListViewItem; Fluent 2's ListItem leaves its look to its
// content) and Fluent 2's AccordionHeader, for Skin::listItem and Skin::expander.
//
// A list row is a subtle item: transparent at rest, a subtle fill on hover and press, inside the row
// (plateInsetX/plateInsetY from its edges, the control radius). Selected, subtleBackgroundSelected and a brand pill
// (the selection indicator) sits at the plate's left edge, 10dp long while pressed. Height: controlHeight + 8dp (40dp),
// with a supporting line controlHeight + 24dp (56dp), the extras scaled by the density. Natural width 320dp, md's
// (the ListItem element measures a row by its supporting text and width alone). The headline and the supporting line
// end the gap token before the trailing text, cut with an ellipsis; when tight the trailing text yields first
// (text::fitRowText). A trailing icon that is a button (Fluent 2's secondary action of a list item) is a subtle icon
// button, controlHeight square at most, around the icon where it is without one.
//
// An expander header is Fluent 2's AccordionHeader (size medium, its expand icon at the start, v9's default): no fill
// (transparentBackground; v9's header shows no hover), controlHeight + 12dp high (44dp, the header's minHeight; with a
// supporting line + 28dp, 60dp; the extras scaled by the density), 10dp of padding before the expand icon (a 20dp
// chevron, right while collapsed and down while expanded, in neutralForeground1), 8dp after it, the title in body text
// and neutralForeground1, a supporting line in the caption style and neutralForeground2 under it, 12dp of padding at
// the end. Natural width 320dp, md's (the header's size doesn't depend on its title). Keyboard focus shows the focus
// rectangle around the header (the control radius).
export module imlui.skin.fluent.list;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.button;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::fluent {

/// Draws a list row (Skin::listItem's parameters).
ListItemResult listItem(const Look& look, const char* id, const ListItemOptions& o);
/// The size listItem() takes with the same options.
[[nodiscard]] ImVec2 listItemSize(const Look& look, const ListItemOptions& o);

/// Draws an expander header (Skin::expander's parameters); toggles `*open` and returns true when clicked.
bool expander(const Look& look, const char* id, std::string_view title, std::string_view supporting, bool* open,
              float width);
/// The size expander() takes with the same `supporting` and `width`.
[[nodiscard]] ImVec2 expanderSize(const Look& look, std::string_view supporting, float width);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr float rowExtra = 8.0f;          // dp over controlHeight: a one-line row (40dp)
constexpr float twoLineExtra = 24.0f;     // dp over controlHeight: a row with a supporting line (56dp)
constexpr float expanderExtra = 12.0f;    // dp over controlHeight: an accordion header (44dp)
constexpr float expanderTwoExtra = 28.0f; // with a supporting line (60dp)
constexpr float headerPadStart = 10.0f;   // dp before the expand icon (spacingHorizontalMNudge)
constexpr float headerPadEnd = 12.0f;     // dp after the title (spacingHorizontalM)
constexpr float expandIconSize = 20.0f;   // dp (fontSizeBase500)
constexpr float expandIconGap = 8.0f;     // dp after it (spacingHorizontalS)
constexpr float naturalWidth = 320.0f;    // dp: a row's and a header's natural width, md's

float density(const Look& look) { return look.tokens.density; }

/// Where the two lines of a row centered on `cy` go, body1 over caption1: the texts' tops, each line as high as its
/// line height (20 and 16dp) and its text's cap height centered in it.
struct RowLines {
    float headline;
    float supporting;
};
RowLines rowLines(float cy) {
    const float head = lineAdvance(bodyStyle), sub = lineAdvance(captionStyle);
    const float top = cy - (head + sub) * 0.5f;
    return {draw::textTop(bodyStyle, top + head * 0.5f), draw::textTop(captionStyle, top + head + sub * 0.5f)};
}

struct RowLayout {
    Content lead;  ///< the leading icon
    Content trail; ///< the trailing icon
    float trailingTextW = 0;
    float w = 0, h = 0;
};

RowLayout rowLayout(const Look& look, const ListItemOptions& o) {
    RowLayout l;
    l.lead = content(look, {}, o.leadingIcon);
    l.trail = content(look, {}, o.trailingIcon);
    l.trailingTextW = o.trailingText.empty() ? 0.0f : draw::measure(captionStyle, o.trailingText).x;
    // A fixed natural width, md's: ListItem measures itself with its supporting text and width alone.
    l.w = layout::itemWidth(o.width, dp(naturalWidth));
    l.h = controlHeight(look) + dp((o.supporting.empty() ? rowExtra : twoLineExtra) * density(look));
    return l;
}

} // namespace

ImVec2 listItemSize(const Look& look, const ListItemOptions& o) {
    const RowLayout l = rowLayout(look, o);
    return {l.w, l.h};
}

ListItemResult listItem(const Look& look, const char* id, const ListItemOptions& o) {
    const RowLayout l = rowLayout(look, o);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool button = o.trailingButton && l.trail.iconPx > 0;
    // The icon button's side, and the row's end it is pressed in.
    const float side = std::min(controlHeight(look), l.h - 2.0f * dp(plateInsetY));
    const float buttonW =
        button ? std::min(dp(plateInsetX) + paddingX(look) + (l.trail.iconPx + side) * 0.5f, l.w * 0.5f) : 0.0f;
    ListItemResult res;
    if (button) ImGui::BeginGroup();
    res.clicked = invisibleButton(id, {l.w - buttonW, l.h});
    ItemState item = itemState();
    ItemState trailing;
    if (button) {
        const widgets::TrailingButton t = widgets::trailingButton({p.x + l.w - buttonW, p.y}, {buttonW, l.h});
        ImGui::EndGroup();
        res.trailingClicked = t.clicked;
        res.trailing = t.rect;
        trailing = {t.id, t.hovered, t.pressed, item.disabled, t.focused};
        item.hovered = item.hovered || t.hovered;
    }
    const State state = stateOf(item);
    const float sel = imlui::motion::animate(item.id + 3, o.selected ? 1.0f : 0.0f, 18.0f);
    const ControlColors c = rowColors(look, state, sel);
    const Colors& k = look.colors;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a{p.x + dp(plateInsetX), p.y + dp(plateInsetY)};
    const ImVec2 b{p.x + l.w - dp(plateInsetX), p.y + l.h - dp(plateInsetY)};
    const float radius = controlRadius(look);
    draw::fillRoundRect(dl, a, b, radius, c.fill);
    const float cy = p.y + l.h * 0.5f;
    if (sel > 0.01f) {
        const float len = dp(item.pressed ? indicatorPressedLength : indicatorLength) * sel;
        drawIndicator(dl, {a.x + dp(indicatorThickness) * 0.5f, cy}, len, true, item.disabled, look);
    }

    const Color secondary = item.disabled ? k.neutralForegroundDisabled : k.neutralForeground2;
    float x = a.x + paddingX(look);
    if (l.lead.iconPx > 0) {
        drawContent(dl, l.lead, x, cy, c.text);
        x += l.lead.iconPx + gap(look);
    }
    float right = b.x - paddingX(look);
    if (l.trail.iconPx > 0) {
        Color icon = secondary;
        if (button) {
            const State ts = stateOf(trailing);
            const auto colorsOf = [&](State s) { return controlColors(look, Fill::Subtle, s); };
            const ControlColors tc = fadedColors(trailing.id, ts, colorsOf);
            const ImVec2 mid{right - l.trail.iconPx * 0.5f, cy};
            const ImVec2 ta{std::round(mid.x - side * 0.5f), std::round(mid.y - side * 0.5f)};
            const ImVec2 tb{ta.x + side, ta.y + side};
            drawControl(dl, ta, tb, radius, tc, strokeWidth(look));
            if (!trailing.disabled) icon = subtleIconColor(look, ts, secondary);
            if (trailing.focused) drawFocusRect(dl, ta, tb, radius, look);
        }
        drawContent(dl, l.trail, right - l.trail.iconPx, cy, icon);
        right -= l.trail.iconPx + gap(look);
    }
    // The headline and supporting line share what is left with the trailing text, the gap token apart; each is cut
    // with an ellipsis, and the trailing text yields first (text::fitRowText).
    const float textW =
        std::max(text::rowLineWidth(bodyStyle, o.headline, o.headlineSpans),
                 o.supporting.empty() ? 0.0f : text::rowLineWidth(captionStyle, o.supporting, o.supportingSpans));
    const text::RowTextFit fit = text::fitRowText(right - x, textW, l.trailingTextW, gap(look));
    if (fit.trailing > 0) {
        const std::string end = draw::fitText(captionStyle, o.trailingText, fit.trailing);
        draw::drawText(dl, captionStyle, {right - draw::measure(captionStyle, end).x, draw::textTop(captionStyle, cy)},
                       secondary, end);
    }
    if (o.supporting.empty()) {
        text::drawRowLine(dl, bodyStyle, {x, draw::textTop(bodyStyle, cy)}, fit.text, c.text, o.headline,
                          o.headlineSpans);
    } else {
        const RowLines lines = rowLines(cy);
        text::drawRowLine(dl, bodyStyle, {x, lines.headline}, fit.text, c.text, o.headline, o.headlineSpans);
        text::drawRowLine(dl, captionStyle, {x, lines.supporting}, fit.text, secondary, o.supporting,
                          o.supportingSpans);
    }
    if (item.focused) drawFocusRect(dl, a, b, radius, look);
    return res;
}

ImVec2 expanderSize(const Look& look, std::string_view supporting, float width) {
    const float extra = supporting.empty() ? expanderExtra : expanderTwoExtra;
    return {layout::itemWidth(width, dp(naturalWidth)), controlHeight(look) + dp(extra * density(look))};
}

bool expander(const Look& look, const char* id, std::string_view title, std::string_view supporting, bool* open,
              float width) {
    const ImVec2 size = expanderSize(look, supporting, width);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = invisibleButton(id, size);
    if (clicked) *open = !*open;
    const ItemState item = itemState();
    const Colors& k = look.colors;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q{p.x + size.x, p.y + size.y};
    const float cy = p.y + size.y * 0.5f;
    const Color fg = item.disabled ? k.neutralForegroundDisabled : k.neutralForeground1;
    const Color secondary = item.disabled ? k.neutralForegroundDisabled : k.neutralForeground2;
    const float iconPx = dp(expandIconSize);
    const float ix = p.x + dp(headerPadStart);
    draw::drawIcon(dl, *open ? "chevron_down" : "chevron_right", {ix + iconPx * 0.5f, cy}, expandIconSize, fg);

    const float x = ix + iconPx + dp(expandIconGap);
    // The title and supporting line end at the end padding, cut with an ellipsis.
    const float room = q.x - dp(headerPadEnd) - x;
    if (supporting.empty()) {
        draw::drawTextFit(dl, bodyStyle, {x, draw::textTop(bodyStyle, cy)}, room, fg, title);
    } else {
        const RowLines lines = rowLines(cy);
        draw::drawTextFit(dl, bodyStyle, {x, lines.headline}, room, fg, title);
        draw::drawTextFit(dl, captionStyle, {x, lines.supporting}, room, secondary, supporting);
    }
    if (item.focused) drawFocusRect(dl, p, q, controlRadius(look), look);
    return clicked;
}

} // namespace imlui::fluent
