// Fluent toggles: Fluent UI React v9's Checkbox, Radio and Switch (medium), for Skin::checkbox, Skin::radio and
// Skin::switchToggle (same parameters and return values; only the look and the metrics are Fluent's).
//
//   checkbox -> a 16dp box (iconSize - 4: v9's large 20dp at iconSize 24), half the control radius (2dp,
//               borderRadiusSmall): unchecked a 1dp neutralStrokeAccessible outline (Hover, Pressed), checked a
//               compoundBrandBackground fill and border (Hover, Pressed) with a 12dp neutralForegroundInverted check
//               (v9's Checkmark12Filled); disabled a neutralStrokeDisabled outline and a neutralForegroundDisabled
//               check, no fill; mixed (indeterminate) no fill, a compoundBrandStroke border (Hover, Pressed) around a
//               compoundBrandForeground1 square (Hover, Pressed) half the box (v9's Square12Filled), disabled
//               neutralStrokeDisabled and neutralForegroundDisabled
//   radio    -> a 16dp circle: unchecked like the checkbox, checked a compoundBrandStroke ring (Hover, Pressed)
//               around a compoundBrandForeground1 dot of 10dp (0.625 of the circle); disabled neutralStrokeDisabled and
//               a neutralForegroundDisabled dot
//   switch   -> a 40 x 20dp pill (2 iconSize x iconSize) with a 1dp border: off a neutralStrokeAccessible border and
//               thumb (Hover, Pressed), on a compoundBrandBackground fill (Hover, Pressed) with a
//               neutralForegroundInverted thumb; the 14dp thumb (0.7 of the track) slides between the ends. Disabled:
//               neutralStrokeDisabled, neutralBackgroundDisabled when on, a neutralForegroundDisabled thumb.
//               `withIcons` is ignored (Fluent's thumb has no icon).
//
// v9's layout: the mark `gap` (spacingHorizontalS, 8dp) in from the item's left, then `gap` + gap / 2 (12dp) to the
// label (body1), and `gap` after it; without a label `gap` on both sides of the mark (a 32dp square for the
// checkbox). Label colors: a checkbox's and a radio's unchecked neutralForeground3 (Hover neutralForeground2, Pressed
// neutralForeground1), checked (or mixed) neutralForeground1; a switch's neutralForeground1; disabled
// neutralForegroundDisabled. Height: controlHeight (at least the mark). The whole item is the hit area and the focus
// rectangle's frame.
export module imlui.skin.fluent.toggles;

import std;

import imgui;
import imlui.color;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.widgets.common;

export namespace imlui::fluent {

/// A checkbox (Skin::checkbox's parameters): toggles `*v` on a click; returns whether it was clicked. `mixed` draws
/// v9's mixed state whatever `*v` is (the caller passes `*v` false, so a click checks it, as v9's).
bool checkbox(const Look& look, const char* label, bool* v, bool mixed);
/// The size checkbox() takes with `label`.
[[nodiscard]] ImVec2 checkboxSize(const Look& look, const char* label);
/// A radio button (Skin::radio's parameters); returns whether it was clicked.
bool radio(const Look& look, const char* label, bool selected);
/// The size radio() takes with `label`.
[[nodiscard]] ImVec2 radioSize(const Look& look, const char* label);
/// A toggle switch (Skin::switchToggle's parameters): toggles `*v` on a click; returns whether it was clicked.
/// `withIcons` is accepted and ignored (Fluent's knob has no icon).
bool switchToggle(const Look& look, const char* label, bool* v, bool withIcons);
/// The size switchToggle() takes with `label`.
[[nodiscard]] ImVec2 switchSize(const Look& look, const char* label);

/// The checkbox's box and the radio button's circle, dp: iconSize - 4 (v9's 16dp at the medium iconSize 20).
[[nodiscard]] float markDp(const Look& look);
/// The switch's track, dp: 2 x iconSize by iconSize (v9's 40 x 20dp).
[[nodiscard]] ImVec2 switchTrackDp(const Look& look);
/// The switch's thumb diameter, dp: 0.7 of the track's height (v9's 14dp).
[[nodiscard]] float switchThumbDp(const Look& look);
/// The radio button's dot diameter, dp: 0.625 of the circle (v9's 10dp).
[[nodiscard]] float radioDotDp(const Look& look);
/// The space between the mark and the label, pixels: `gap` + gap / 2 (v9's 12dp).
[[nodiscard]] float markLabelSpacing(const Look& look);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr Color togglesClear{0, 0, 0, 0};

/// A toggle's measurements: the mark (box, circle or track) and the label after it.
struct MarkLayout {
    std::string_view text;
    float markW = 0, markH = 0;
    float markX = 0; ///< the mark's left, from the item's
    float w = 0, h = 0;
};

MarkLayout markLayout(const Look& look, const char* label, ImVec2 markSizeDp) {
    MarkLayout l;
    l.text = widgets::visibleLabel(label);
    l.markW = dp(markSizeDp.x);
    l.markH = dp(markSizeDp.y);
    l.markX = gap(look);
    l.h = std::max(controlHeight(look), l.markH);
    l.w = l.markX + l.markW + gap(look);
    if (!l.text.empty()) l.w += gap(look) * 0.5f + draw::measure(bodyStyle, l.text).x + gap(look);
    return l;
}

/// A checkbox's or radio's label color.
Color markLabelColor(const Look& look, State state, bool checked) {
    const Colors& c = look.colors;
    switch (state) {
    case State::Disabled: return c.neutralForegroundDisabled;
    case State::Pressed: return c.neutralForeground1;
    case State::Hover: return checked ? c.neutralForeground1 : c.neutralForeground2;
    case State::Rest: break;
    }
    return checked ? c.neutralForeground1 : c.neutralForeground3;
}

Color faded(Color c, float t) { return c.withAlpha(c.a * t); }

/// The mark's top-left corner: after the leading gap, vertically centered on a whole pixel.
ImVec2 markOrigin(ImVec2 p, const MarkLayout& l) {
    return {std::round(p.x + l.markX), std::round(p.y + (l.h - l.markH) * 0.5f)};
}

void drawLabel(ImDrawList* dl, const Look& look, const MarkLayout& l, ImVec2 p, Color color) {
    if (l.text.empty()) return;
    draw::drawTextV(dl, bodyStyle, p.x + l.markX + l.markW + markLabelSpacing(look), p.y + l.h * 0.5f, color, l.text);
}

ImVec2 square(float s) { return {s, s}; }

/// v9's Checkmark12Filled, as its centerline: a 1.5-unit stroke through three points of its 12-unit box, scaled to
/// `size` pixels around `c` (the regular checkmark glyph is thinner than the check v9 draws).
void drawCheck(ImDrawList* dl, ImVec2 c, float size, Color color) {
    if (color.a <= 0 || size <= 0) return;
    const float u = size / 12.0f;
    const std::array<ImVec2, 3> points{
        {{c.x - 3.25f * u, c.y}, {c.x - 1.1f * u, c.y + 2.0f * u}, {c.x + 3.25f * u, c.y - 2.25f * u}}};
    // Anti-aliased ends, as ImGui's own check mark since 1.93.
    dl->AddPolyline(points.data(), static_cast<int>(points.size()), color.u32(), 1.5f * u, ImDrawFlags_AALineEnds);
}

/// v9's Square12Filled, centered at `c` in a box `box` pixels wide: the 12-unit icon is 12dp in the 16dp box, its
/// square 8 units wide with 1.5-unit corners (half the box).
void drawMixedSquare(ImDrawList* dl, ImVec2 c, float box, Color color) {
    if (color.a <= 0 || box <= 0) return;
    const float u = box * 0.75f / 12.0f; // the 12-unit icon is 12dp in the 16dp box
    const float half = 4.0f * u;
    draw::fillRoundRect(dl, {c.x - half, c.y - half}, {c.x + half, c.y + half}, 1.5f * u, color);
}

} // namespace

float markDp(const Look& look) { return std::max(4.0f, look.tokens.iconSize - 4.0f); }
ImVec2 switchTrackDp(const Look& look) { return {2.0f * look.tokens.iconSize, look.tokens.iconSize}; }
float switchThumbDp(const Look& look) { return switchTrackDp(look).y * 0.7f; }
float radioDotDp(const Look& look) { return markDp(look) * 0.625f; }
float markLabelSpacing(const Look& look) { return gap(look) * 1.5f; }

ImVec2 checkboxSize(const Look& look, const char* label) {
    const MarkLayout l = markLayout(look, label, square(markDp(look)));
    return {l.w, l.h};
}

ImVec2 radioSize(const Look& look, const char* label) {
    const MarkLayout l = markLayout(look, label, square(markDp(look)));
    return {l.w, l.h};
}

ImVec2 switchSize(const Look& look, const char* label) {
    const MarkLayout l = markLayout(look, label, switchTrackDp(look));
    return {l.w, l.h};
}

bool checkbox(const Look& look, const char* label, bool* v, bool mixed) {
    const MarkLayout l = markLayout(look, label, square(markDp(look)));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = invisibleButton(label, {l.w, l.h});
    if (clicked) *v = !*v;
    const ItemState item = itemState();
    const State state = stateOf(item);
    const bool dis = state == State::Disabled;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = markOrigin(p, l), b{a.x + l.markW, a.y + l.markH};
    const float radius = controlRadius(look) * 0.5f;
    if (mixed && !clicked) {
        // v9's mixed state: no fill, the brand border and square (compoundBrandStroke, compoundBrandForeground1).
        const Colors& col = look.colors;
        Color border = col.compoundBrandStroke, dot = col.compoundBrandForeground1;
        switch (state) {
        case State::Hover:
            border = col.compoundBrandStrokeHover;
            dot = col.compoundBrandForeground1Hover;
            break;
        case State::Pressed:
            border = col.compoundBrandStrokePressed;
            dot = col.compoundBrandForeground1Pressed;
            break;
        case State::Disabled:
            border = col.neutralStrokeDisabled;
            dot = col.neutralForegroundDisabled;
            break;
        case State::Rest: break;
        }
        drawControl(dl, a, b, radius, {togglesClear, border, border, togglesClear}, strokeWidth(look));
        drawMixedSquare(dl, {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f}, l.markW, dot);
        drawLabel(dl, look, l, p, markLabelColor(look, state, true));
        if (item.focused) drawFocusRect(dl, p, {p.x + l.w, p.y + l.h}, controlRadius(look), look);
        return clicked;
    }
    // v9's checkbox has no transition: the check shows at once.
    const float t = *v ? 1.0f : 0.0f;
    // Unchecked: the outline; checked: the brand fill and border (disabled: the disabled outline, no fill).
    const Color off = strongStroke(look, state);
    const Color on = dis ? look.colors.neutralStrokeDisabled : accentToggleFill(look, state);
    const Color border = mix(off, on, t);
    if (!dis && t > 0.01f) draw::fillRoundRect(dl, a, b, radius, faded(on, t));
    drawControl(dl, a, b, radius, {togglesClear, border, border, togglesClear}, strokeWidth(look));
    if (t > 0.01f)
        drawCheck(dl, {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f}, dp(markDp(look) * 0.75f) * (0.6f + 0.4f * t),
                  faded(accentToggleGlyph(look, state), t));
    drawLabel(dl, look, l, p, markLabelColor(look, state, *v));
    if (item.focused) drawFocusRect(dl, p, {p.x + l.w, p.y + l.h}, controlRadius(look), look);
    return clicked;
}

bool radio(const Look& look, const char* label, bool selected) {
    const MarkLayout l = markLayout(look, label, square(markDp(look)));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = invisibleButton(label, {l.w, l.h});
    const ItemState item = itemState();
    const State state = stateOf(item);
    const Colors& col = look.colors;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = markOrigin(p, l);
    const float r = l.markW * 0.5f;
    const ImVec2 c{a.x + r, a.y + r};
    // v9's radio has no transition: the dot shows at once.
    const float t = selected ? 1.0f : 0.0f;
    Color ring = col.compoundBrandStroke, dot = col.compoundBrandForeground1;
    switch (state) {
    case State::Hover:
        ring = col.compoundBrandStrokeHover;
        dot = col.compoundBrandForeground1Hover;
        break;
    case State::Pressed:
        ring = col.compoundBrandStrokePressed;
        dot = col.compoundBrandForeground1Pressed;
        break;
    case State::Disabled:
        ring = col.neutralStrokeDisabled;
        dot = col.neutralForegroundDisabled;
        break;
    case State::Rest: break;
    }
    if (strokeWidth(look) > 0)
        draw::strokeCircle(dl, c, r - strokeWidth(look) * 0.5f, mix(strongStroke(look, state), ring, t),
                           strokeWidth(look));
    const float dotR = selected ? dp(radioDotDp(look) * 0.5f) : 0.0f;
    if (dotR > 0.5f) draw::fillCircle(dl, c, dotR, faded(dot, t));
    drawLabel(dl, look, l, p, markLabelColor(look, state, selected));
    if (item.focused) drawFocusRect(dl, p, {p.x + l.w, p.y + l.h}, controlRadius(look), look);
    return clicked;
}

bool switchToggle(const Look& look, const char* label, bool* v, [[maybe_unused]] bool withIcons) {
    const MarkLayout l = markLayout(look, label, switchTrackDp(look));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = invisibleButton(label, {l.w, l.h});
    if (clicked) *v = !*v;
    const ItemState item = itemState();
    const State state = stateOf(item);
    const bool dis = state == State::Disabled;
    const Colors& col = look.colors;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = markOrigin(p, l), b{a.x + l.markW, a.y + l.markH};
    const float pill = l.markH * 0.5f;
    // v9: the thumb's slide and the track's colors over durationNormal along curveEasyEase.
    const float t = imlui::motion::tween(item.id + 1, *v ? 1.0f : 0.0f, motion::durationNormal, motion::curveEasyEase);
    // Off: the strong outline, the thumb in its color; on: the brand fill, no border, the inverted thumb.
    const StateFade f = fadeState(item.id, state, motion::durationNormal, motion::curveEasyEase);
    const Color offStroke = dis ? strongStroke(look, state)
                                : blend(strongStroke(look, State::Rest), strongStroke(look, State::Hover),
                                        strongStroke(look, State::Pressed), f);
    const Color onFill = dis ? col.neutralBackgroundDisabled
                             : blend(accentToggleFill(look, State::Rest), accentToggleFill(look, State::Hover),
                                     accentToggleFill(look, State::Pressed), f);
    if (t > 0.01f) draw::fillRoundRect(dl, a, b, pill, faded(onFill, t));
    if (t < 0.99f) {
        const Color stroke = faded(offStroke, 1 - t);
        drawControl(dl, a, b, pill, {togglesClear, stroke, stroke, togglesClear}, strokeWidth(look));
    }
    const float kr = dp(switchThumbDp(look)) * 0.5f;
    const float cx = a.x + pill + (l.markW - 2.0f * pill) * t;
    const Color offThumb = dis ? col.neutralForegroundDisabled : offStroke;
    draw::fillCircle(dl, {cx, a.y + pill}, kr, mix(offThumb, accentToggleGlyph(look, state), t));
    drawLabel(dl, look, l, p, dis ? col.neutralForegroundDisabled : col.neutralForeground1);
    if (item.focused) drawFocusRect(dl, p, {p.x + l.w, p.y + l.h}, controlRadius(look), look);
    return clicked;
}

} // namespace imlui::fluent
