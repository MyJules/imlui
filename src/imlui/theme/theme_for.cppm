// A theme's starting values from its design: the seed, the color roles and raw ImGui colors of the design's mode
// sections (Design::both, light, dark), its default mode, shape scale and spacing. The Lua theme table
// (imlui.lua.theme_table) starts from them before it reads the theme's own values; themeFor() makes a whole Theme from
// them for C++. Apart from imlui.theme.theme because the colors are color specs (imlui.theme.color_spec imports the
// theme).
export module imlui.theme.theme_for;

import std;

import imlui.color;
import imlui.theme.color_spec;
import imlui.theme.scheme;
import imlui.theme.style_fields;
import imlui.theme.system_colors;
import imlui.theme.theme;

export namespace imlui {

/// A theme with design `design` (registered: its own parts; else the default design's) in `dark` or light mode,
/// made from its starting values as a Lua `theme { design = <design>, dark = <dark> }` is: its seed, the scheme it
/// generates with the design's roles over it, its raw ImGui colors, its shape scale and spacing.
[[nodiscard]] Theme themeFor(std::string_view design, bool dark);

/// The seed `design` gives a theme in `dark` or light mode: its mode section's, else the one of both modes; a role
/// resolves against the theme in effect. Nothing when it names none (or a spec that isn't a color).
[[nodiscard]] std::optional<Color> designSeed(const Design& design, bool dark);

/// The mode a design gives a theme with no `dark` of its own.
struct DesignDark {
    bool dark = true;
    bool system = false; ///< `dark` is the OS's mode (`systemDark` given, else dark): the theme follows it
};
/// The mode `design` gives a theme with no `dark` of its own (Design::mode); `systemDark` is the OS's mode, when it
/// says. Nothing: the design has no default mode.
[[nodiscard]] std::optional<DesignDark> designDark(const Design& design, std::optional<bool> systemDark);

/// The shape scale and spacing of `t`'s design, where it has them, set on `t` (before the theme's own).
void applyDesignMetrics(Theme& t);

/// The color roles, then the raw ImGui colors, of `t`'s design in `t`'s mode (both modes', then the mode's), applied
/// to `t.scheme` and added to `t.imguiColors`, each spec resolved against `generated` (the scheme `t`'s seed and mode
/// generate, before any override). Specs that aren't colors and unknown names are skipped (a Lua design checked them
/// when it was registered).
void applyDesignColors(Theme& t, const Scheme& generated);

/// How a theme chooses high contrast (theme { highContrast = ... }).
enum class ContrastChoice {
    System, ///< when the OS has it on
    On,
    Off,
};
/// Makes `t` a high-contrast theme when `choice` says so, with the OS's contrast colors, else contrastColors(): its
/// scheme, mode and seed are theirs, and the colors it had (roles, raw ImGui colors, color tokens) don't apply. Called
/// last, after the theme's own values.
void applyContrast(Theme& t, ContrastChoice choice);

/// The theme of an app that sets none: the default design's own (themeFor()), in the mode it has (dark when it has
/// none), in high contrast when the OS has it on.
[[nodiscard]] Theme defaultTheme();

} // namespace imlui

module :private;

namespace imlui {

namespace {

const DesignSection& modeSection(const Design& design, bool dark) { return dark ? design.dark : design.light; }

} // namespace

std::optional<Color> designSeed(const Design& design, bool dark) {
    const std::string& spec = modeSection(design, dark).seed.empty() ? design.both.seed : modeSection(design, dark).seed;
    if (spec.empty()) return std::nullopt;
    return resolveColor(spec, theme().scheme);
}

std::optional<DesignDark> designDark(const Design& design, std::optional<bool> systemDark) {
    if (!design.mode) return std::nullopt;
    switch (*design.mode) {
    case DesignMode::Light: return DesignDark{.dark = false};
    case DesignMode::Dark: return DesignDark{.dark = true};
    case DesignMode::System: return DesignDark{.dark = systemDark.value_or(true), .system = true};
    }
    return std::nullopt;
}

void applyDesignMetrics(Theme& t) {
    const Design& design = designFor(t.design);
    if (design.shape) t.shape = *design.shape;
    if (design.spacing) t.spacing = *design.spacing;
}

void applyDesignColors(Theme& t, const Scheme& generated) {
    const Design& design = designFor(t.design);
    for (const DesignSection* colors : {&design.both, &modeSection(design, t.dark)}) {
        for (const auto& [role, spec] : colors->roles)
            if (Color* target = findRole(t.scheme, role))
                if (const std::optional<Color> c = resolveColor(spec, generated)) *target = *c;
    }
    for (const DesignSection* colors : {&design.both, &modeSection(design, t.dark)}) {
        for (const auto& [name, spec] : colors->imgui)
            if (const int index = imguiColorIndex(name); index >= 0)
                if (const std::optional<Color> c = resolveColor(spec, generated)) t.imguiColors.emplace_back(index, *c);
    }
}

void applyContrast(Theme& t, ContrastChoice choice) {
    const SystemColors& system = systemColors();
    t.systemContrast = choice == ContrastChoice::System;
    t.contrast.reset();
    if (choice == ContrastChoice::Off || (choice == ContrastChoice::System && system.highContrast != true)) return;
    t.contrast = system.contrast.value_or(contrastColors(t.dark));
    t.dark = isDarkContrast(*t.contrast);
    t.scheme = schemeFromContrast(*t.contrast);
    t.seed = t.scheme.primary;
    t.dynamicPrimary.reset();
    t.imguiColors.clear();
    t.preset = ThemePreset::Design; // a stock ImGui style has colors of its own
}

Theme defaultTheme() {
    const DesignDark mode = designDark(designFor(defaultDesign()), systemColors().dark).value_or(DesignDark{});
    Theme t = themeFor({}, mode.dark);
    t.systemDark = mode.system;
    applyContrast(t, ContrastChoice::System);
    return t;
}

Theme themeFor(std::string_view design, bool dark) {
    Theme t;
    t.design = design.empty() ? std::string{defaultDesign()} : std::string{design};
    t.dark = dark;
    applyDesignMetrics(t);
    if (const std::optional<Color> seed = designSeed(designFor(t.design), dark)) t.seed = *seed;
    t.scheme = generateScheme(t.seed, t.dark);
    const Scheme generated = t.scheme;
    applyDesignColors(t, generated);
    return t;
}

} // namespace imlui
