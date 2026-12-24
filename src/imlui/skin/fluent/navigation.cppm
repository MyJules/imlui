// Fluent navigation destinations: Fluent 2's NavItem (NavDrawer), for Skin::navigationItem (a drawer item),
// Skin::navigationRailItem (a compact pane's, with its label) and Skin::navigationBarItem (a bottom bar's).
//
// All are subtle items: transparent at rest, the subtle hover and press fills on their highlight (the control radius).
// Selected, NavItem keeps no fill: its label turns Semibold, its icon neutralForeground2BrandSelected, and the
// selection indicator, a 4 x 20dp compoundBrandForeground1 pill, marks it. Labels and icons are neutralForeground2
// (neutralForegroundDisabled disabled).
//
//   drawer item -> NavItem in NavDrawerBody: a 40dp item (10dp, a 20dp line, 10dp) and the body's 2dp row gap (42dp
//                  a row, scaled by the density), 260dp natural width (NavDrawer's); the highlight 10dp in from the
//                  row's left (the body's padding), 4dp from its right and 1dp from its top and bottom; inside it 10dp,
//                  the icon (iconSize, 20dp), 16dp, the body label; the indicator 6dp left of the highlight, centered
//                  on it; a badge is a brand badge at the right, 8dp inside.
//   rail item   -> controlHeight + 24dp high (56dp), `width` wide; the icon over a caption label (Semibold selected;
//                  smaller when a word is too wide: railLabel()), the indicator at the highlight's left edge.
//   bar item    -> 80dp high (the NavigationBar's height), `width` wide; the icon over a caption label, the indicator
//                  under the label; selected, icon and label in brandForeground1.
//
// The rail's heights scale with the density, the bar's don't. A bar or rail badge is an InfoBadge on the icon's
// top-right: a dot for "." or "•", else a pill with the text, in brandBackground (Fluent's brand badge) with
// neutralForegroundOnBrand text.
export module imlui.skin.fluent.navigation;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.icons;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::fluent {

/// Draws a drawer item (Skin::navigationItem's parameters); returns whether it was clicked.
bool navigationItem(const Look& look, const char* id, std::string_view iconName, std::string_view label, bool selected,
                    std::string_view badge, float width);
[[nodiscard]] ImVec2 navigationItemSize(const Look& look, float width);
/// Draws a navigation bar destination (Skin::navigationBarItem's parameters); returns whether it was clicked.
bool navigationBarItem(const Look& look, const char* id, std::string_view iconName, std::string_view label,
                       bool selected, std::string_view badge, float width);
[[nodiscard]] ImVec2 navigationBarItemSize(const Look& look, float width);
/// The NavigationBar `width` (pixels, resolved) wide: as high as its destinations (80dp).
[[nodiscard]] ImVec2 navigationBarSize(const Look& look, float width);
/// Draws a navigation rail destination (Skin::navigationRailItem's parameters); returns whether it was clicked. See
/// railLabel() for a label too wide for the destination; each line past the first makes it a line taller.
bool navigationRailItem(const Look& look, const char* id, std::string_view iconName, std::string_view label,
                        bool selected, std::string_view badge, float width);
[[nodiscard]] ImVec2 navigationRailItemSize(const Look& look, float width);
/// The size of navigationRailItem() with `label`.
[[nodiscard]] ImVec2 navigationRailItemSize(const Look& look, float width, std::string_view label);

/// A bar or rail destination's label as it is drawn, selected or not.
struct NavItemLabel {
    std::string_view whole;           ///< the label when it fits on one line, else empty
    float wholeWidth = 0.0f;          ///< in the selected style, the wider (strong) one
    std::vector<std::string> wrapped; ///< the lines when it doesn't fit
    float size = 0.0f;                ///< the text size, dp, when smaller than the style's; 0: the style's
    [[nodiscard]] std::size_t count() const { return whole.empty() ? wrapped.size() : 1; }
};
/// The label of a rail destination `width` pixels wide: on one line, else wrapped at spaces to two, the rest cut with
/// an ellipsis. A label with a word too wide for a line is drawn smaller, by whole pixels down to caption2's size
/// (labelSmall, 10dp), so that the word fits; a word too wide even then keeps the label's size and is broken across the
/// lines. All measured in the selected style, so that a destination doesn't change when it is selected.
[[nodiscard]] NavItemLabel railLabel(std::string_view label, float width);

/// A navigation item's colors in `state`: its highlight (the subtle fills; NavItem keeps none when selected), its
/// label and its icon (neutralForeground2BrandSelected when selected).
struct NavColors {
    Color fill, text, icon;
};
[[nodiscard]] NavColors navColors(const Look& look, State state, bool selected);

/// The selection indicator, dp: NavItem's 4 x 20dp pill.
inline constexpr float navIndicatorThickness = 4.0f;
inline constexpr float navIndicatorLength = 20.0f;
/// A drawer item's height, dp: NavItem's 40dp and NavDrawerBody's 2dp row gap (times the density).
inline constexpr float navDrawerItemHeight = 40.0f;
inline constexpr float navDrawerRowGap = 2.0f;
/// The drawer item's highlight from the row's left and right edges, dp (NavDrawerBody's padding).
inline constexpr float navDrawerInsetStart = 10.0f;
inline constexpr float navDrawerInsetEnd = 4.0f;

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr float drawerNatural = 260.0f; // dp: NavDrawer's default width
constexpr float itemPadStart = 10.0f;   // dp inside the highlight before the icon (NavItem's padding)
constexpr float itemPadEnd = 8.0f;      // dp inside it after the content
constexpr float drawerIconGap = 16.0f;  // dp between the icon and the label (spacingVerticalL)
constexpr float indicatorOffset = 6.0f; // dp: the indicator's left edge before the highlight's
constexpr float railExtra = 24.0f;      // dp over controlHeight
constexpr float barHeight = 80.0f;      // dp: the NavigationBar's
constexpr float labelGap = 4.0f;        // dp between a destination's icon and its label
constexpr float badgeHeight = 16.0f;    // dp
constexpr float badgeDot = 3.0f;        // dp: a dot badge's radius
constexpr TextStyle badgeStyle = TextStyle::LabelSmall;
/// A selected drawer item's label: body1Strong; a selected rail or bar label: caption1Strong.
constexpr TextStyle selectedDrawerStyle = TextStyle::LabelLarge;
constexpr TextStyle selectedCaptionStyle = TextStyle::LabelMedium;

float navIconDp(const Look& look) { return iconSize(look); }

bool isDot(std::string_view badge) { return badge == "\xE2\x80\xA2" || badge == "."; }

/// A badge's width, pixels.
float badgeWidth(std::string_view badge) {
    if (isDot(badge)) return 2.0f * dp(badgeDot);
    return std::max(dp(badgeHeight), draw::measure(badgeStyle, badge).x + dp(8));
}

/// An InfoBadge: a dot centered on `c`, or a pill `badgeHeight` high whose left edge (`leftAligned`) or right edge
/// is at c.x, vertically centered on c.y.
void drawBadge(ImDrawList* dl, ImVec2 c, std::string_view badge, bool leftAligned, bool disabled, const Look& look) {
    const Color fill = disabled ? look.colors.neutralBackgroundDisabled : look.colors.brandBackground;
    if (isDot(badge)) {
        draw::fillCircle(dl, c, dp(badgeDot), fill);
        return;
    }
    const float tw = draw::measure(badgeStyle, badge).x, bh = dp(badgeHeight), bw = badgeWidth(badge);
    const float x0 = leftAligned ? c.x : c.x - bw;
    draw::fillRoundRect(dl, {x0, c.y - bh * 0.5f}, {x0 + bw, c.y + bh * 0.5f}, bh * 0.5f, fill);
    draw::drawText(dl, badgeStyle, {x0 + (bw - tw) * 0.5f, draw::textTop(badgeStyle, c.y)},
                   disabled ? look.colors.neutralForegroundDisabled : look.colors.neutralForegroundOnBrand, badge);
}

/// The item's button, state and highlight.
struct Plate {
    bool clicked = false;
    ItemState item;
    float selected = 0; ///< animated 0..1
    NavColors colors;
    ImVec2 a, b;
};

/// The item at the cursor, `size`, its highlight `insetStart` / `insetEnd` in from its left and right and `insetY`
/// from its top and bottom.
Plate plate(const Look& look, const char* id, bool selected, ImVec2 size, float insetStart, float insetEnd,
            float insetY) {
    Plate pl;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    pl.clicked = invisibleButton(id, size);
    pl.item = itemState();
    // v9's NavItem: its background and indicator over durationFaster, linear.
    pl.selected =
        imlui::motion::tween(pl.item.id + 3, selected ? 1.0f : 0.0f, motion::durationFaster, motion::curveLinear);
    pl.colors = navColors(look, stateOf(pl.item), selected);
    pl.a = {p.x + insetStart, p.y + insetY};
    pl.b = {p.x + size.x - insetEnd, p.y + size.y - insetY};
    draw::fillRoundRect(ImGui::GetWindowDrawList(), pl.a, pl.b, controlRadius(look), pl.colors.fill);
    return pl;
}

/// The indicator centered on `c` (vertical: 4 x 20dp; horizontal: 20 x 4dp), `t` (0..1) of its length.
void drawNavIndicator(ImDrawList* dl, ImVec2 c, bool vertical, float t, bool disabled, const Look& look) {
    const float len = dp(navIndicatorLength) * t, th = std::max(1.0f, std::round(dp(navIndicatorThickness)));
    if (len < 1.0f) return;
    const ImVec2 half = vertical ? ImVec2{th * 0.5f, len * 0.5f} : ImVec2{len * 0.5f, th * 0.5f};
    draw::fillRoundRect(dl, {c.x - half.x, c.y - half.y}, {c.x + half.x, c.y + half.y}, th * 0.5f,
                        disabled ? look.colors.neutralForegroundDisabled : look.colors.compoundBrandForeground1);
}

/// A destination's label is this far from its sides, dp: 2dp inside its plate.
constexpr float labelInset = plateInsetX + 2.0f;

float labelRoom(float width) { return width - 2.0f * dp(labelInset); }

/// The label itself when it fits on one line at the current size (not copied, measured once), else draw::wrapLines()'s
/// lines, `maxLines` at most.
NavItemLabel labelLines(std::string_view label, float width, int maxLines) {
    NavItemLabel out;
    if (label.empty()) return out;
    const float room = labelRoom(width);
    // wrapLines()'s first test: a label that fits is its one line, as it is (fitText() returns it unchanged).
    if (const float w = draw::measure(selectedCaptionStyle, label).x; w <= room) {
        out.whole = label;
        out.wholeWidth = w;
        return out;
    }
    out.wrapped = draw::wrapLines(selectedCaptionStyle, label, room, maxLines, draw::LongWord::Break);
    return out;
}

/// Whether each word of `label` fits in `room` pixels at the current size.
bool wordsFit(std::string_view label, float room) {
    return std::ranges::all_of(label | std::views::split(' '), [room](const auto& word) {
        return draw::measure(selectedCaptionStyle, std::string_view{word}).x <= room;
    });
}

/// The largest size, dp, below the label's at which each word of `label` fits in `room`; 0 (the label's own) when they
/// do already or don't at the smallest. In whole pixels: glyphs are baked at those, so the text stays sharp.
float smallerLabelSize(std::string_view label, float room) {
    if (wordsFit(label, room)) return 0.0f;
    const float pixel = fontSize(selectedCaptionStyle) / fontPixels(selectedCaptionStyle); // dp
    const float smallest = fontPixels(TextStyle::LabelSmall) - 0.01f;                      // the products' rounding
    for (float px = linePixels(selectedCaptionStyle) - 1.0f; px >= smallest; px -= 1.0f) {
        const TextSizeScope sized{px * pixel};
        if (wordsFit(label, room)) return px * pixel;
    }
    return 0.0f;
}

/// A rail destination of `size` (navigationRailItemSize() without the label) with its label's `lines`: a line
/// taller for each past the first.
ImVec2 railItemSize(ImVec2 size, const NavItemLabel& lines) {
    const auto n = static_cast<float>(lines.count());
    return {size.x, size.y + std::max(0.0f, n - 1.0f) * draw::measure(selectedCaptionStyle, "Ag").y};
}

/// A rail or bar destination: the icon over the caption label (its `lines`, made for `size.x`), centered in
/// the item; the indicator at the left edge (`indicatorLeft`) or under the label.
bool destination(const Look& look, const char* id, std::string_view iconName, const NavItemLabel& lines, bool selected,
                 std::string_view badge, ImVec2 size, bool indicatorLeft, bool accentContent) {
    const Plate pl = plate(look, id, selected, size, dp(plateInsetX), dp(plateInsetX), dp(plateInsetY));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Colors& k = look.colors;
    const bool dis = pl.item.disabled;
    const bool accent = accentContent && selected && !dis;
    const Color fg = accent ? k.brandForeground1 : pl.colors.text;
    const TextStyle labelStyle = selected ? selectedCaptionStyle : captionStyle;

    const float iconPx = dp(navIconDp(look));
    const float lineH = draw::measure(labelStyle, "Ag").y;
    const float labelH = lineH * static_cast<float>(lines.count());
    const float blockH = iconPx + (lines.count() == 0 ? 0.0f : dp(labelGap) + labelH);
    const ImVec2 p = ImGui::GetItemRectMin();
    const float cx = p.x + size.x * 0.5f;
    const float top = std::round(p.y + (size.y - blockH) * 0.5f);
    const ImVec2 ic{cx, top + iconPx * 0.5f};
    draw::drawIcon(dl, iconName, ic, navIconDp(look), accent ? fg : pl.colors.icon);
    if (!badge.empty()) {
        const ImVec2 at = isDot(badge) ? ImVec2{ic.x + iconPx * 0.5f, ic.y - iconPx * 0.5f}
                                       : ImVec2{ic.x + iconPx * 0.25f, ic.y - iconPx * 0.5f};
        drawBadge(dl, at, badge, true, dis, look);
    }
    // A long label wraps (the rail's) or is cut with an ellipsis (the bar's), each line centered. Drawn
    // smaller, it is centered in the lines of the full size: the icon and the item's height stay.
    const TextSizeScope sized{lines.size};
    float y = top + iconPx + dp(labelGap) + std::round((lineH - draw::measure(labelStyle, "Ag").y) * 0.5f);
    if (!lines.whole.empty()) {
        // Measured in the style drawn (the fit was measured in the selected one).
        const float lw = selected ? lines.wholeWidth : draw::measure(labelStyle, lines.whole).x;
        draw::drawText(dl, labelStyle, {std::round(cx - lw * 0.5f), y}, fg, lines.whole);
    }
    for (const std::string& line : lines.wrapped) {
        const float lw = draw::measure(labelStyle, line).x;
        draw::drawText(dl, labelStyle, {std::round(cx - lw * 0.5f), y}, fg, line);
        y += lineH;
    }
    if (pl.selected > 0.01f) {
        const float th = std::max(1.0f, std::round(dp(navIndicatorThickness)));
        if (indicatorLeft)
            drawNavIndicator(dl, {pl.a.x + th * 0.5f, (pl.a.y + pl.b.y) * 0.5f}, true, pl.selected, dis, look);
        else
            drawNavIndicator(dl, {cx, pl.b.y - th}, false, pl.selected, dis, look);
    }
    if (pl.item.focused) drawFocusRect(dl, pl.a, pl.b, controlRadius(look), look);
    return pl.clicked;
}

} // namespace

NavItemLabel railLabel(std::string_view label, float width) {
    const float size = smallerLabelSize(label, labelRoom(width));
    const TextSizeScope sized{size};
    NavItemLabel out = labelLines(label, width, 2);
    out.size = size;
    return out;
}

NavColors navColors(const Look& look, State state, bool selected) {
    const Colors& c = look.colors;
    if (state == State::Disabled) return {Color{0, 0, 0, 0}, c.neutralForegroundDisabled, c.neutralForegroundDisabled};
    return {controlColors(look, Fill::Subtle, state).fill, c.neutralForeground2,
            selected ? c.neutralForeground2BrandSelected : c.neutralForeground2};
}

ImVec2 navigationItemSize(const Look& look, float width) {
    return {layout::itemWidth(width, dp(drawerNatural)),
            dp((navDrawerItemHeight + navDrawerRowGap) * look.tokens.density)};
}

bool navigationItem(const Look& look, const char* id, std::string_view iconName, std::string_view label, bool selected,
                    std::string_view badge, float width) {
    const ImVec2 size = navigationItemSize(look, width);
    const Plate pl = plate(look, id, selected, size, dp(navDrawerInsetStart), dp(navDrawerInsetEnd),
                           std::round(dp(navDrawerRowGap * look.tokens.density) * 0.5f));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cy = (pl.a.y + pl.b.y) * 0.5f;
    if (pl.selected > 0.01f) {
        const float th = std::max(1.0f, std::round(dp(navIndicatorThickness)));
        drawNavIndicator(dl, {pl.a.x - dp(indicatorOffset) + th * 0.5f, cy}, true, pl.selected, pl.item.disabled, look);
    }
    const float iconPx = dp(navIconDp(look));
    const float x = pl.a.x + dp(itemPadStart);
    float right = pl.b.x - dp(itemPadEnd);
    if (!badge.empty()) {
        drawBadge(dl, {isDot(badge) ? right - dp(badgeDot) : right, cy}, badge, false, pl.item.disabled, look);
        right -= badgeWidth(badge) + gap(look);
    }
    // The badge keeps its width; the label ends the gap token before it, cut with an ellipsis.
    dl->PushClipRect({x, pl.a.y}, {std::max(x, right), pl.b.y}, true);
    if (showsIcon(iconName)) draw::drawIcon(dl, iconName, {x + iconPx * 0.5f, cy}, navIconDp(look), pl.colors.icon);
    dl->PopClipRect();
    const TextStyle style = selected ? selectedDrawerStyle : bodyStyle;
    const float labelX = x + iconPx + dp(drawerIconGap);
    draw::drawTextFit(dl, style, {labelX, draw::textTop(style, cy)}, right - labelX, pl.colors.text, label);
    if (pl.item.focused) drawFocusRect(dl, pl.a, pl.b, controlRadius(look), look);
    return pl.clicked;
}

ImVec2 navigationBarItemSize(const Look&, float width) { return {std::max(1.0f, width), dp(barHeight)}; }
ImVec2 navigationBarSize(const Look&, float width) { return {std::max(0.0f, width), dp(barHeight)}; }

bool navigationBarItem(const Look& look, const char* id, std::string_view iconName, std::string_view label,
                       bool selected, std::string_view badge, float width) {
    const ImVec2 size = navigationBarItemSize(look, width);
    return destination(look, id, iconName, labelLines(label, size.x, 1), selected, badge, size, false, true);
}

ImVec2 navigationRailItemSize(const Look& look, float width) {
    return {std::max(1.0f, width), controlHeight(look) + dp(railExtra * look.tokens.density)};
}

ImVec2 navigationRailItemSize(const Look& look, float width, std::string_view label) {
    const ImVec2 size = navigationRailItemSize(look, width);
    return railItemSize(size, railLabel(label, size.x));
}

bool navigationRailItem(const Look& look, const char* id, std::string_view iconName, std::string_view label,
                        bool selected, std::string_view badge, float width) {
    // Wrapped once, for the size and the drawing.
    const ImVec2 size = navigationRailItemSize(look, width);
    const NavItemLabel lines = railLabel(label, size.x);
    return destination(look, id, iconName, lines, selected, badge, railItemSize(size, lines), true, false);
}

} // namespace imlui::fluent
