// The colors a Fluent control paints with per state: Fluent 2's three button appearances (primary, secondary,
// subtle; imlui's accent, standard and subtle fills) and the fills and strokes of the toggles and ranges, from the
// alias tokens (imlui.theme.fluent_colors) as Fluent UI React v9's component styles use them.
export module imlui.skin.fluent.control_colors;

import std;

import imlui.color;
import imlui.skin.fluent.look;
import imlui.skin.fluent.state;
import imlui.theme.fluent_colors;
import imlui.theme.skin_tokens;

export namespace imlui::fluent {

/// Fluent's fill families: accent (a primary button), standard (a secondary button, a combo box), subtle
/// (transparent at rest: a text button, a list row, a menu item).
enum class Fill { Accent, Standard, Subtle };

/// What a control's background and content are painted with in one state.
struct ControlColors {
    Color fill;
    Color stroke;       ///< the border's top and sides (transparent: no border)
    Color bottomStroke; ///< the border's bottom edge (an input's is neutralStrokeAccessible; a button's the stroke)
    Color text;         ///< label and icon
};

/// The colors of `fill` in `state`. An accent fill follows `tokens.buttonFill`: ButtonFill::Outline makes it
/// transparent inside, with an accent stroke and accent text.
[[nodiscard]] ControlColors controlColors(const Look& look, Fill fill, State state);
/// The colors of a checked toggle button of `fill` in `state` (Fluent UI React v9's ToggleButton): at rest the
/// Selected fills (standard: neutralBackground1Selected inside neutralStroke1, neutralForeground1Selected; accent:
/// brandBackgroundSelected; subtle: subtleBackgroundSelected, neutralForeground2Selected), on hover and press the
/// unchecked button's, disabled as an unchecked one.
[[nodiscard]] ControlColors toggleColors(const Look& look, Fill fill, State state);

/// Whether `look.colors` are a dark scheme's: lighter text than background.
[[nodiscard]] bool darkColors(const Look& look);
/// The opaque fill of a slider's thumb: neutralBackground1 (Fluent 2's thumb is a Background1 ring around a brand
/// dot).
[[nodiscard]] Color solidControlFill(const Look& look);
/// The fill of an accent toggle (a checked checkbox or switch, a slider's value and thumb dot) in `state`, whatever
/// `tokens.buttonFill`: compoundBrandBackground (Hover, Pressed), neutralBackgroundDisabled when disabled.
[[nodiscard]] Color accentToggleFill(const Look& look, State state);
/// The glyph on an accent toggle (a checkbox's check, a checked switch's thumb): neutralForegroundInverted (white in
/// light, grey 14 in dark, on compoundBrandBackground), neutralForegroundDisabled when disabled.
[[nodiscard]] Color accentToggleGlyph(const Look& look, State state);
/// The fill of an unchecked checkbox, radio or switch: none in Fluent 2 (subtleBackground, transparent), in every
/// state.
[[nodiscard]] Color altFill(const Look& look, State state);
/// The outline of an unchecked checkbox, radio or switch: neutralStrokeAccessible (Hover, Pressed),
/// neutralStrokeDisabled when disabled.
[[nodiscard]] Color strongStroke(const Look& look, State state);

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr Color clear{0, 0, 0, 0};

} // namespace

ControlColors controlColors(const Look& look, Fill fill, State state) {
    const Colors& c = look.colors;
    switch (fill) {
    case Fill::Accent:
        if (look.tokens.buttonFill == ButtonFill::Outline) {
            switch (state) {
            case State::Rest: return {clear, c.compoundBrandStroke, c.compoundBrandStroke, c.brandForeground1};
            case State::Hover:
                return {c.brandBackground.withAlpha(0.08f), c.compoundBrandStrokeHover, c.compoundBrandStrokeHover,
                        c.brandForeground1};
            case State::Pressed:
                return {c.brandBackground.withAlpha(0.14f), c.compoundBrandStrokePressed, c.compoundBrandStrokePressed,
                        c.brandForeground1};
            case State::Disabled:
                return {clear, c.neutralStrokeDisabled, c.neutralStrokeDisabled, c.neutralForegroundDisabled};
            }
        }
        // Fluent 2's primary button: a brand fill without a border (its transparent one shows in high contrast only).
        switch (state) {
        case State::Rest: return {c.brandBackground, clear, clear, c.neutralForegroundOnBrand};
        case State::Hover: return {c.brandBackgroundHover, clear, clear, c.neutralForegroundOnBrand};
        case State::Pressed: return {c.brandBackgroundPressed, clear, clear, c.neutralForegroundOnBrand};
        case State::Disabled: return {c.neutralBackgroundDisabled, clear, clear, c.neutralForegroundDisabled};
        }
        break;
    case Fill::Standard:
        // The secondary button: Background1 inside a Stroke1 border.
        switch (state) {
        case State::Rest: return {c.neutralBackground1, c.neutralStroke1, c.neutralStroke1, c.neutralForeground1};
        case State::Hover:
            return {c.neutralBackground1Hover, c.neutralStroke1Hover, c.neutralStroke1Hover, c.neutralForeground1};
        case State::Pressed:
            return {c.neutralBackground1Pressed, c.neutralStroke1Pressed, c.neutralStroke1Pressed,
                    c.neutralForeground1};
        case State::Disabled:
            return {c.neutralBackgroundDisabled, c.neutralStrokeDisabled, c.neutralStrokeDisabled,
                    c.neutralForegroundDisabled};
        }
        break;
    case Fill::Subtle:
        switch (state) {
        case State::Rest: return {c.subtleBackground, clear, clear, c.neutralForeground2};
        case State::Hover: return {c.subtleBackgroundHover, clear, clear, c.neutralForeground2Hover};
        case State::Pressed: return {c.subtleBackgroundPressed, clear, clear, c.neutralForeground2Pressed};
        case State::Disabled: return {clear, clear, clear, c.neutralForegroundDisabled};
        }
        break;
    }
    return {clear, clear, clear, c.neutralForeground1};
}

ControlColors toggleColors(const Look& look, Fill fill, State state) {
    if (state != State::Rest) return controlColors(look, fill, state);
    const Colors& c = look.colors;
    switch (fill) {
    case Fill::Accent:
        if (look.tokens.buttonFill == ButtonFill::Outline) return controlColors(look, fill, State::Pressed);
        return {c.brandBackgroundSelected, clear, clear, c.neutralForegroundOnBrand};
    case Fill::Standard:
        // neutralForeground1Selected is neutralForeground1 in Fluent's web themes.
        return {c.neutralBackground1Selected, c.neutralStroke1, c.neutralStroke1, c.neutralForeground1};
    case Fill::Subtle:
        // neutralForeground2Selected is neutralForeground2Hover in Fluent's web themes.
        return {c.subtleBackgroundSelected, clear, clear, c.neutralForeground2Hover};
    }
    return controlColors(look, fill, state);
}

bool darkColors(const Look& look) {
    const auto luma = [](Color c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; };
    return luma(look.colors.neutralForeground1) > luma(look.colors.neutralBackground1);
}

Color solidControlFill(const Look& look) { return look.colors.neutralBackground1; }

Color accentToggleFill(const Look& look, State state) {
    const Colors& c = look.colors;
    switch (state) {
    case State::Rest: return c.compoundBrandBackground;
    case State::Hover: return c.compoundBrandBackgroundHover;
    case State::Pressed: return c.compoundBrandBackgroundPressed;
    case State::Disabled: return c.neutralBackgroundDisabled;
    }
    return c.compoundBrandBackground;
}

Color accentToggleGlyph(const Look& look, State state) {
    return state == State::Disabled ? look.colors.neutralForegroundDisabled : look.colors.neutralForegroundInverted;
}

Color altFill(const Look& look, State /*state*/) { return look.colors.subtleBackground; }

Color strongStroke(const Look& look, State state) {
    const Colors& c = look.colors;
    switch (state) {
    case State::Rest: return c.neutralStrokeAccessible;
    case State::Hover: return c.neutralStrokeAccessibleHover;
    case State::Pressed: return c.neutralStrokeAccessiblePressed;
    case State::Disabled: return c.neutralStrokeDisabled;
    }
    return c.neutralStrokeAccessible;
}

} // namespace imlui::fluent
