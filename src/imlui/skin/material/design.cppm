// The Material design: what the theme layer draws with under `theme { design = "material" }` (an imlui::Design), next
// to the skin that draws its controls (MaterialSkin). Material 3's tokens, #6750A4 as the default seed, Material 3's
// type scale, Roboto (the skin's own files), the icon pack "material" (Material Icons, by its own names) and the
// ImGui style the scheme and the tokens make. The skin's linked entry (imlui.skin.material.linked) registers it with
// MaterialSkin through registerSkin(name, design, factory), as Fluent's registers Fluent's and an app registers its
// own.
//
// Material is an add-on like Fluent (the CMake target imlui_skin_material): the library holds none of its data nor
// its controls (md::, this folder), only the Material 3 color roles of the theme's scheme, which every skin reads.
export module imlui.skin.material.design;

import std;

import imgui;
import imlui.color;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.typography;

export namespace imlui::material {

/// The design name the Material skin is registered under (`theme { design = "material" }`, Theme::design's default).
inline constexpr std::string_view designName = "material";

/// The seed of a Lua theme with the Material design and no `seed` of its own: Material 3's baseline purple, #6750A4.
inline constexpr Color seed{0x67 / 255.0f, 0x50 / 255.0f, 0xA4 / 255.0f, 1.0f};

/// The faces the Material design draws with: Roboto Regular and Medium, the skin's own files (resources.lua here, at
/// imlui:/fonts/). As the default design they are the font library's built-in faces too (setBuiltinFaces()): what text
/// draws with before the first theme. A face a theme sets in `fonts` wins.
inline constexpr std::string_view regularFont = "imlui:/fonts/Roboto-Regular.ttf";
inline constexpr std::string_view mediumFont = "imlui:/fonts/Roboto-Medium.ttf";
/// What they draw the arrows with (←, →, ↑, ↓, ↔, ↵ and so on), from Inter at the same weights: Roboto has two, up and
/// down, and narrow, so they come from here too (setFaceCompanions(); tools/fonts/subset_inter_arrows.py makes the
/// files).
inline constexpr std::string_view regularArrows = "imlui:/fonts/Inter-Arrows-Roboto-Regular.ttf";
inline constexpr std::string_view mediumArrows = "imlui:/fonts/Inter-Arrows-Roboto-Medium.ttf";

/// Material 3's metrics, the Material skin's defaults: 40dp buttons with full pill corners (radius 20), 28dp dialog
/// corners, 24dp button padding, 18dp icons, a 3dp focus ring 2dp out (md::tokens() explains how the widgets map them).
[[nodiscard]] SkinTokens tokens();
/// The tokens MaterialSkin draws with under `t`: tokensUnder(t) with `t.tokens` applied (designTokens(t) under the
/// Material design).
[[nodiscard]] SkinTokens tokensFor(const Theme& t);
/// tokens() under `t`: the overlay radius of `t.shape.extraLarge`, and the selection, hover and pressed fills of its
/// scheme, the hover and pressed ones at its look's hoverOpacity and pressedOpacity: the design's Design::tokens, and
/// the start of a design built on Material's (the terminal's), so its neutral looks follow those opacities too.
[[nodiscard]] SkinTokens tokensUnder(const Theme& t);

/// The tokens the Material skin declares beyond the shared ones (its TokenSchema): Material 3's state-layer opacities,
/// its disabled opacities and the press ripple. The defaults are Material 3's.
struct MaterialLook {
    float hoverOpacity = 0.08f;             ///< the state layer over a hovered control
    float focusOpacity = 0.10f;             ///< the state layer over a control with the keyboard focus
    float pressedOpacity = 0.10f;           ///< the state layer (the ripple) over a pressed control
    float disabledContentOpacity = 0.38f;   ///< a disabled control's text, icons and marks: onSurface at this
    float disabledContainerOpacity = 0.12f; ///< a disabled control's container and outline: onSurface at this
    bool ripple = true;                     ///< a press spreads as a ripple; false: the pressed layer at once
    float rippleDuration = 0.225f;          ///< seconds a ripple takes to spread

    friend bool operator==(const MaterialLook&, const MaterialLook&) = default;
};

/// Material's TokenSchema (Design::skinTokens of the Material design and of every design built on it): MaterialLook's
/// fields by name.
[[nodiscard]] const TokenSchema& tokenSchema();
/// The MaterialLook of `t`: Material's, with the design's and the theme's tokens over it (resolveSkinTokens(t)).
[[nodiscard]] MaterialLook lookFor(const Theme& t);
/// lookFor(theme()), made again when the theme changed (themeGeneration()): MaterialSkin::look()'s default.
[[nodiscard]] const MaterialLook& themeLook();

/// Material 3's type scale (Roboto: Regular for display, headline and body, Medium for titles and labels).
[[nodiscard]] const TypeScale& typeScale();

/// Material's ImGui style (Design::imguiStyle): applySchemeStyle(), then designTokens(t) over its geometry. A design
/// building on Material's raw ImGui look (the test skin "flat") calls it from its own.
void applyImGuiStyle(const Theme& t, ImGuiStyle& st);

/// The whole design, as registerSkin() / registerDesign() take it.
[[nodiscard]] Design design();

} // namespace imlui::material

module :private;

namespace imlui::material {

namespace {

/// Material 3 type scale (Roboto: Regular for display/headline/body, Medium for titles/labels), with its line heights.
constexpr TypeScale textStyles = {{
    {"displayLarge", 57, Weight::Regular, 64},
    {"displayMedium", 45, Weight::Regular, 52},
    {"displaySmall", 36, Weight::Regular, 44},
    {"headlineLarge", 32, Weight::Regular, 40},
    {"headlineMedium", 28, Weight::Regular, 36},
    {"headlineSmall", 24, Weight::Regular, 32},
    {"titleLarge", 22, Weight::Regular, 28},
    {"titleMedium", 16, Weight::Medium, 24},
    {"titleSmall", 14, Weight::Medium, 20},
    {"bodyLarge", 16, Weight::Regular, 24},
    {"bodyMedium", 14, Weight::Regular, 20},
    {"bodySmall", 12, Weight::Regular, 16},
    {"labelLarge", 14, Weight::Medium, 20},
    {"labelMedium", 12, Weight::Medium, 16},
    {"labelSmall", 11, Weight::Medium, 16},
}};

constexpr std::array<TokenField<MaterialLook>, 7> materialLookFields{
    tokenField<&MaterialLook::hoverOpacity>({.name = "hoverOpacity",
                                             .doc = "The state layer's opacity over a hovered control (Material 3: "
                                                    "0.08).",
                                             .min = 0.0f,
                                             .max = 1.0f}),
    tokenField<&MaterialLook::focusOpacity>({.name = "focusOpacity",
                                             .doc = "The state layer's opacity over a control with the keyboard focus "
                                                    "(0.10).",
                                             .min = 0.0f,
                                             .max = 1.0f}),
    tokenField<&MaterialLook::pressedOpacity>({.name = "pressedOpacity",
                                               .doc = "The opacity of the ripple (the pressed state layer) over a "
                                                      "pressed control (0.10).",
                                               .min = 0.0f,
                                               .max = 1.0f}),
    tokenField<&MaterialLook::disabledContentOpacity>(
        {.name = "disabledContentOpacity",
         .doc = "The opacity of a disabled control's text, icons and marks, in onSurface (0.38).",
         .min = 0.0f,
         .max = 1.0f}),
    tokenField<&MaterialLook::disabledContainerOpacity>(
        {.name = "disabledContainerOpacity",
         .doc = "The opacity of a disabled control's container and outline, in onSurface (0.12).",
         .min = 0.0f,
         .max = 1.0f}),
    tokenField<&MaterialLook::ripple>({.name = "ripple",
                                       .kind = TokenKind::Bool,
                                       .doc = "Whether a press spreads as a ripple from where it went down; false: the "
                                              "pressed state layer covers the control at once."}),
    tokenField<&MaterialLook::rippleDuration>({.name = "rippleDuration",
                                               .doc = "How long a ripple takes to spread over its control, seconds "
                                                      "(0.225).",
                                               .min = 0.01f,
                                               .max = 2.0f}),
};

constexpr std::array<TokenSpec, materialLookFields.size()> materialLookSpecs = tokenSpecs(materialLookFields);

const TokenSchema materialTokenSchema{
    .skin = designName,
    .specs = materialLookSpecs,
    .defaults = [](const Theme&) { return readTokenValues<MaterialLook>(MaterialLook{}, materialLookFields); },
};

} // namespace

// The selection and hover fills of a list (secondaryContainer, its content onSecondaryContainer, an onSurface state
// layer at the look's hoverOpacity, pressed at its pressedOpacity), so the neutral looks' rows press and hover as
// Material's controls do. Pressed is pressedOpacity / hoverOpacity times the hover layer's alpha as drawn (8 bits), the
// pixel a pressed row always had (25 of 255 by default, not 0.10's 26).
SkinTokens tokensUnder(const Theme& t) {
    SkinTokens base = tokens();
    base.overlayRadius = t.shape.extraLarge;
    const MaterialLook look = lookFor(t);
    base.hoverFill = t.scheme.onSurface.withAlpha(look.hoverOpacity);
    const float hoverDrawn = static_cast<float>(static_cast<int>(look.hoverOpacity * 255.0f + 0.5f)) / 255.0f;
    base.pressedFill = t.scheme.onSurface.withAlpha(
        look.hoverOpacity > 0.0f ? std::min(hoverDrawn * look.pressedOpacity / look.hoverOpacity, 1.0f)
                                 : look.pressedOpacity);
    return schemeTokenColors(base, t.scheme);
}

SkinTokens tokens() {
    SkinTokens t;
    t.controlHeight = 40.0f;
    t.compactHeight = 32.0f;
    t.controlRadius = 20.0f;
    t.overlayRadius = 28.0f;
    t.strokeWidth = 1.0f;
    t.focusStrokeWidth = 3.0f;
    t.focusOffset = 2.0f;
    t.inputUnderline = true;
    t.inputUnderlineWidth = 2.0f;
    t.buttonFill = ButtonFill::Filled;
    t.paddingX = 24.0f;
    t.gap = 8.0f;
    t.iconSize = 18.0f;
    t.submenuGap = 4.0f;
    t.density = 1.0f;
    return t;
}

SkinTokens tokensFor(const Theme& t) { return applyTokenOverrides(tokensUnder(t), t.tokens, t.scheme); }

const TokenSchema& tokenSchema() { return materialTokenSchema; }

MaterialLook lookFor(const Theme& t) {
    MaterialLook look;
    if (designFor(t.design).skinTokens == &materialTokenSchema)
        applyResolved<MaterialLook>(look, materialLookFields, resolveSkinTokens(t));
    return look;
}

const MaterialLook& themeLook() {
    static MaterialLook look;
    static std::uint64_t generation = std::numeric_limits<std::uint64_t>::max();
    if (generation != themeGeneration()) {
        generation = themeGeneration();
        look = MaterialLook{};
        // The theme in effect's values, resolved when it was applied.
        if (const SkinTokenValues v = skinTokenValues(); v.schema == &materialTokenSchema)
            applyResolved<MaterialLook>(look, materialLookFields, v.values);
    }
    return look;
}

const TypeScale& typeScale() { return textStyles; }

// The tokens the skin draws with (designTokens(), Skin::tokens()'s default) over applySchemeStyle()'s geometry. Each
// value is Material's relative to its token, as the md:: widgets' metrics are (a padding scales with paddingX,
// Material's 24dp being 1; a height moves with controlHeight), so with Material's tokens and no overrides the style is
// applySchemeStyle()'s exactly. The theme's `spacing` and `shape` still set the rest.
void applyImGuiStyle(const Theme& t, ImGuiStyle& st) {
    applySchemeStyle(t, st);
    const SkinTokens k = designTokens(t);
    const SkinTokens m = tokens();
    const float sp = t.spacing;
    const float d = k.density;
    const float padding = k.paddingX / m.paddingX * d;
    // ImGui's frame is as much taller or shorter than Material's as the control height is.
    st.FramePadding = {sp * 1.5f * padding, std::max(0.0f, sp + (k.controlHeight - m.controlHeight) * 0.5f) * d};
    st.CellPadding = {sp * padding, sp * 0.5f * d};
    st.ItemInnerSpacing.x = sp * (k.gap / m.gap) * d;
    // Full corners (controlRadius at least half of controlHeight, Material's 20 of 40, as md::controlRounding has it)
    // can't make a pill of every frame (a multi-line input, a list box): the frames, tabs and grabs keep the shape
    // scale's corners then. Below that they take controlRadius.
    if (k.controlRadius * 2.0f < k.controlHeight * d) {
        st.FrameRounding = k.controlRadius;
        st.TabRounding = k.controlRadius;
        st.GrabRounding = k.controlRadius;
    }
    // overlayRadius defaults to shape.extraLarge, the largest of the scale; below it, it caps the containers' corners.
    if (k.overlayRadius < t.shape.extraLarge) {
        st.WindowRounding = std::min(st.WindowRounding, k.overlayRadius);
        st.ChildRounding = std::min(st.ChildRounding, k.overlayRadius);
        st.PopupRounding = std::min(st.PopupRounding, k.overlayRadius);
    }
    // The lines Material draws (a child window's outline, the tab bar's and a SeparatorText's rule); the windows,
    // popups, frames and tabs it leaves without one stay without.
    st.ChildBorderSize = k.strokeWidth;
    st.TabBarBorderSize = k.strokeWidth;
    st.SeparatorTextBorderSize = k.strokeWidth;
}

Design design() {
    Design d;
    d.label = "Material";
    d.both.seed = toHex(seed);
    d.tokens = tokensUnder;
    d.skinTokens = &materialTokenSchema;
    d.typeScale = typeScale();
    d.fonts.regular = regularFont;
    d.fonts.medium = mediumFont;
    d.iconPack = "material"; // Material Icons Round: the pack imlui_icons_material (src/imlui/icons/material/)
    d.imguiStyle = applyImGuiStyle;
    return d;
}

} // namespace imlui::material
