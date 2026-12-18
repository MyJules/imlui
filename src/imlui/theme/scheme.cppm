// Scheme: the Material 3 color roles, with success and warning beside error, and their generation from a seed color or
// from the system's palettes (Android's dynamic color).
export module imlui.theme.scheme;

import std;

import imlui.color;
import imlui.color.oklch;
import imlui.color.tonal_palette;
import imlui.theme.system_colors;

export namespace imlui {

struct Scheme {
    Color primary, onPrimary, primaryContainer, onPrimaryContainer;
    Color secondary, onSecondary, secondaryContainer, onSecondaryContainer;
    Color tertiary, onTertiary, tertiaryContainer, onTertiaryContainer;
    Color error, onError, errorContainer, onErrorContainer;
    /// Status colors Material 3 has no roles for, modeled on error's: what went well (green) and what needs a look
    /// (amber). Generated as Material's custom colors are, harmonized with the primary color.
    Color success, onSuccess, successContainer, onSuccessContainer;
    Color warning, onWarning, warningContainer, onWarningContainer;
    Color surface, onSurface, surfaceVariant, onSurfaceVariant;
    Color surfaceDim, surfaceBright;
    Color surfaceContainerLowest, surfaceContainerLow, surfaceContainer;
    Color surfaceContainerHigh, surfaceContainerHighest;
    Color outline, outlineVariant;
    Color inverseSurface, inverseOnSurface, inversePrimary;
    Color scrim, shadow;
};

/// A color role's name and its Scheme member.
struct RoleEntry {
    std::string_view name;
    Color Scheme::* member;
};

/// All color roles, in declaration order.
[[nodiscard]] std::span<const RoleEntry> roles();

/// The role named `name` ("primary", "onSurface", ...), or nullptr.
Color* findRole(Scheme& s, std::string_view name);
const Color* findRole(const Scheme& s, std::string_view name);

/// Below this OKLCH chroma a seed is a grey (its hue is rounding noise).
inline constexpr float achromaticChroma = 1e-4f;

/// Generates a full Material 3 scheme from a seed color. A grey seed (chroma below achromaticChroma) gives a grey
/// scheme: every role but the error, success and warning ones is neutral. The last few results are cached (per thread).
Scheme generateScheme(Color seed, bool dark);

/// The Material 3 scheme of Android's dynamic color: the roles take the same tones as generateScheme()'s, from the
/// system palettes (primary from accent1, secondary accent2, tertiary accent3, the surfaces neutral1, the variants
/// and outlines neutral2), as Material's DynamicColors does. The error roles keep generateScheme()'s error palette:
/// the system has none; the success and warning roles are generateScheme()'s too, harmonized with accent1.
Scheme schemeFromPalettes(const SystemPalettes& palettes, bool dark);

/// The scheme of a high-contrast theme: `c.window` behind everything (a container is told from it by a tint of the text
/// and its outline), `c.text` on it and for every outline, `c.highlight` for every accent and, as a tint, every container (what is
/// selected). An accent too close to the
/// window (below 3:1) is the text color instead. The error, success and warning roles keep their red, green and amber only
/// where it can be read (7:1).
Scheme schemeFromContrast(const ContrastColors& c);
/// Whether `c`'s window is dark, so the scheme is a dark one.
[[nodiscard]] bool isDarkContrast(const ContrastColors& c);

} // namespace imlui

module :private;

namespace imlui {

namespace {

constexpr std::array roleTable = {
    RoleEntry{"primary", &Scheme::primary},
    RoleEntry{"onPrimary", &Scheme::onPrimary},
    RoleEntry{"primaryContainer", &Scheme::primaryContainer},
    RoleEntry{"onPrimaryContainer", &Scheme::onPrimaryContainer},
    RoleEntry{"secondary", &Scheme::secondary},
    RoleEntry{"onSecondary", &Scheme::onSecondary},
    RoleEntry{"secondaryContainer", &Scheme::secondaryContainer},
    RoleEntry{"onSecondaryContainer", &Scheme::onSecondaryContainer},
    RoleEntry{"tertiary", &Scheme::tertiary},
    RoleEntry{"onTertiary", &Scheme::onTertiary},
    RoleEntry{"tertiaryContainer", &Scheme::tertiaryContainer},
    RoleEntry{"onTertiaryContainer", &Scheme::onTertiaryContainer},
    RoleEntry{"error", &Scheme::error},
    RoleEntry{"onError", &Scheme::onError},
    RoleEntry{"errorContainer", &Scheme::errorContainer},
    RoleEntry{"onErrorContainer", &Scheme::onErrorContainer},
    RoleEntry{"success", &Scheme::success},
    RoleEntry{"onSuccess", &Scheme::onSuccess},
    RoleEntry{"successContainer", &Scheme::successContainer},
    RoleEntry{"onSuccessContainer", &Scheme::onSuccessContainer},
    RoleEntry{"warning", &Scheme::warning},
    RoleEntry{"onWarning", &Scheme::onWarning},
    RoleEntry{"warningContainer", &Scheme::warningContainer},
    RoleEntry{"onWarningContainer", &Scheme::onWarningContainer},
    RoleEntry{"surface", &Scheme::surface},
    RoleEntry{"onSurface", &Scheme::onSurface},
    RoleEntry{"surfaceVariant", &Scheme::surfaceVariant},
    RoleEntry{"onSurfaceVariant", &Scheme::onSurfaceVariant},
    RoleEntry{"surfaceDim", &Scheme::surfaceDim},
    RoleEntry{"surfaceBright", &Scheme::surfaceBright},
    RoleEntry{"surfaceContainerLowest", &Scheme::surfaceContainerLowest},
    RoleEntry{"surfaceContainerLow", &Scheme::surfaceContainerLow},
    RoleEntry{"surfaceContainer", &Scheme::surfaceContainer},
    RoleEntry{"surfaceContainerHigh", &Scheme::surfaceContainerHigh},
    RoleEntry{"surfaceContainerHighest", &Scheme::surfaceContainerHighest},
    RoleEntry{"outline", &Scheme::outline},
    RoleEntry{"outlineVariant", &Scheme::outlineVariant},
    RoleEntry{"inverseSurface", &Scheme::inverseSurface},
    RoleEntry{"inverseOnSurface", &Scheme::inverseOnSurface},
    RoleEntry{"inversePrimary", &Scheme::inversePrimary},
    RoleEntry{"scrim", &Scheme::scrim},
    RoleEntry{"shadow", &Scheme::shadow},
};

/// roleTable by name, for findRole()'s binary search (it runs for every role name a color string resolves).
constexpr auto rolesByName = [] {
    auto sorted = roleTable;
    std::ranges::sort(sorted, {}, &RoleEntry::name);
    return sorted;
}();

/// generateScheme() without its caching.
Scheme makeScheme(Color seed, bool dark);

/// The error palette, the same for every scheme.
constexpr TonalPalette errorPalette{25.0f, 0.19f};

/// The success (green) and warning (amber) colors before harmonization: an OKLCH hue and chroma each.
constexpr TonalPalette successSource{145.0f, 0.14f};
constexpr TonalPalette warningSource{70.0f, 0.15f};

/// `source` harmonized with a primary color of hue `primaryHue` (nothing: a grey primary, no hue to turn toward), as
/// Material's MaterialColors.harmonize does a custom color: its hue turned toward the primary's by half the
/// difference, at most 15 degrees, so a green stays a green but leans to the app's colors.
TonalPalette harmonized(TonalPalette source, std::optional<float> primaryHue);

/// The success and warning palettes of a scheme whose primary color has hue `primaryHue`.
struct StatusPalettes {
    TonalPalette success, warning;
};
StatusPalettes statusPalettes(std::optional<float> primaryHue);

/// The scheme of the M3 tones over five palettes (anything with tone(float) -> Color), the error one and `status`.
template <class Palette>
Scheme assignTones(const Palette& primary, const Palette& secondary, const Palette& tertiary, const Palette& neutral,
                   const Palette& neutralVariant, const StatusPalettes& status, bool dark);

} // namespace

std::span<const RoleEntry> roles() { return roleTable; }

Color* findRole(Scheme& s, std::string_view name) {
    const auto it = std::ranges::lower_bound(rolesByName, name, {}, &RoleEntry::name);
    if (it == rolesByName.end() || it->name != name) return nullptr;
    return &(s.*it->member);
}

const Color* findRole(const Scheme& s, std::string_view name) {
    return findRole(const_cast<Scheme&>(s), name);
}

Scheme generateScheme(Color seed, bool dark) {
    // A Theme generates its default scheme when it is made (every theme table, setTheme(), the tests), and the
    // tones' gamut search is the expensive part: the last few seeds are kept, per thread (a theme can be made off
    // the main thread).
    struct Cached {
        Color seed;
        bool dark;
        Scheme scheme;
    };
    thread_local std::array<std::optional<Cached>, 4> cache;
    thread_local std::size_t next = 0;
    for (const auto& c : cache)
        if (c && c->seed == seed && c->dark == dark) return c->scheme;
    cache[next] = Cached{seed, dark, makeScheme(seed, dark)};
    const Scheme& made = cache[next]->scheme;
    next = (next + 1) % cache.size();
    return made;
}

namespace {

Scheme makeScheme(Color seed, bool dark) {
    Oklch o = toOklch(seed);
    // A grey has no hue: its chroma is rounding noise (about 1e-7; an 8-bit color one step off grey has 1e-3), and so
    // is the angle atan2 makes of it. A grey seed gives a grey scheme (only the error roles keep their color).
    const float tint = o.c < achromaticChroma ? 0.0f : 1.0f;
    if (tint == 0.0f) o.h = 0.0f;
    float c = o.c < 0.12f ? 0.12f : (o.c > 0.22f ? 0.22f : o.c);
    TonalPalette primary{o.h, c * tint};
    TonalPalette secondary{o.h, 0.045f * tint};
    TonalPalette tertiary{o.h + 60.0f >= 360.0f ? o.h - 300.0f : o.h + 60.0f, 0.07f * tint};
    TonalPalette neutral{o.h, 0.008f * tint};
    TonalPalette neutralVariant{o.h, 0.018f * tint};
    const StatusPalettes status = statusPalettes(tint == 0.0f ? std::nullopt : std::optional<float>{o.h});
    return assignTones(primary, secondary, tertiary, neutral, neutralVariant, status, dark);
}

TonalPalette harmonized(TonalPalette source, std::optional<float> primaryHue) {
    if (!primaryHue) return source;
    // The signed difference from the source's hue to the primary's, in -180..180.
    float difference = std::fmod(*primaryHue - source.hue, 360.0f);
    if (difference > 180.0f) difference -= 360.0f;
    if (difference < -180.0f) difference += 360.0f;
    const float turn = std::min(std::abs(difference) * 0.5f, 15.0f);
    float hue = source.hue + (difference < 0.0f ? -turn : turn);
    if (hue < 0.0f) hue += 360.0f;
    if (hue >= 360.0f) hue -= 360.0f;
    return {hue, source.chroma};
}

StatusPalettes statusPalettes(std::optional<float> primaryHue) {
    return {harmonized(successSource, primaryHue), harmonized(warningSource, primaryHue)};
}

template <class Palette>
Scheme assignTones(const Palette& primary, const Palette& secondary, const Palette& tertiary, const Palette& neutral,
                   const Palette& neutralVariant, const StatusPalettes& status, bool dark) {
    Scheme s{};
    auto assign = [&](const auto& p, Color& base, Color& on, Color& cont, Color& onCont) {
        base = p.tone(dark ? 80 : 40);
        on = p.tone(dark ? 20 : 100);
        cont = p.tone(dark ? 30 : 90);
        onCont = p.tone(dark ? 90 : 10);
    };
    assign(primary, s.primary, s.onPrimary, s.primaryContainer, s.onPrimaryContainer);
    assign(secondary, s.secondary, s.onSecondary, s.secondaryContainer, s.onSecondaryContainer);
    assign(tertiary, s.tertiary, s.onTertiary, s.tertiaryContainer, s.onTertiaryContainer);
    assign(errorPalette, s.error, s.onError, s.errorContainer, s.onErrorContainer);
    assign(status.success, s.success, s.onSuccess, s.successContainer, s.onSuccessContainer);
    assign(status.warning, s.warning, s.onWarning, s.warningContainer, s.onWarningContainer);

    const Palette& n = neutral;
    const Palette& nv = neutralVariant;
    if (dark) {
        s.surface = n.tone(6);            s.onSurface = n.tone(90);
        s.surfaceVariant = nv.tone(30);   s.onSurfaceVariant = nv.tone(80);
        s.surfaceDim = n.tone(6);         s.surfaceBright = n.tone(24);
        s.surfaceContainerLowest = n.tone(4);
        s.surfaceContainerLow = n.tone(10);
        s.surfaceContainer = n.tone(12);
        s.surfaceContainerHigh = n.tone(17);
        s.surfaceContainerHighest = n.tone(22);
        s.outline = nv.tone(60);          s.outlineVariant = nv.tone(30);
        s.inverseSurface = n.tone(90);    s.inverseOnSurface = n.tone(20);
        s.inversePrimary = primary.tone(40);
    } else {
        s.surface = n.tone(98);           s.onSurface = n.tone(10);
        s.surfaceVariant = nv.tone(90);   s.onSurfaceVariant = nv.tone(30);
        s.surfaceDim = n.tone(87);        s.surfaceBright = n.tone(98);
        s.surfaceContainerLowest = n.tone(100);
        s.surfaceContainerLow = n.tone(96);
        s.surfaceContainer = n.tone(94);
        s.surfaceContainerHigh = n.tone(92);
        s.surfaceContainerHighest = n.tone(90);
        s.outline = nv.tone(50);          s.outlineVariant = nv.tone(80);
        s.inverseSurface = n.tone(20);    s.inverseOnSurface = n.tone(95);
        s.inversePrimary = primary.tone(80);
    }
    s.scrim = {0, 0, 0, 1};
    s.shadow = {0, 0, 0, 1};
    return s;
}

} // namespace

Scheme schemeFromPalettes(const SystemPalettes& palettes, bool dark) {
    // Harmonized with the system's primary color (accent1 at tone 40, light primary), as generateScheme() does with
    // its seed's.
    const Oklch primary = toOklch(palettes.accent1.tone(40));
    const StatusPalettes status =
        statusPalettes(primary.c < achromaticChroma ? std::nullopt : std::optional<float>{primary.h});
    return assignTones(palettes.accent1, palettes.accent2, palettes.accent3, palettes.neutral1, palettes.neutral2, status,
                       dark);
}

bool isDarkContrast(const ContrastColors& c) { return relativeLuminance(c.window) < relativeLuminance(c.text); }

Scheme schemeFromContrast(const ContrastColors& c) {
    const bool highlightShows = contrastRatio(c.highlight, c.window) >= 3.0f;
    const Color accent = highlightShows ? c.highlight : c.text;
    const Color onAccent = highlightShows ? c.highlightText : c.window;
    // The red, green and amber of generateScheme()'s error, success and warning palettes: light on a dark window, dark
    // on a light one; the text color where they can't be read on the window.
    const bool dark = isDarkContrast(c);
    const Scheme generated = generateScheme(accent, dark);
    const auto readable = [&](Color onDark, Color onLight) {
        const Color hue = dark ? onDark : onLight;
        return contrastRatio(hue, c.window) >= 7.0f ? hue : c.text;
    };
    const Color error = readable(generated.error, generated.onErrorContainer);
    const Color success = readable(generated.success, generated.onSuccessContainer);
    const Color warning = readable(generated.warning, generated.onWarningContainer);
    const auto tint = [&](float share) { return mix(c.window, c.text, share); };
    // Skins draw a selected row as a container, with the surface's text on it as well as its own, and may lay it on at
    // part of its opacity: so it is the window tinted as far as the text stays at 7:1 on it, and its text is `c.text`.
    const auto container = [&](Color color) {
        float share = 0.35f;
        while (share > 0.05f && contrastRatio(mix(c.window, color, share), c.text) < 7.0f)
            share -= 0.05f;
        return mix(c.window, color, share);
    };
    Scheme s;
    s.primary = s.secondary = s.tertiary = accent;
    s.onPrimary = s.onSecondary = s.onTertiary = onAccent;
    s.primaryContainer = s.secondaryContainer = s.tertiaryContainer = container(accent);
    s.onPrimaryContainer = s.onSecondaryContainer = s.onTertiaryContainer = c.text;
    s.error = error;
    s.onError = c.window;
    s.errorContainer = container(error);
    s.onErrorContainer = c.text;
    s.success = success;
    s.onSuccess = c.window;
    s.successContainer = container(success);
    s.onSuccessContainer = c.text;
    s.warning = warning;
    s.onWarning = c.window;
    s.warningContainer = container(warning);
    s.onWarningContainer = c.text;
    s.surface = s.surfaceDim = s.surfaceBright = s.surfaceContainerLowest = c.window;
    s.surfaceContainerLow = tint(0.04f);
    s.surfaceContainer = tint(0.07f);
    s.surfaceContainerHigh = tint(0.10f);
    s.surfaceContainerHighest = s.surfaceVariant = tint(0.13f);
    s.onSurface = s.onSurfaceVariant = s.outline = s.outlineVariant = c.text;
    s.inverseSurface = c.text;
    s.inverseOnSurface = s.inversePrimary = c.window;
    s.scrim = s.shadow = Color{0, 0, 0, 1};
    return s;
}

} // namespace imlui
