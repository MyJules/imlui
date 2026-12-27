// The skin tokens the Material widgets draw with, and their metrics in pixels.
//
// The md:: widgets read their metrics (control heights, paddings, the gap, icon size, stroke widths, the focus ring,
// the focused input indicator, the accent button fill, the control and overlay radii) from tokens(): the tokens of
// the innermost pushTokens() scope, else Material's (material::tokens(), imlui.skin.material.design:
// the md:: widgets are Material's controls). MaterialSkin pushes its tokens() around every md:: call it forwards, so a
// theme's `tokens` overrides (and a MaterialSkin subclass overriding tokens()) restyle the Material controls; a direct
// md:: call outside the skin draws with Material's defaults.
//
// Material's metrics are the defaults, expressed relative to the token they follow: a height is the token's plus an
// offset (a text field is controlHeight + 16dp, 56dp), a padding scales with paddingX (Material's 24dp is 1), so with
// the defaults every metric is exactly Material 3's.
//
// Material's own tokens (material::MaterialLook: the state-layer and disabled opacities, the ripple) go with the shared
// ones: a pushTokens() scope gives both, MaterialSkin its look() with its tokens(); look() reads them.
export module imlui.skin.material.tokens;

import std;

import imlui.color;
import imlui.skin.material.design;
import imlui.theme.dpi;
import imlui.theme.skin_tokens;
import imlui.theme.theme;

export namespace imlui::md {

/// The tokens the Material widgets draw with now: the innermost pushTokens()'s, else material::tokens().
[[nodiscard]] const SkinTokens& tokens();
/// Material's own tokens the Material widgets draw with now: the innermost pushTokens()'s, else Material 3's
/// (MaterialLook{}).
[[nodiscard]] const material::MaterialLook& look();
/// Makes `t` the tokens the Material widgets draw with until popTokens(), with `look` (default: the enclosing scope's
/// look()). Both must outlive the scope.
void pushTokens(const SkinTokens& t);
void pushTokens(const SkinTokens& t, const material::MaterialLook& look);
void popTokens();
/// How many pushTokens() scopes are open (MaterialSkin::scopeDepths()).
[[nodiscard]] std::size_t tokenDepth();
/// Closes the pushTokens() scopes down to `depth`: what a call that failed left open.
void restoreTokenDepth(std::size_t depth);

// Metrics in pixels (dp-scaled). Heights, paddings and gaps include the density; radii and strokes don't.

/// controlHeight + `extra` dp: a Material control's height (`extra`: what that control adds to the 40dp default).
[[nodiscard]] float controlHeight(float extra = 0.0f);
/// compactHeight + `extra` dp.
[[nodiscard]] float compactHeight(float extra = 0.0f);
/// A padding that is `materialDp` under Material's paddingX (24dp), scaled with paddingX.
[[nodiscard]] float controlPadding(float materialDp);
/// gap + `extra` dp.
[[nodiscard]] float controlGap(float extra = 0.0f);
/// iconSize, in dp (what drawIcon takes): the icons of buttons, chips and segmented buttons.
[[nodiscard]] float controlIconSize();
/// strokeWidth: the outline of outlined controls (0: none).
[[nodiscard]] float strokeWidth();
/// The outline, in pixels, of a surface Material tells from what is under it by its tone (a card, a dialog, a menu, a
/// sheet): 0, but in high contrast, whose surfaces are all nearly one color.
[[nodiscard]] float surfaceOutline();
/// The corner radius of a control `height` pixels high: controlRadius, or a full (pill) corner, half the height, when
/// controlRadius is at least half of controlHeight (Material's 20dp of 40dp), so a taller or shorter control stays a
/// pill.
[[nodiscard]] float controlRounding(float height);
/// overlayRadius: a dialog's corners.
[[nodiscard]] float overlayRadius();
/// The focus ring's stroke (focusStrokeWidth, whole pixels, at least 1 unless 0) and its distance outside the
/// control (focusOffset, whole pixels).
[[nodiscard]] float focusRingWidth();
[[nodiscard]] float focusRingOffset();
/// The space between a menu and its submenu (submenuGap, whole pixels).
[[nodiscard]] float submenuGap();
/// The width of a focused input's indicator (a filled field's underline, an outlined field's outline):
/// inputUnderlineWidth, or `rest` when inputUnderline is off.
[[nodiscard]] float focusedIndicatorWidth(float rest);

/// A disabled control's content color (onSurface at look().disabledContentOpacity) and its container's
/// (disabledContainerOpacity).
[[nodiscard]] Color disabledContent();
[[nodiscard]] Color disabledContainer();

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// A pushTokens() scope: its tokens and its look.
struct MaterialTokenScope {
    const SkinTokens* tokens;
    const material::MaterialLook* look;
};
std::vector<MaterialTokenScope> tokenStack; // main thread only, like all ImGui code

/// Material's paddingX, the scale of controlPadding().
constexpr float materialPaddingX = 24.0f;

} // namespace

const SkinTokens& tokens() {
    static const SkinTokens defaults = material::tokens();
    return tokenStack.empty() ? defaults : *tokenStack.back().tokens;
}

const material::MaterialLook& look() {
    static const material::MaterialLook defaults{};
    return tokenStack.empty() ? defaults : *tokenStack.back().look;
}

void pushTokens(const SkinTokens& t) { tokenStack.push_back({&t, &look()}); }
void pushTokens(const SkinTokens& t, const material::MaterialLook& l) { tokenStack.push_back({&t, &l}); }

void popTokens() {
    if (!tokenStack.empty()) tokenStack.pop_back();
}

std::size_t tokenDepth() { return tokenStack.size(); }

void restoreTokenDepth(std::size_t depth) {
    if (tokenStack.size() > depth) tokenStack.resize(depth);
}

float controlHeight(float extra) {
    const SkinTokens& t = tokens();
    return dp((t.controlHeight + extra) * t.density);
}

float compactHeight(float extra) {
    const SkinTokens& t = tokens();
    return dp((t.compactHeight + extra) * t.density);
}

float controlPadding(float materialDp) {
    const SkinTokens& t = tokens();
    return dp(t.paddingX * materialDp / materialPaddingX * t.density);
}

float controlGap(float extra) {
    const SkinTokens& t = tokens();
    return dp((t.gap + extra) * t.density);
}

float controlIconSize() { return tokens().iconSize; }

float strokeWidth() { return dp(tokens().strokeWidth); }

float surfaceOutline() { return theme().contrast ? std::max(1.0f, dp(1)) : 0.0f; }

float controlRounding(float height) {
    const SkinTokens& t = tokens();
    if (t.controlRadius * 2.0f >= t.controlHeight * t.density) return height * 0.5f;
    return std::min(dp(t.controlRadius), height * 0.5f);
}

float overlayRadius() { return dp(tokens().overlayRadius); }

float focusRingWidth() {
    const float w = tokens().focusStrokeWidth;
    return w <= 0.0f ? 0.0f : std::max(1.0f, std::round(dp(w)));
}

float focusRingOffset() { return std::round(dp(tokens().focusOffset)); }

float submenuGap() { return std::round(dp(tokens().submenuGap)); }

float focusedIndicatorWidth(float rest) {
    const SkinTokens& t = tokens();
    return t.inputUnderline ? dp(t.inputUnderlineWidth) : rest;
}

Color disabledContent() {
    if (const auto& contrast = theme().contrast) return contrast->disabledText;
    return theme().scheme.onSurface.withAlpha(look().disabledContentOpacity);
}
Color disabledContainer() { return theme().scheme.onSurface.withAlpha(look().disabledContainerOpacity); }

} // namespace imlui::md
