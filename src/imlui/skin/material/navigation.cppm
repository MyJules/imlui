// Navigation destinations: drawer items, navigation bar items and navigation rail items.
export module imlui.skin.material.navigation;

import std;

import imgui;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.theme.icons;
import imlui.skin.material.common;

export namespace imlui::md {

/// Navigation drawer item: a controlHeight + 16dp (56dp) pill with icon, label and optional badge text. Returns true
/// when clicked.
bool navigationItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                    std::string_view badge = {}, float width = -1.0f);
/// The size of navigationItem() with `width` (resolved like itemWidth(): 0 is the natural 280dp).
[[nodiscard]] ImVec2 navigationItemSize(float width = -1.0f);

/// Navigation bar destination, `width` x 80dp: a 24dp icon in a 64x32dp pill indicator (secondaryContainer when
/// selected) above a labelMedium label. `badge` puts a small badge on the icon. Returns true when clicked.
bool navigationBarItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                       std::string_view badge, float width);
/// The size of navigationBarItem() `width` wide.
[[nodiscard]] ImVec2 navigationBarItemSize(float width);
/// A navigation bar `width` wide (pixels, already resolved): 80dp high, its destinations' height.
[[nodiscard]] ImVec2 navigationBarSize(float width);

/// Navigation rail destination, `width` x 56dp: a 24dp icon in a 56x32dp pill indicator with the label below, centered;
/// a label too wide for the destination wraps to a second line (the item a line taller), cut with an ellipsis past it.
/// Returns true when clicked.
bool navigationRailItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                        std::string_view badge, float width);
/// The size of navigationRailItem() `width` wide, with a one-line label.
[[nodiscard]] ImVec2 navigationRailItemSize(float width);
/// The size of navigationRailItem() `width` wide with `label`.
[[nodiscard]] ImVec2 navigationRailItemSize(float width, std::string_view label);

} // namespace imlui::md

module :private;

namespace imlui::md {

ImVec2 navigationItemSize(float width) { return {layout::itemWidth(width, dp(280)), controlHeight(16)}; }

bool navigationItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                    std::string_view badge, float width) {
    const Scheme& s = widgets::scheme();
    const ImVec2 size = navigationItemSize(width);
    const float w = size.x, h = size.y;
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = widgets::navButton(id, size);
    const bool dis = widgets::itemDisabled();
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const ImGuiID iid = ImGui::GetItemID();
    const bool focused = widgets::focusVisible();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rnd = controlRounding(h);
    float t = motion::animate(iid + 3, selected ? 1.0f : 0.0f, 18.0f);
    if (t > 0.01f) {
        // Indicator grows from the center.
        float inset = (1.0f - t) * w * 0.15f;
        // Disabled: the disabled container, faded in with its own (12%) alpha like the enabled one.
        const Color ind = dis ? md::disabledContainer() : s.secondaryContainer;
        draw::fillRoundRect(dl, {p.x + inset, p.y}, {p.x + w - inset, p.y + h}, rnd, ind.withAlpha(ind.a * t));
    }
    Color fg = dis ? md::disabledContent() : (selected ? s.onSecondaryContainer : s.onSurfaceVariant);
    if (!dis)
        drawStateLayer(dl, {p, {p.x + w, p.y + h}, rnd}, selected ? s.onSecondaryContainer : s.onSurface,
                       {iid, hov, act, focused});
    float x = p.x + controlPadding(16);
    const float cy = p.y + h * 0.5f;
    if (showsIcon(iconName)) {
        draw::drawIcon(dl, iconName, {x + dp(12), cy}, 24.0f, fg);
        x += dp(24) + dp(12);
    }
    // The badge keeps its width (a count, short); the label ends 12dp before it, cut with an ellipsis.
    float right = p.x + w - controlPadding(24);
    if (!badge.empty()) {
        float bw = draw::measure(TextStyle::LabelLarge, badge).x;
        draw::drawTextV(dl, TextStyle::LabelLarge, right - bw, cy, fg, badge);
        right -= bw + dp(12);
    }
    draw::drawTextFit(dl, TextStyle::LabelLarge, {x, draw::textTop(TextStyle::LabelLarge, cy)}, right - x, fg, label);
    if (focused) focusRing(dl, p, {p.x + w, p.y + h}, rnd);
    return clicked;
}

namespace {

/// Geometry of a bar or rail destination, in dp relative to the item's top-left corner.
struct DestinationLayout {
    float height;         ///< whole item (the click target)
    float indicatorWidth; ///< the pill behind the icon; 32dp tall
    float indicatorTop;
    float labelCenter; ///< vertical center of the label's first line
    int maxLines;      ///< lines a long label wraps to
};

/// A destination's label: LabelMedium, 4dp from each side of the destination.
constexpr TextStyle labelStyle = TextStyle::LabelMedium;
constexpr float labelInset = 4.0f;

/// A destination's label in lines: the label itself when it fits on one (not copied, measured once), else
/// draw::wrapLines()'s lines, wrapped or cut.
struct DestinationLabel {
    std::string_view whole; ///< the label when it fits, else empty
    float wholeWidth = 0.0f;
    std::vector<std::string> wrapped; ///< the lines when it doesn't fit
    [[nodiscard]] float count() const { return whole.empty() ? static_cast<float>(wrapped.size()) : 1.0f; }
};

DestinationLabel labelLines(std::string_view label, float width, const DestinationLayout& l) {
    DestinationLabel out;
    if (label.empty()) return out;
    const float room = width - 2.0f * dp(labelInset);
    // wrapLines()'s first test: a label that fits is its one line, as it is (fitText() returns it unchanged).
    if (const float w = draw::measure(labelStyle, label).x; w <= room) {
        out.whole = label;
        out.wholeWidth = w;
        return out;
    }
    out.wrapped = draw::wrapLines(labelStyle, label, room, l.maxLines);
    return out;
}
float labelLineHeight() { return draw::measure(labelStyle, "Ag").y; }

/// Small M3 badge on the icon's top-right: a 6dp dot for "•", else a 16dp pill with labelSmall text. Disabled: the
/// dot in the disabled content color (the disabled container's 12% would all but hide it), the pill in the disabled
/// container with its text in the disabled content color.
void drawBadge(ImDrawList* dl, ImVec2 iconCenter, std::string_view badge, bool disabled) {
    const Scheme& s = widgets::scheme();
    if (badge == "\xE2\x80\xA2" || badge == ".") {
        draw::fillCircle(dl, {iconCenter.x + dp(9), iconCenter.y - dp(9)}, dp(3),
                         disabled ? md::disabledContent() : s.error);
        return;
    }
    const float tw = draw::measure(TextStyle::LabelSmall, badge).x;
    const float bw = std::max(dp(16), tw + dp(8)), x0 = iconCenter.x + dp(4), y0 = iconCenter.y - dp(14);
    draw::fillRoundRect(dl, {x0, y0}, {x0 + bw, y0 + dp(16)}, dp(8), disabled ? md::disabledContainer() : s.error);
    draw::drawTextV(dl, TextStyle::LabelSmall, x0 + (bw - tw) * 0.5f, y0 + dp(8),
                    disabled ? md::disabledContent() : s.onError, badge);
}

constexpr DestinationLayout barDestination{
    .height = 80, .indicatorWidth = 64, .indicatorTop = 12, .labelCenter = 56, .maxLines = 1};
constexpr DestinationLayout railDestination{
    .height = 56, .indicatorWidth = 56, .indicatorTop = 0, .labelCenter = 44, .maxLines = 2};

ImVec2 destinationSize(float width, const DestinationLayout& l) { return {std::max(1.0f, width), dp(l.height)}; }
/// With the label's `lines` (labelLines() at this width): a line taller for each past the first.
ImVec2 destinationSize(float width, const DestinationLabel& lines, const DestinationLayout& l) {
    const ImVec2 size = destinationSize(width, l);
    return {size.x, size.y + std::max(0.0f, lines.count() - 1.0f) * labelLineHeight()};
}
ImVec2 destinationSize(float width, std::string_view label, const DestinationLayout& l) {
    return destinationSize(width, labelLines(label, destinationSize(width, l).x, l), l);
}

bool destination(const char* id, std::string_view iconName, std::string_view label, bool selected,
                 std::string_view badge, float width, const DestinationLayout& l) {
    const Scheme& s = widgets::scheme();
    // Wrapped once, for the size and the drawing.
    const DestinationLabel lines = labelLines(label, destinationSize(width, l).x, l);
    const ImVec2 size = destinationSize(width, lines, l);
    const float w = size.x;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = widgets::navButton(id, size);
    const bool dis = widgets::itemDisabled();
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const ImGuiID iid = ImGui::GetItemID();
    const bool focused = widgets::focusVisible();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const float cx = p.x + w * 0.5f, iw = dp(l.indicatorWidth), ih = dp(32);
    const ImVec2 ia{cx - iw * 0.5f, p.y + dp(l.indicatorTop)}, ib{cx + iw * 0.5f, p.y + dp(l.indicatorTop) + ih};
    // The indicator grows out from its center when the destination becomes selected.
    const float t = motion::animate(iid + 3, selected ? 1.0f : 0.0f, 18.0f);
    if (t > 0.01f) {
        const float half = iw * 0.5f * (0.5f + 0.5f * t);
        const Color ind = dis ? md::disabledContainer() : s.secondaryContainer;
        draw::fillRoundRect(dl, {cx - half, ia.y}, {cx + half, ib.y}, ih * 0.5f, ind.withAlpha(ind.a * t));
    }
    // M3 puts the hover / press layer (and the ripple) on the indicator, not on the whole target.
    if (!dis)
        drawStateLayer(dl, {ia, ib, ih * 0.5f}, selected ? s.onSecondaryContainer : s.onSurface,
                       {iid, hov, act, focused});

    const ImVec2 ic{cx, (ia.y + ib.y) * 0.5f};
    const Color iconColor = dis ? md::disabledContent() : (selected ? s.onSecondaryContainer : s.onSurfaceVariant);
    draw::drawIcon(dl, iconName, ic, 24.0f, iconColor);
    if (!badge.empty()) drawBadge(dl, ic, badge, dis);

    if (!label.empty()) {
        const Color labelColor = dis ? md::disabledContent() : (selected ? s.onSurface : s.onSurfaceVariant);
        // A long label wraps (the rail's) or is cut with an ellipsis (the bar's), each line centered.
        const float lineH = labelLineHeight();
        float cy = p.y + dp(l.labelCenter);
        if (!lines.whole.empty()) draw::drawTextV(dl, labelStyle, cx - lines.wholeWidth * 0.5f, cy, labelColor, label);
        for (const std::string& line : lines.wrapped) {
            const float lw = draw::measure(labelStyle, line).x;
            draw::drawTextV(dl, labelStyle, cx - lw * 0.5f, cy, labelColor, line);
            cy += lineH;
        }
    }
    // M3 rings the indicator, where the state layer is.
    if (focused) focusRing(dl, ia, ib, ih * 0.5f);
    return clicked;
}

} // namespace

bool navigationBarItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                       std::string_view badge, float width) {
    return destination(id, iconName, label, selected, badge, width, barDestination);
}

ImVec2 navigationBarItemSize(float width) { return destinationSize(width, barDestination); }
ImVec2 navigationBarSize(float width) { return {std::max(0.0f, width), dp(barDestination.height)}; }

bool navigationRailItem(const char* id, std::string_view iconName, std::string_view label, bool selected,
                        std::string_view badge, float width) {
    return destination(id, iconName, label, selected, badge, width, railDestination);
}

ImVec2 navigationRailItemSize(float width) { return destinationSize(width, railDestination); }
ImVec2 navigationRailItemSize(float width, std::string_view label) {
    return destinationSize(width, label, railDestination);
}

} // namespace imlui::md
