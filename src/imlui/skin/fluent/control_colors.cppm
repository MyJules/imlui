// The colors a Fluent control paints with per state: Fluent's three fill families (accent, standard, subtle) and the
// fills and strokes of the toggles and ranges.
export module imlui.skin.fluent.control_colors;

import std;

import imlui.color;
import imlui.skin.fluent.look;
import imlui.skin.fluent.state;
import imlui.theme.fluent_colors;
import imlui.theme.skin_tokens;

export namespace imlui::fluent {

/// Fluent's fill families: accent (a filled button), standard (a neutral button, a combo box), subtle (transparent
/// at rest: a text button, a list row, a menu item).
enum class Fill { Accent, Standard, Subtle };

/// What a control's background and content are painted with in one state.
struct ControlColors {
    Color fill;
    Color stroke;       ///< the border's top and sides (transparent: no border)
    Color bottomStroke; ///< the border's bottom edge
    Color text;         ///< label and icon
};

/// The colors of `fill` in `state`. An accent fill follows `tokens.buttonFill`: ButtonFill::Outline makes it
/// transparent inside, with an accent stroke and accent text.
[[nodiscard]] ControlColors controlColors(const Look& look, Fill fill, State state);

/// Whether `look.colors` are a dark scheme's: lighter text than background.
[[nodiscard]] bool darkColors(const Look& look);
/// Fluent's ControlSolidFillColorDefault, the opaque fill of a slider's thumb: the background 18% toward the (white)
/// text in a dark scheme (about #454545 on #202020), `controlInputActive` (white) in a light one.
[[nodiscard]] Color solidControlFill(const Look& look);
/// The fill of an accent toggle (a checked checkbox, radio or switch, a slider's value) in `state`, whatever
/// `tokens.buttonFill`: accent, accentHover, accentPressed, accentDisabled.
[[nodiscard]] Color accentToggleFill(const Look& look, State state);
/// The glyph on an accent toggle (a check, a radio's dot, a switch's knob): onAccent, onAccentDisabled when disabled.
[[nodiscard]] Color accentToggleGlyph(const Look& look, State state);
/// The fill of an unchecked checkbox, radio or switch: controlAlt, controlAltHover, controlAltPressed, transparent
/// when disabled.
[[nodiscard]] Color altFill(const Look& look, State state);
/// The outline of an unchecked checkbox, radio or switch: controlStrongStroke, controlStrongStrokeDisabled when
/// disabled.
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
            case State::Rest: return {clear, c.accent, c.accent, c.accentText};
            case State::Hover: return {c.accent.withAlpha(0.08f), c.accent, c.accent, c.accentText};
            case State::Pressed: return {c.accent.withAlpha(0.14f), c.accentPressed, c.accentPressed, c.accentText};
            case State::Disabled:
                return {clear, c.controlStrongStrokeDisabled, c.controlStrongStrokeDisabled, c.textDisabled};
            }
        }
        switch (state) {
        case State::Rest: return {c.accent, c.accentStroke, c.accentBottomStroke, c.onAccent};
        case State::Hover: return {c.accentHover, c.accentStroke, c.accentBottomStroke, c.onAccent};
        case State::Pressed: return {c.accentPressed, clear, clear, c.onAccent.withAlpha(c.onAccent.a * 0.7f)};
        case State::Disabled: return {c.accentDisabled, clear, clear, c.onAccentDisabled};
        }
        break;
    case Fill::Standard:
        switch (state) {
        case State::Rest: return {c.control, c.controlStroke, c.controlBottomStroke, c.text};
        case State::Hover: return {c.controlHover, c.controlStroke, c.controlBottomStroke, c.text};
        case State::Pressed: return {c.controlPressed, c.controlStroke, c.controlStroke, c.textSecondary};
        case State::Disabled: return {c.controlDisabled, c.controlStroke, c.controlStroke, c.textDisabled};
        }
        break;
    case Fill::Subtle:
        switch (state) {
        case State::Rest: return {c.subtle, clear, clear, c.text};
        case State::Hover: return {c.subtleHover, clear, clear, c.text};
        case State::Pressed: return {c.subtlePressed, clear, clear, c.textSecondary};
        case State::Disabled: return {clear, clear, clear, c.textDisabled};
        }
        break;
    }
    return {clear, clear, clear, c.text};
}

bool darkColors(const Look& look) {
    const auto luma = [](Color c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; };
    return luma(look.colors.text) > luma(look.colors.background);
}

Color solidControlFill(const Look& look) {
    const Colors& c = look.colors;
    return darkColors(look) ? mix(c.background, c.text.withAlpha(1.0f), 0.18f) : c.controlInputActive;
}

Color accentToggleFill(const Look& look, State state) {
    const Colors& c = look.colors;
    switch (state) {
    case State::Rest: return c.accent;
    case State::Hover: return c.accentHover;
    case State::Pressed: return c.accentPressed;
    case State::Disabled: return c.accentDisabled;
    }
    return c.accent;
}

Color accentToggleGlyph(const Look& look, State state) {
    return state == State::Disabled ? look.colors.onAccentDisabled : look.colors.onAccent;
}

Color altFill(const Look& look, State state) {
    const Colors& c = look.colors;
    switch (state) {
    case State::Rest: return c.controlAlt;
    case State::Hover: return c.controlAltHover;
    case State::Pressed: return c.controlAltPressed;
    case State::Disabled: return clear;
    }
    return c.controlAlt;
}

Color strongStroke(const Look& look, State state) {
    return state == State::Disabled ? look.colors.controlStrongStrokeDisabled : look.colors.controlStrongStroke;
}

} // namespace imlui::fluent
