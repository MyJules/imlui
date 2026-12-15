// Material's key hints look (imlui_feature_look(keyhints material)): linked into a program that has both the key hints
// and the Material skin, or a skin built on it (BASE material). Each key a keycap outlined in `outline` (1dp) with
// Material's extra-small corner (4dp), its name in Label Small `onSurface`; the hint's text in Body Small
// `onSurfaceVariant`; a hint as tall as a compact control, its hover and press the state layer of `onSurface` (8%, 10%)
// with the small corner (8dp). Drawn with the active skin's tokens (a MaterialSkin's, its subclass's included). A skin
// built on Material that draws them its own way derives from MaterialKeyHintsLook and registers its own
// (registerLook()).
export module imlui.features.keyhints.looks.material;

import std;

import imlui.color;
import imlui.features.keyhints.keycaps;
import imlui.features.keyhints.look;
import imlui.features.linked;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::keyhints {

/// Material's key hints (see above).
class MaterialKeyHintsLook : public KeycapLook {
public:
    [[nodiscard]] KeycapStyle style() const override;
};

} // namespace imlui::keyhints

export namespace imlui::keyhints::looks::material {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "keyhints", .skin = "material", .make = &make};

} // namespace imlui::keyhints::looks::material

module :private;

namespace imlui::keyhints {

namespace {

/// Material 3's shape scale and state layers, dp and opacities.
constexpr float materialExtraSmallCorner = 4.0f, materialSmallCorner = 8.0f;
constexpr float materialHoverLayer = 0.08f, materialPressedLayer = 0.10f;
/// dp: around a key's name in its cap, between the caps of a chord and the chords of a merged hint, between the keys
/// and the text, and inside a hint at each end.
constexpr float materialCapPadX = 4.0f, materialCapPadY = 2.0f, materialPartGap = 2.0f, materialChordGap = 4.0f;
constexpr float materialKeyGap = 8.0f, materialHintPad = 8.0f;

} // namespace

KeycapStyle MaterialKeyHintsLook::style() const {
    const Scheme& s = widgets::scheme();
    const SkinTokens& tk = skin().tokens();
    const float density = tk.density > 0.0f ? tk.density : 1.0f;
    KeycapStyle k;
    k.keyStyle = TextStyle::LabelSmall;
    k.textStyle = TextStyle::BodySmall;
    k.keyText = s.onSurface;
    k.text = s.onSurfaceVariant;
    k.outline = s.outline;
    k.hover = s.onSurface.withAlpha(materialHoverLayer);
    k.pressed = s.onSurface.withAlpha(materialPressedLayer);
    k.disabled = s.onSurface.withAlpha(0.38f);
    k.capRadius = dp(materialExtraSmallCorner);
    k.capStroke = std::max(1.0f, std::round(dp(1)));
    k.capPadX = dp(materialCapPadX);
    k.capPadY = dp(materialCapPadY);
    k.partGap = dp(materialPartGap);
    k.chordGap = dp(materialChordGap);
    k.metrics = {.rowHeight = std::round(dp(tk.compactHeight * density)),
                 .padX = std::round(dp(materialHintPad * density)),
                 .keyGap = std::round(dp(materialKeyGap * density))};
    k.hoverRadius = dp(materialSmallCorner);
    k.arrowIcons = {"arrow_upward", "arrow_downward", "arrow_back", "arrow_forward"};
    return k;
}

} // namespace imlui::keyhints

namespace imlui::keyhints::looks::material {

std::unique_ptr<FeatureLook> make() { return std::make_unique<MaterialKeyHintsLook>(); }

} // namespace imlui::keyhints::looks::material
