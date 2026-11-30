// Fluent chips: Fluent UI React v9's InteractionTag (its primary part; medium, rounded), for every ChipVariant.
//
//   filter, input       -> a filled tag: neutralBackground3 (Hover, Pressed) with neutralForeground2 text
//   suggestion, assist  -> an outline tag: no fill (the subtle fills on hover and press) inside a neutralStroke1
//                          border, neutralForeground2 text, the icon turning brand on hover and press
//   selected            -> a selected tag: brandBackground (Hover, Pressed) with neutralForegroundOnBrand text and a
//                          brandStroke1 border (an assist chip is never selected)
//   disabled            -> filled: neutralBackgroundDisabled; outline: neutralStrokeDisabled; neutralForegroundDisabled
//                          text either way
//
// A selected filter chip shows no check (the selected fill shows it); its leading icon, when it has one, stays.
// Height: controlHeight. Width (v9's medium tag): 7dp (paddingX / 2 + 1dp), the icon and 4dp (`gap` / 2), the label in
// body1 with 2dp on each side, 7dp. The control radius. md::chip's behavior: it reports clicks, and the element
// decides what a click toggles.
export module imlui.skin.fluent.chip;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.skin.fluent.button;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.fluent_colors;
import imlui.widgets.common;
import imlui.widgets.selection;

export namespace imlui::fluent {

/// v9's tag appearances imlui's chips draw with.
enum class TagAppearance { Filled, Outline };

/// A chip (md::chip's parameters); returns whether it was clicked.
bool chip(const Look& look, const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon);
/// The size chip() takes with the same arguments.
[[nodiscard]] ImVec2 chipSize(const Look& look, const char* label, bool selected, ChipVariant variant,
                              std::string_view leadingIcon);
/// The tag appearance a chip variant draws with: filter and input filled, suggestion and assist outline.
[[nodiscard]] TagAppearance chipAppearance(ChipVariant variant);
/// Whether a chip of `variant` shows `selected`: every variant but assist.
[[nodiscard]] bool chipShowsSelected(ChipVariant variant, bool selected);
/// The colors of a tag of `appearance` in `state` (`selected`: v9's selected InteractionTag).
[[nodiscard]] ControlColors tagColors(const Look& look, TagAppearance appearance, bool selected, State state);
/// A tag's outer padding (v9's 7dp at medium): paddingX / 2 + 1dp, times the density.
[[nodiscard]] float tagPadding(const Look& look);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr Color clear{0, 0, 0, 0};

struct ChipLayout {
    Content content;
    float w = 0, h = 0;
    float textPad = 0; ///< v9's spacingHorizontalXXS on each side of the label
};

ChipLayout chipLayout(const Look& look, const char* label, std::string_view leadingIcon) {
    ChipLayout l;
    l.content = content(look, md::visibleLabel(label), leadingIcon);
    if (l.content.gap > 0) {
        // v9's tag icon: spacingHorizontalXS (4dp) after it, half the gap.
        l.content.width -= l.content.gap * 0.5f;
        l.content.gap *= 0.5f;
    }
    l.textPad = l.content.text.empty() ? 0.0f : dp(2.0f * look.tokens.density);
    l.h = controlHeight(look);
    l.w = 2.0f * tagPadding(look) + l.content.width + 2.0f * l.textPad;
    return l;
}

} // namespace

float tagPadding(const Look& look) { return paddingX(look) * 0.5f + dp(look.tokens.density); }

TagAppearance chipAppearance(ChipVariant variant) {
    switch (variant) {
    case ChipVariant::Filter:
    case ChipVariant::Input: return TagAppearance::Filled;
    case ChipVariant::Suggestion:
    case ChipVariant::Assist: return TagAppearance::Outline;
    }
    return TagAppearance::Filled;
}

bool chipShowsSelected(ChipVariant variant, bool selected) { return selected && variant != ChipVariant::Assist; }

ControlColors tagColors(const Look& look, TagAppearance appearance, bool selected, State state) {
    const Colors& c = look.colors;
    if (state == State::Disabled) {
        if (appearance == TagAppearance::Outline && !selected)
            return {clear, c.neutralStrokeDisabled, c.neutralStrokeDisabled, c.neutralForegroundDisabled};
        return {c.neutralBackgroundDisabled, clear, clear, c.neutralForegroundDisabled};
    }
    if (selected) {
        const Color fill = state == State::Hover     ? c.brandBackgroundHover
                           : state == State::Pressed ? c.brandBackgroundPressed
                                                     : c.brandBackground;
        return {fill, c.brandStroke1, c.brandStroke1, c.neutralForegroundOnBrand};
    }
    const Color text = state == State::Hover     ? c.neutralForeground2Hover
                       : state == State::Pressed ? c.neutralForeground2Pressed
                                                 : c.neutralForeground2;
    if (appearance == TagAppearance::Outline) {
        const Color fill = state == State::Hover     ? c.subtleBackgroundHover
                           : state == State::Pressed ? c.subtleBackgroundPressed
                                                     : c.subtleBackground;
        return {fill, c.neutralStroke1, c.neutralStroke1, text};
    }
    const Color fill = state == State::Hover     ? c.neutralBackground3Hover
                       : state == State::Pressed ? c.neutralBackground3Pressed
                                                 : c.neutralBackground3;
    return {fill, clear, clear, text};
}

ImVec2 chipSize(const Look& look, const char* label, [[maybe_unused]] bool selected,
                [[maybe_unused]] ChipVariant variant, std::string_view leadingIcon) {
    const ChipLayout l = chipLayout(look, label, leadingIcon);
    return {l.w, l.h};
}

bool chip(const Look& look, const char* label, bool selected, ChipVariant variant, std::string_view leadingIcon) {
    const ChipLayout l = chipLayout(look, label, leadingIcon);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = invisibleButton(label, {l.w, l.h});
    const ItemState item = itemState();
    const State state = stateOf(item);
    const TagAppearance appearance = chipAppearance(variant);
    const bool sel = chipShowsSelected(variant, selected);
    const ControlColors c = fadedColors(item.id, state, [&](State s) { return tagColors(look, appearance, sel, s); });
    const Color icon =
        appearance == TagAppearance::Outline && !sel
            ? fadedColors(item.id, state,
                          [&](State s) { return subtleIconColor(look, s, tagColors(look, appearance, sel, s).text); })
            : c.text;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q{p.x + l.w, p.y + l.h};
    const float radius = controlRadius(look);
    drawControl(dl, p, q, radius, c, strokeWidth(look));
    // The label's own padding goes between the icon's spacing and the text.
    Content ct = l.content;
    ct.gap += l.textPad;
    drawButtonContent(dl, ct, p.x + tagPadding(look) + (ct.iconPx > 0 ? 0.0f : l.textPad), p.y + l.h * 0.5f, c.text,
                      icon, bodyStyle);
    if (item.focused) drawFocusRect(dl, p, q, radius, look);
    return clicked;
}

} // namespace imlui::fluent
