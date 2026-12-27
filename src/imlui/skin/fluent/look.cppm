// What a Fluent control draws with: the Look (the skin's tokens and colors), the theme's defaults of both, the metrics
// in pixels and the text styles.
export module imlui.skin.fluent.look;

import std;

import imlui.skin.fluent.colors;
import imlui.skin.fluent.design;
import imlui.theme.dpi;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.typography;

export namespace imlui::fluent {

/// What a Fluent control draws with: the skin's tokens and colors. FluentSkin's forwards pass `look()`, so a subclass
/// that overrides tokens() or colors() restyles every Fluent control.
struct Look {
    const SkinTokens& tokens;
    const Colors& colors;
};

/// designTokens(theme()), made again when the theme changed (themeGeneration()): FluentSkin::tokens()'s default. The
/// theme's design's tokens (fluent::tokens() under "fluent", a design built on Fluent's with its own over them) with the
/// theme's `tokens` overrides.
[[nodiscard]] const SkinTokens& themeTokens();
/// colorsFor(theme()), made again when the theme changed: FluentSkin::colors()'s default.
[[nodiscard]] const Colors& themeColors();

// Metrics, in pixels (the tokens are dp). Heights, paddings and gaps include the density.

[[nodiscard]] float controlHeight(const Look& look);
[[nodiscard]] float compactHeight(const Look& look);
[[nodiscard]] float paddingX(const Look& look);
[[nodiscard]] float gap(const Look& look);
[[nodiscard]] float controlRadius(const Look& look);
[[nodiscard]] float overlayRadius(const Look& look);
/// The border width: whole pixels, at least 1 when the token isn't 0.
[[nodiscard]] float strokeWidth(const Look& look);
/// The border width of a floating surface (a dialog, a flyout, a sheet): strokeWidth(), at least 1, where
/// transparentStroke shows (in high contrast, or as a design sets it), else 0.
[[nodiscard]] float surfaceOutline(const Look& look);
/// The space between a menu and its submenu: whole pixels, no density.
[[nodiscard]] float submenuGap(const Look& look);
/// The icon size in dp, what draw::drawIcon takes.
[[nodiscard]] float iconSize(const Look& look);

/// Fluent's body text (14dp): control labels, menu items, list rows.
inline constexpr TextStyle bodyStyle = TextStyle::BodyMedium;
/// Fluent's caption (12dp): supporting and trailing text, an input's description, a shortcut, a rail label.
inline constexpr TextStyle captionStyle = TextStyle::BodySmall;
/// Fluent's body1Strong (14dp Semibold): button, toggle button and segment labels.
inline constexpr TextStyle strongStyle = TextStyle::LabelLarge;

} // namespace imlui::fluent

module :private;

namespace imlui::fluent {

namespace {

constexpr std::uint64_t never = std::numeric_limits<std::uint64_t>::max();

} // namespace

const SkinTokens& themeTokens() {
    static SkinTokens tokens;
    static std::uint64_t generation = never;
    if (generation != themeGeneration()) {
        generation = themeGeneration();
        tokens = designTokens(theme());
    }
    return tokens;
}

const Colors& themeColors() {
    static Colors colors;
    static std::uint64_t generation = never;
    if (generation != themeGeneration()) {
        generation = themeGeneration();
        colors = colorsFor(theme());
    }
    return colors;
}

float controlHeight(const Look& look) { return dp(look.tokens.controlHeight * look.tokens.density); }
float compactHeight(const Look& look) { return dp(look.tokens.compactHeight * look.tokens.density); }
float paddingX(const Look& look) { return dp(look.tokens.paddingX * look.tokens.density); }
float gap(const Look& look) { return dp(look.tokens.gap * look.tokens.density); }
float controlRadius(const Look& look) { return dp(look.tokens.controlRadius); }
float overlayRadius(const Look& look) { return dp(look.tokens.overlayRadius); }
float strokeWidth(const Look& look) {
    return look.tokens.strokeWidth > 0 ? std::max(1.0f, std::round(dp(look.tokens.strokeWidth))) : 0.0f;
}
float surfaceOutline(const Look& look) {
    return look.colors.transparentStroke.a > 0 ? std::max(1.0f, strokeWidth(look)) : 0.0f;
}
float submenuGap(const Look& look) { return std::round(dp(look.tokens.submenuGap)); }
float iconSize(const Look& look) { return look.tokens.iconSize; }

} // namespace imlui::fluent
