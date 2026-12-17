// Fluent cards: Fluent 2's Card (Fluent UI React v9, size medium: borderRadiusMedium, the control radius), for every
// CardVariant:
//
//   elevated (default) -> v9's `filled` card: neutralBackground1 and a `shadow4`, no stroke
//   filled             -> v9's `filled-alternative`: neutralBackground2 and a `shadow4`, no stroke
//   outlined           -> v9's `outline`: no fill of its own (the surface it is on), a neutralStroke1 stroke, no shadow
//
// A `color` replaces the fill; `rounding` (dp) replaces the control radius. The card is Skin::beginCard's child window
// with these colors, so its sizes (widgets::cardSize: 320dp natural width, the content plus the padding), its card
// stack (widgets::cardDepth, what the renderer restores after an error) and its surface push are Material's. The shadow
// is drawn in the parent's draw list before the child begins (under the child's window), with the height
// widgets::endCard() recorded for this frame on the last one, like md's elevated card. The stroke is drawn over the
// child's background when it begins, like ImGui draws a child's border.
export module imlui.skin.fluent.card;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.runtime.layout_cache;
import imlui.widgets.card;
import imlui.widgets.common;
import imlui.widgets.surface;

export namespace imlui::fluent {

/// Begins a card (Skin::beginCard's parameters); pair with endCard(), also when it returns false.
bool beginCard(const Look& look, const char* id, CardVariant variant, float width, const Insets& padding, float height,
               std::optional<Color> color, float rounding);
void endCard(const Look& look);
/// The size beginCard() .. endCard() takes (widgets::cardSize: the variant and the tokens don't change it).
[[nodiscard]] ImVec2 cardSize(const Look& look, float width, const Insets& padding, float height, float contentHeight);

/// What a card of `variant` is painted with: its fill (opaque: a translucent fill over the current surface, which
/// it pushes as its surface), its stroke (transparent: none) and whether it has its shadow (`shadow4`).
struct CardColors {
    Color fill;
    Color stroke;
    bool shadow = false;
};
[[nodiscard]] CardColors cardColors(const Look& look, CardVariant variant);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

/// `c` painted over the current surface, opaque.
Color overSurface(Color c) { return overlay(widgets::surfaceColor(), c.withAlpha(1.0f), c.a); }

} // namespace

CardColors cardColors(const Look& look, CardVariant variant) {
    const Colors& c = look.colors;
    switch (variant) {
    case CardVariant::Elevated: return {overSurface(c.neutralBackground1), c.transparentStroke, true};
    case CardVariant::Filled: return {overSurface(c.neutralBackground2), c.transparentStroke, true};
    case CardVariant::Outlined: return {widgets::surfaceColor(), c.neutralStroke1, false};
    }
    return {overSurface(c.neutralBackground1), c.transparentStroke, true};
}

bool beginCard(const Look& look, const char* id, CardVariant variant, float width, const Insets& padding, float height,
               std::optional<Color> color, float rounding) {
    const CardColors cc = cardColors(look, variant);
    const float rnd = rounding >= 0 ? rounding : look.tokens.controlRadius;
    if (cc.shadow) {
        // Before the child exists: the height widgets::endCard() recorded for this frame (under the same ID).
        const float h = widgets::lastCardHeight(id, height);
        if (h > 0) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = widgets::cardSize(width, padding, height, 0.0f).x;
            drawShadow(ImGui::GetWindowDrawList(), p, {p.x + w, p.y + h}, dp(rnd), look.colors.shadow4);
        }
    }
    // The card window without a border of its own: Fluent's lies on its edge, drawn below.
    const bool visible =
        widgets::beginCard(id, {.fill = color.value_or(cc.fill), .rounding = dp(rnd), .border = {}, .borderSize = 0.0f},
                           width, padding, height);
    const float stroke = strokeWidth(look);
    if (visible && stroke > 0 && cc.stroke.a > 0) {
        const ImGuiWindow* w = ImGui::GetCurrentContext()->CurrentWindow;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        // The child clips its content inside the padding; the border lies on its edge.
        dl->PushClipRect(w->OuterRectClipped.Min, w->OuterRectClipped.Max, false);
        draw::strokeRoundRect(dl, w->Pos, {w->Pos.x + w->Size.x, w->Pos.y + w->Size.y}, dp(rnd), cc.stroke, stroke);
        dl->PopClipRect();
    }
    return visible;
}

void endCard(const Look&) { widgets::endCard(); }

ImVec2 cardSize(const Look&, float width, const Insets& padding, float height, float contentHeight) {
    return widgets::cardSize(width, padding, height, contentHeight);
}

} // namespace imlui::fluent
