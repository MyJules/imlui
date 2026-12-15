// Fluent's key hints look (imlui_feature_look(keyhints fluent)): linked into a program that has both the key hints and
// the Fluent skin, or a skin built on it (BASE fluent). Each key a keycap outlined in neutralStroke1 with Fluent's
// small corner (borderRadiusSmall, 2dp), its name in caption neutralForeground1; the hint's text in caption
// neutralForeground2 (as a menu shows its shortcut); a hint as tall as a compact control, hovered and pressed as a
// subtle button is (subtleBackgroundHover, subtleBackgroundPressed) with the control radius; disabled,
// neutralForegroundDisabled. Drawn with the active FluentSkin's colors and tokens (a subclass's included), else with
// the theme's Fluent ones.
export module imlui.features.keyhints.looks.fluent;

import std;

import imlui.color;
import imlui.features.keyhints.keycaps;
import imlui.features.keyhints.look;
import imlui.features.linked;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.theme.dpi;

export namespace imlui::keyhints {

/// Fluent 2's key hints (see above).
class FluentKeyHintsLook : public KeycapLook {
public:
    [[nodiscard]] KeycapStyle style() const override;
};

} // namespace imlui::keyhints

export namespace imlui::keyhints::looks::fluent {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "keyhints", .skin = "fluent", .make = &make};

} // namespace imlui::keyhints::looks::fluent

module :private;

namespace imlui::keyhints {

namespace {

/// Fluent 2's borderRadiusSmall, dp.
constexpr float fluentSmallRadius = 2.0f;
/// dp: around a key's name in its cap (spacingHorizontalXS, spacingVerticalXXS), between the caps of a chord and the
/// chords of a merged hint (spacingHorizontalXXS, XS).
constexpr float fluentCapPadX = 4.0f, fluentCapPadY = 2.0f, fluentPartGap = 2.0f, fluentChordGap = 4.0f;

/// The active skin's Fluent look: a FluentSkin's (its subclass's colors and tokens), else the theme's Fluent ones.
imlui::fluent::Look activeKeyHintsFluentLook() {
    if (const auto* fluentSkin = dynamic_cast<const FluentSkin*>(&skin())) return fluentSkin->look();
    return {imlui::fluent::themeTokens(), imlui::fluent::themeColors()};
}

} // namespace

KeycapStyle FluentKeyHintsLook::style() const {
    const imlui::fluent::Look look = activeKeyHintsFluentLook();
    const imlui::fluent::Colors& c = look.colors;
    KeycapStyle k;
    k.keyStyle = imlui::fluent::captionStyle;
    k.textStyle = imlui::fluent::captionStyle;
    k.keyText = c.neutralForeground1;
    k.text = c.neutralForeground2;
    k.outline = c.neutralStroke1;
    k.hover = c.subtleBackgroundHover;
    k.pressed = c.subtleBackgroundPressed;
    k.disabled = c.neutralForegroundDisabled;
    k.capRadius = dp(fluentSmallRadius);
    k.capStroke = std::max(1.0f, imlui::fluent::strokeWidth(look));
    k.capPadX = dp(fluentCapPadX);
    k.capPadY = dp(fluentCapPadY);
    k.partGap = dp(fluentPartGap);
    k.chordGap = dp(fluentChordGap);
    k.metrics = {.rowHeight = std::round(imlui::fluent::compactHeight(look)),
                 .padX = std::round(imlui::fluent::gap(look)),
                 .keyGap = std::round(imlui::fluent::gap(look) * 0.75f)};
    k.hoverRadius = imlui::fluent::controlRadius(look);
    k.arrowIcons = {"arrow_up", "arrow_down", "arrow_left", "arrow_right"};
    return k;
}

} // namespace imlui::keyhints

namespace imlui::keyhints::looks::fluent {

std::unique_ptr<FeatureLook> make() { return std::make_unique<FluentKeyHintsLook>(); }

} // namespace imlui::keyhints::looks::fluent
