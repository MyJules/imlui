// The keyhints feature's neutral look, and the look a KeyHints draws with (keyHintsLook()). The neutral look is what a
// skin with no key hints look of its own and no base that has one draws with (a skin written from scratch,
// `imlui_skin(<name> ...)` without BASE): it draws only through the theme and the shared tokens of the active skin,
// never in a design of its own. Each key is a keycap outlined in `outline` with the skin's border width and its control
// radius (at most a quarter of the cap), the key's name in Label Small `onSurface`, the hint's text after it in Body
// Small `onSurfaceVariant`; a hint is as tall as the skin's compact controls, padded by its `gap`, and a hovered hint
// is under the shared `hoverFill` layer (pressed: pressedFill(), a stronger alpha); disabled, `onSurface` at 38%. The
// arrow keys are the skin's arrow icons when its pack has them by a well-known name.
export module imlui.features.keyhints.neutral;

import std;

import imlui.color;
import imlui.features.keyhints.keycaps;
import imlui.features.keyhints.look;
import imlui.features.looks;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.typography;
import imlui.widgets.common;

export namespace imlui::keyhints {

/// The neutral key hints look (see above). Final: a skin that wants its own derives from KeyHintsLook or KeycapLook,
/// or from another skin's look.
class NeutralKeyHintsLook final : public KeycapLook {
public:
    [[nodiscard]] KeycapStyle style() const override;
};

/// The neutral look, one for the program.
[[nodiscard]] const NeutralKeyHintsLook& neutralKeyHintsLook();

/// The look the key hints draw with: the active skin's (its own, else its base's: imlui.features.looks), else the
/// neutral one.
[[nodiscard]] const KeyHintsLook& keyHintsLook();
/// The look the skin registered as `skin` draws key hints with (its own, a base's, else the neutral one).
[[nodiscard]] const KeyHintsLook& keyHintsLookOf(std::string_view skin);

} // namespace imlui::keyhints

module :private;

namespace imlui::keyhints {

namespace {

/// dp: around a key's name inside its cap, across and down.
constexpr float neutralCapPadX = 4.0f, neutralCapPadY = 1.0f;
/// dp: between the caps of one chord, and between the chords of a merged hint.
constexpr float neutralPartGap = 2.0f, neutralChordGap = 4.0f;

/// The arrows from `skin`'s pack when it has them by a well-known name (Material's, Fluent's); looked up once per skin
/// (its list of names is long).
std::array<std::string_view, 4> arrowIconsOf(const Skin& skin) {
    static constexpr std::array<std::array<std::string_view, 2>, 4> arrows{{{"arrow_upward", "arrow_up"},
                                                                            {"arrow_downward", "arrow_down"},
                                                                            {"arrow_back", "arrow_left"},
                                                                            {"arrow_forward", "arrow_right"}}};
    static const Skin* cachedSkin = nullptr;
    static std::array<std::string_view, 4> cached{};
    if (cachedSkin != &skin) {
        cachedSkin = &skin;
        cached = {};
        const std::span<const std::string_view> names = skin.iconNames();
        for (std::size_t i = 0; i < arrows.size(); ++i)
            for (const std::string_view name : arrows[i])
                if (cached[i].empty() && std::ranges::find(names, name) != names.end()) cached[i] = name;
    }
    return cached;
}

} // namespace

KeycapStyle NeutralKeyHintsLook::style() const {
    const Scheme& s = widgets::scheme();
    const SkinTokens& tk = skin().tokens();
    const float density = tk.density > 0.0f ? tk.density : 1.0f;
    KeycapStyle k;
    k.keyStyle = TextStyle::LabelSmall;
    k.textStyle = TextStyle::BodySmall;
    k.keyText = s.onSurface;
    k.text = s.onSurfaceVariant;
    k.outline = s.outline;
    k.hover = tk.hoverFill;
    k.pressed = pressedFill(tk.hoverFill, tk.pressedAlphaScale);
    k.disabled = s.onSurface.withAlpha(0.38f);
    k.capPadX = dp(neutralCapPadX);
    k.capPadY = dp(neutralCapPadY);
    k.capStroke = tk.strokeWidth > 0 ? std::max(1.0f, std::round(dp(tk.strokeWidth))) : 1.0f;
    k.partGap = dp(neutralPartGap);
    k.chordGap = dp(neutralChordGap);
    const float capH = draw::measure(k.keyStyle, "Ag").y + 2.0f * k.capPadY;
    k.capRadius = std::min(dp(tk.controlRadius), capH * 0.25f);
    k.metrics = {.rowHeight = std::round(std::max(dp(tk.compactHeight * density), capH + dp(tk.gap) * 0.5f)),
                 .padX = std::round(dp(tk.gap * density)),
                 .keyGap = std::round(dp(tk.gap * density) * 0.75f)};
    k.hoverRadius = std::min(dp(tk.controlRadius), k.metrics.rowHeight * 0.5f);
    k.arrowIcons = arrowIconsOf(skin());
    return k;
}

const NeutralKeyHintsLook& neutralKeyHintsLook() {
    static const NeutralKeyHintsLook look;
    return look;
}

const KeyHintsLook& keyHintsLook() { return lookOf<KeyHintsLook>(featureName, neutralKeyHintsLook()); }

const KeyHintsLook& keyHintsLookOf(std::string_view skin) {
    const auto* look = dynamic_cast<const KeyHintsLook*>(resolveLook(featureName, skin).look);
    return look ? *look : neutralKeyHintsLook();
}

} // namespace imlui::keyhints
