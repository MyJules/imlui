// Tests for the system colors (imlui.theme.system_colors) and dynamic color: Android's palettes as stops
// (SystemPalette::tone, systemPalettesFrom), the M3 roles they map onto (schemeFromPalettes), the theme fields that
// follow them (dark = "system", dynamicColor) and the Lua API with injected system colors (native.injectSystemColors,
// ui.systemColors, a theme made again when they change).
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.color;
import imlui.color.oklch;
import imlui.color.tonal_palette;
import imlui.lua.errors;
import imlui.lua.theme_table;
import imlui.theme.scheme;
import imlui.theme.system_colors;
import imlui.theme.theme;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

/// A fake palette whose every stop is a color of its own, so a role shows which stop it took: red is the palette's
/// number / 8, green the stop's index / 16.
SystemPalette markedPalette(int palette) {
    SystemPalette p;
    for (std::size_t i = 0; i < p.stops.size(); ++i)
        p.stops[i] = {static_cast<float>(palette) / 8.0f, static_cast<float>(i) / 16.0f, 0.5f, 1.0f};
    return p;
}

SystemPalettes markedPalettes() {
    return {markedPalette(1), markedPalette(2), markedPalette(3), markedPalette(4), markedPalette(5)};
}

/// A realistic palette: the stops of a TonalPalette (one hue and chroma).
SystemPalette tonalStops(TonalPalette tonal) {
    SystemPalette p;
    for (std::size_t i = 0; i < p.stops.size(); ++i)
        p.stops[i] = tonal.tone(SystemPalette::stopTones[i]);
    return p;
}

SystemPalettes tonalPalettes(float hue) {
    return {tonalStops({hue, 0.15f}), tonalStops({hue, 0.05f}), tonalStops({hue + 60.0f, 0.07f}),
            tonalStops({hue, 0.008f}), tonalStops({hue, 0.018f})};
}

/// The index of `stop` (Android's name: 0, 10, 50, 100, ..., 1000) in SystemPalette::stops.
std::size_t at(int stop) {
    const auto it = std::ranges::find(SystemPalette::stopNames, stop);
    return static_cast<std::size_t>(it - SystemPalette::stopNames.begin());
}

bool near(Color a, Color b, float tolerance = 1.5f / 255.0f) {
    return std::abs(a.r - b.r) <= tolerance && std::abs(a.g - b.g) <= tolerance && std::abs(a.b - b.b) <= tolerance;
}

/// Resets the system colors around each test: they are process-wide.
class SystemColorsTest : public ::testing::Test {
protected:
    void SetUp() override {
        setSystemColors({});
        luaui::clearErrors();
    }
    void TearDown() override {
        setSystemColors({});
        luaui::clearErrors();
    }
};

} // namespace

TEST_F(SystemColorsTest, ToneIsTheStopAtAStopsTone) {
    const SystemPalette p = markedPalette(1);
    for (std::size_t i = 0; i < p.stops.size(); ++i)
        EXPECT_EQ(p.tone(SystemPalette::stopTones[i]), p.stops[i]) << "stop " << SystemPalette::stopNames[i];
}

TEST_F(SystemColorsTest, ToneBetweenStopsHasItsLightnessAndThePalettesHue) {
    const TonalPalette tonal{250.0f, 0.03f};
    const SystemPalette p = tonalStops(tonal);
    for (const float t : {98.0f, 96.0f, 94.0f, 92.0f, 87.0f, 24.0f, 22.0f, 17.0f, 12.0f, 6.0f, 4.0f}) {
        const Color c = p.tone(t);
        EXPECT_NEAR(toOklch(c).l, toneToOkL(t), 0.004f) << "tone " << t;
        EXPECT_TRUE(near(c, tonal.tone(t), 3.0f / 255.0f)) << "tone " << t << ": " << toHex(c) << " vs " << toHex(tonal.tone(t));
    }
    // Out of range and not finite: clamped, never NaN.
    EXPECT_EQ(p.tone(150.0f), p.stops[0]);
    EXPECT_EQ(p.tone(-5.0f), p.stops.back());
    EXPECT_EQ(p.tone(std::numeric_limits<float>::quiet_NaN()), p.stops.back());
}

TEST_F(SystemColorsTest, PalettesFromArgbInAndroidsOrder) {
    std::vector<std::uint32_t> argb(systemPaletteColors);
    for (std::size_t i = 0; i < argb.size(); ++i)
        argb[i] = 0xFF000000u | (static_cast<std::uint32_t>(i) << 16) | 0x0080u;
    const auto p = systemPalettesFrom(argb);
    ASSERT_TRUE(p);
    EXPECT_EQ(toHex(p->accent1.stops[0]), "#000080");
    EXPECT_EQ(toHex(p->accent2.stops[0]), "#0D0080");  // the 14th color
    EXPECT_EQ(toHex(p->neutral2.stops[12]), "#400080"); // the 65th
    // Not opaque: the alpha is dropped.
    argb[0] = 0x00FF0000u;
    EXPECT_EQ(systemPalettesFrom(argb)->accent1.stops[0], (Color{1, 0, 0, 1}));
    argb.pop_back();
    EXPECT_FALSE(systemPalettesFrom(argb));
    EXPECT_FALSE(systemPalettesFrom({}));
}

TEST_F(SystemColorsTest, SchemeTakesTheM3TonesFromThePalettes) {
    const SystemPalettes p = markedPalettes();
    const Scheme light = schemeFromPalettes(p, false);
    const Scheme dark = schemeFromPalettes(p, true);
    // primary, secondary, tertiary: accent1, accent2, accent3 at 40 / 100 / 90 / 10 light, 80 / 20 / 30 / 90 dark.
    const std::array accents{std::tuple{&p.accent1, &Scheme::primary, &Scheme::onPrimary, &Scheme::primaryContainer,
                                        &Scheme::onPrimaryContainer},
                             std::tuple{&p.accent2, &Scheme::secondary, &Scheme::onSecondary,
                                        &Scheme::secondaryContainer, &Scheme::onSecondaryContainer},
                             std::tuple{&p.accent3, &Scheme::tertiary, &Scheme::onTertiary, &Scheme::tertiaryContainer,
                                        &Scheme::onTertiaryContainer}};
    for (const auto& [palette, base, on, container, onContainer] : accents) {
        EXPECT_EQ(light.*base, palette->stops[at(600)]);
        EXPECT_EQ(light.*on, palette->stops[at(0)]);
        EXPECT_EQ(light.*container, palette->stops[at(100)]);
        EXPECT_EQ(light.*onContainer, palette->stops[at(900)]);
        EXPECT_EQ(dark.*base, palette->stops[at(200)]);
        EXPECT_EQ(dark.*on, palette->stops[at(800)]);
        EXPECT_EQ(dark.*container, palette->stops[at(700)]);
        EXPECT_EQ(dark.*onContainer, palette->stops[at(100)]);
    }
    // The neutrals: neutral1 for the surfaces, neutral2 for the variants and outlines.
    EXPECT_EQ(light.onSurface, p.neutral1.stops[at(900)]);
    EXPECT_EQ(light.surfaceContainerLowest, p.neutral1.stops[at(0)]);
    EXPECT_EQ(light.surfaceContainerHighest, p.neutral1.stops[at(100)]);
    EXPECT_EQ(light.inverseSurface, p.neutral1.stops[at(800)]);
    EXPECT_EQ(light.inverseOnSurface, p.neutral1.stops[at(50)]);
    EXPECT_EQ(light.surfaceVariant, p.neutral2.stops[at(100)]);
    EXPECT_EQ(light.onSurfaceVariant, p.neutral2.stops[at(700)]);
    EXPECT_EQ(light.outline, p.neutral2.stops[at(500)]);
    EXPECT_EQ(light.outlineVariant, p.neutral2.stops[at(200)]);
    EXPECT_EQ(light.inversePrimary, p.accent1.stops[at(200)]);
    EXPECT_EQ(dark.onSurface, p.neutral1.stops[at(100)]);
    EXPECT_EQ(dark.inverseSurface, p.neutral1.stops[at(100)]);
    EXPECT_EQ(dark.inverseOnSurface, p.neutral1.stops[at(800)]);
    EXPECT_EQ(dark.surfaceVariant, p.neutral2.stops[at(700)]);
    EXPECT_EQ(dark.onSurfaceVariant, p.neutral2.stops[at(200)]);
    EXPECT_EQ(dark.outline, p.neutral2.stops[at(400)]);
    EXPECT_EQ(dark.outlineVariant, p.neutral2.stops[at(700)]);
    EXPECT_EQ(dark.inversePrimary, p.accent1.stops[at(600)]);
    // The tones between stops (surface 98, 6, the containers): neutral1's, at their lightness.
    EXPECT_EQ(light.surface, p.neutral1.tone(98));
    EXPECT_EQ(light.surfaceContainer, p.neutral1.tone(94));
    EXPECT_EQ(dark.surface, p.neutral1.tone(6));
    EXPECT_EQ(dark.surfaceContainerHigh, p.neutral1.tone(17));
    // The error roles: the system has no error palette; generateScheme()'s, whatever the seed.
    const Scheme generated = generateScheme(Color{0.2f, 0.6f, 0.3f, 1.0f}, false);
    EXPECT_EQ(light.error, generated.error);
    EXPECT_EQ(light.onErrorContainer, generated.onErrorContainer);
    EXPECT_EQ(light.scrim, (Color{0, 0, 0, 1}));
}

TEST_F(SystemColorsTest, PalettesOfASeedsHueGiveCloseToItsScheme) {
    // Realistic palettes (the stops of TonalPalettes) give the roles generateScheme's own palettes would: the stops
    // where Android has them, the tones in between within rounding.
    const SystemPalettes p = tonalPalettes(150.0f);
    for (const bool dark : {false, true}) {
        const Scheme s = schemeFromPalettes(p, dark);
        const TonalPalette neutral{150.0f, 0.008f};
        constexpr float tolerance = 3.0f / 255.0f;
        EXPECT_TRUE(near(s.surface, neutral.tone(dark ? 6.0f : 98.0f), tolerance)) << toHex(s.surface);
        EXPECT_TRUE(near(s.surfaceContainerLow, neutral.tone(dark ? 10.0f : 96.0f), tolerance))
            << toHex(s.surfaceContainerLow);
        EXPECT_TRUE(near(s.surfaceDim, neutral.tone(dark ? 6.0f : 87.0f), tolerance)) << toHex(s.surfaceDim);
    }
}

TEST_F(SystemColorsTest, SetSystemColorsCountsChanges) {
    const std::uint64_t before = systemColorsGeneration();
    EXPECT_FALSE(setSystemColors({}));
    EXPECT_EQ(systemColorsGeneration(), before);
    EXPECT_TRUE(setSystemColors({.dark = false, .palettes = {}}));
    EXPECT_FALSE(setSystemColors({.dark = false, .palettes = {}}));
    EXPECT_TRUE(setSystemColors({.dark = false, .palettes = markedPalettes()}));
    EXPECT_EQ(systemColorsGeneration(), before + 2);
    EXPECT_EQ(systemColors().dark, false);
}

namespace {

/// The theme table test's parse(): runs `code`, which returns a theme table, and makes the Theme.
class SystemThemeTableTest : public SystemColorsTest {
protected:
    void SetUp() override {
        SystemColorsTest::SetUp();
        m_context = ImGui::CreateContext();
        m_state = lua::newstate();
        lua::openlibs(m_state);
    }
    void TearDown() override {
        lua::close(m_state);
        ImGui::DestroyContext(m_context);
        SystemColorsTest::TearDown();
    }
    Theme parse(std::string_view code) {
        EXPECT_EQ(lua::loadbuffer(m_state, code, "=theme"), lua::ok) << lua::tostring(m_state, -1);
        EXPECT_EQ(lua::pcall(m_state, 0, 1, 0), lua::ok) << lua::tostring(m_state, -1);
        Theme t = luaui::themeFromTable(m_state, -1);
        lua::pop(m_state);
        return t;
    }
    static bool hasError(std::string_view part) {
        return std::ranges::any_of(luaui::errors(), [&](const std::string& e) { return e.contains(part); });
    }

    ImGuiContext* m_context = nullptr;
    lua::State* m_state = nullptr;
};

} // namespace

TEST_F(SystemThemeTableTest, DarkSystemFollowsTheOsAndIsDarkWhenItDoesntSay) {
    Theme t = parse(R"(return { dark = "system" })");
    EXPECT_TRUE(t.systemDark);
    EXPECT_TRUE(t.dark); // unknown: dark, the default
    setSystemColors({.dark = false, .palettes = {}});
    t = parse(R"(return { dark = "system", seed = "#006A6A" })");
    EXPECT_FALSE(t.dark);
    EXPECT_EQ(t.scheme.primary, generateScheme(*parseHex("#006A6A"), false).primary);
    // A boolean ignores the OS.
    t = parse(R"(return { dark = true })");
    EXPECT_TRUE(t.dark);
    EXPECT_FALSE(t.systemDark);
    EXPECT_TRUE(luaui::errors().empty());
    // Another string is a mistake, not a truthy value.
    t = parse(R"(return { dark = "light" })");
    EXPECT_TRUE(t.dark);
    EXPECT_TRUE(hasError("theme.dark: expected a boolean or \"system\", got 'light'"));
}

TEST_F(SystemThemeTableTest, DynamicColorUsesThePalettesWhereTheOsHasThem) {
    // No palettes (a desktop, Android before 12): the seed's scheme.
    Theme t = parse(R"(return { dynamicColor = true, seed = "#006A6A", dark = false })");
    EXPECT_TRUE(t.dynamicColor);
    EXPECT_FALSE(t.dynamicPrimary);
    EXPECT_EQ(t.seed, *parseHex("#006A6A"));
    EXPECT_EQ(t.scheme.primary, generateScheme(t.seed, false).primary);

    const SystemPalettes p = tonalPalettes(30.0f);
    setSystemColors({.dark = true, .palettes = p});
    t = parse(R"(return { dynamicColor = true, seed = "#006A6A", dark = "system",
                          colors = { tertiary = "primary", error = "#FF0000" } })");
    EXPECT_TRUE(t.dark);
    EXPECT_EQ(t.seed, p.accent1.stops[at(600)]); // the system's primary
    const Scheme expected = schemeFromPalettes(p, true);
    EXPECT_EQ(t.scheme.primary, expected.primary);
    EXPECT_EQ(t.scheme.surface, expected.surface);
    EXPECT_EQ(t.dynamicPrimary, expected.primary);
    // Overrides still apply, their role names meaning the dynamic scheme.
    EXPECT_EQ(t.scheme.tertiary, expected.primary);
    EXPECT_EQ(t.scheme.error, *parseHex("#FF0000"));
    // Fluent's brand: the system's primary, or an overridden primary.
    t = parse(R"(return { design = "fluent", dynamicColor = true })");
    EXPECT_EQ(fluentBrandKey(t), p.accent1.stops[at(600)]);
    t = parse(R"(return { design = "fluent", dynamicColor = true, colors = { primary = "#123456" } })");
    EXPECT_EQ(fluentBrandKey(t), *parseHex("#123456"));
    // Off (the default): the seed, palettes or not.
    t = parse(R"(return { seed = "#006A6A" })");
    EXPECT_EQ(t.scheme.primary, generateScheme(*parseHex("#006A6A"), true).primary);
    EXPECT_TRUE(luaui::errors().empty());
    t = parse(R"(return { dynamicColor = "yes" })");
    EXPECT_FALSE(t.dynamicColor);
    EXPECT_TRUE(hasError("theme.dynamicColor: expected a boolean, got 'yes'"));
}

namespace {

/// The Lua side, in the headless harness.
class SystemColorsLuaTest : public SystemColorsTest {
protected:
    void TearDown() override {
        setTheme(Theme{});
        applyPendingTheme();
        SystemColorsTest::TearDown();
    }
    /// A frame, with the theme a script set applied first, as the Engine does (the tests' harness leaves it pending).
    void frame() {
        applyPendingTheme();
        m_h.renderFrame("root");
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]] .. ' (primary ' .. ui.scheme().primary .. ')')",
                                      condition)),
                  "");
    }
    /// A Lua table of `p` in ui.systemColors()'s shape.
    static std::string lua(const SystemPalettes& p) {
        std::string out = "{";
        const std::array palettes{std::pair{"accent1", &p.accent1}, std::pair{"accent2", &p.accent2},
                                  std::pair{"accent3", &p.accent3}, std::pair{"neutral1", &p.neutral1},
                                  std::pair{"neutral2", &p.neutral2}};
        for (const auto& [name, palette] : palettes) {
            out += std::format("{} = {{", name);
            for (std::size_t i = 0; i < palette->stops.size(); ++i)
                out += std::format("[{}] = '{}', ", SystemPalette::stopNames[i], toHex(palette->stops[i]));
            out += "}, ";
        }
        return out + "}";
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(SystemColorsLuaTest, AThemeThatFollowsTheSystemIsMadeAgainWhenItChanges) {
    // Injected as hex: the palettes the script sees are these, rounded to 8 bits.
    SystemPalettes p = tonalPalettes(300.0f);
    for (SystemPalette* palette : {&p.accent1, &p.accent2, &p.accent3, &p.neutral1, &p.neutral2})
        for (Color& stop : palette->stops)
            stop = *parseHex(toHex(stop));
    run(R"(root = Text { text = "x" }
           ui.theme { dark = "system", dynamicColor = true, seed = "#006A6A" })");
    frame();
    check("ui.isDark() == true"); // nothing known: dark
    check("ui.systemColors().dark == nil and ui.systemColors().palettes == nil");
    check(std::format("ui.scheme().primary == '{}'", toHex(generateScheme(*parseHex("#006A6A"), true).primary)));

    run(std::format("changed = native.injectSystemColors {{ dark = false, palettes = {} }}", lua(p)));
    check("changed == true");
    frame();
    check("ui.isDark() == false");
    check(std::format("ui.scheme().primary == '{}'", toHex(schemeFromPalettes(p, false).primary)));
    check(std::format("ui.scheme().surface == '{}'", toHex(schemeFromPalettes(p, false).surface)));
    check(std::format("ui.systemColors().palettes.accent1[600] == '{}'", toHex(p.accent1.stops[at(600)])));
    check("ui.systemColors().dark == false");
    // The same again: no change.
    check(std::format("native.injectSystemColors {{ dark = false, palettes = {} }} == false", lua(p)));

    // The OS turns dark; then the palettes go (no dynamic color any more): the seed again.
    run(std::format("native.injectSystemColors {{ dark = true, palettes = {} }}", lua(p)));
    frame();
    check("ui.isDark() == true");
    check(std::format("ui.scheme().primary == '{}'", toHex(schemeFromPalettes(p, true).primary)));
    run("native.injectSystemColors { dark = true }");
    frame();
    check(std::format("ui.scheme().primary == '{}'", toHex(generateScheme(*parseHex("#006A6A"), true).primary)));
}

TEST_F(SystemColorsLuaTest, AThemeThatDoesntFollowTheSystemStaysAndThemeStateFollowsToo) {
    run(R"(root = Text { text = "x" }
           ui.theme { dark = true, seed = "#006A6A" })");
    frame();
    const auto generation = themeGeneration();
    run("native.injectSystemColors { dark = false }");
    frame();
    EXPECT_EQ(themeGeneration(), generation); // not made again
    check("ui.isDark() == true");

    // A themeState with dark = "system": made again from its current values.
    run(R"(t = ui.themeState { dark = "system", seed = "#006A6A" })");
    frame();
    check("ui.isDark() == false");
    run("t.seed = '#8A2BE2'");
    run("native.injectSystemColors { dark = true }");
    frame();
    check("ui.isDark() == true");
    check(std::format("ui.scheme().primary == '{}'", toHex(generateScheme(*parseHex("#8A2BE2"), true).primary)));
}

TEST_F(SystemColorsLuaTest, InjectRejectsWhatIsntSystemColors) {
    EXPECT_NE(m_h.run("native.injectSystemColors(1)").find("injectSystemColors expects a table"), std::string::npos);
    EXPECT_NE(m_h.run("native.injectSystemColors { dark = 'yes' }").find("dark must be a boolean"), std::string::npos);
    EXPECT_NE(m_h.run("native.injectSystemColors { palettes = { accent1 = {} } }").find("palettes.accent1[0] must be"),
              std::string::npos);
    EXPECT_NE(m_h.run("native.injectSystemColors { palettes = {} }").find("palettes.accent1 must be a table"),
              std::string::npos);
    EXPECT_FALSE(systemColors().dark);
}
