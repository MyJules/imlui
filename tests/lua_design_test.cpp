// Designs from Lua (imlui.lua.design_table, `registerDesign(name, { base = ..., ... })`): every field is read into the
// Design, a theme naming the design starts from it with its own values winning (base design -> design's both modes ->
// design's mode section -> theme), the mode sections (`modes`) and the default mode (`dark`, "system" included), a
// design is a snapshot of its base and never its own ancestor, a Lua design can't take a C++ design's name and a C++
// skin registered later takes the Lua design's, every error message (a fatal one registers nothing, a field's is
// reported and skipped), schemeFor, designs() and tokensOf(), a design on Fluent keeps Fluent's skin instance and draws
// with its tokens, re-registering the design in effect applies the theme again, relative and system font names, and
// themeFor() in C++.
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.color;
import imlui.lua.design_table;
import imlui.lua.errors;
import imlui.lua.theme_table;
import imlui.resources;
import imlui.skin;
import imlui.theme.font_library;
import imlui.theme.icons;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.system_fonts;
import imlui.theme.system_colors;
import imlui.theme.theme;
import imlui.theme.theme_for;
import imlui.theme.typography;
import imlui.test.headless_frame;
import imlui.test.scoped_skins;
import imlui.test.memory_mount;

using namespace imlui;

namespace {

/// The "ocean" design of tests/designs/ocean.lua (the skin test kit checks it), every field a design takes but `dark`.
constexpr std::string_view oceanDesign = R"(registerDesign("ocean", {
    base = "material",
    label = "Ocean",
    seed = "#006874",
    colors = { tertiary = "#7A5BA6" },
    imgui = { TextSelectedBg = "primary/0.3" },
    modes = {
        light = { colors = { surface = "#F5FAFB" } },
        dark = { seed = "#4FD8EB", colors = { surface = "#0B1416" }, imgui = { WindowBg = "surface" } },
    },
    tokens = { controlRadius = 8, density = 0.95 },
    shape = { medium = 16 },
    spacing = 8,
    type = { bodyMedium = { size = 15, lineHeight = 22 }, labelLarge = { weight = "regular" } },
    fonts = { regular = "imlui:/fonts/Selawik-Regular.ttf", medium = "imlui:/fonts/Selawik-Semibold.ttf" },
    icons = { close = "material:close_fullscreen" },
    style = { ScrollbarRounding = 0 },
}))";

Color hex(std::string_view s) { return *parseHex(s); }

class LuaDesignTest : public ::testing::Test {
protected:
    LuaDesignTest() { luaui::clearErrors(); }
    ~LuaDesignTest() override {
        luaui::clearLuaDesigns();
        setSystemColors({});
        setTheme(Theme{});
        applyPendingTheme();
        luaui::clearErrors();
    }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    /// The error `code` raises ("" when none).
    std::string error(std::string_view code) { return m_h.run(code); }
    /// Applies the theme the script set, between frames, as the Engine does.
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }
    /// The errors reported since the last call, cleared.
    std::vector<std::string> reported() {
        std::vector<std::string> out = luaui::errors();
        luaui::clearErrors();
        return out;
    }
    /// Whether one of `errors` is `message` exactly.
    static bool has(const std::vector<std::string>& errors, std::string_view message) {
        return std::ranges::contains(errors, std::string{message});
    }
    /// Whether one of `errors` starts with `prefix`.
    static bool hasPrefix(const std::vector<std::string>& errors, std::string_view prefix) {
        return std::ranges::any_of(errors, [&](const std::string& e) { return e.starts_with(prefix); });
    }

    test::ScopedSkins m_skins; ///< the skins and Lua designs the test registers go with it
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

std::string joined(const std::vector<std::string>& errors) {
    std::string out;
    for (const std::string& e : errors)
        out += e + "\n";
    return out;
}

} // namespace

TEST_F(LuaDesignTest, EveryFieldIsRead) {
    run(oceanDesign);
    EXPECT_TRUE(luaui::errors().empty()) << joined(luaui::errors());
    ASSERT_TRUE(hasDesign("ocean"));
    EXPECT_TRUE(luaui::isLuaDesign("ocean"));
    EXPECT_EQ(skinOf("ocean"), "material");
    EXPECT_FALSE(hasSkin("ocean")); // an alias, not a skin
    const Design& d = designFor("ocean");
    EXPECT_EQ(d.base, "material");
    EXPECT_EQ(d.label, "Ocean");
    EXPECT_EQ(d.both.seed, "#006874");
    EXPECT_TRUE(std::ranges::contains(d.both.roles, std::pair<std::string, std::string>{"tertiary", "#7A5BA6"}));
    EXPECT_TRUE(
        std::ranges::contains(d.both.imgui, std::pair<std::string, std::string>{"TextSelectedBg", "primary/0.3"}));
    EXPECT_TRUE(d.light.seed.empty());
    EXPECT_TRUE(std::ranges::contains(d.light.roles, std::pair<std::string, std::string>{"surface", "#F5FAFB"}));
    EXPECT_EQ(d.dark.seed, "#4FD8EB");
    EXPECT_TRUE(std::ranges::contains(d.dark.roles, std::pair<std::string, std::string>{"surface", "#0B1416"}));
    EXPECT_TRUE(std::ranges::contains(d.dark.imgui, std::pair<std::string, std::string>{"WindowBg", "surface"}));
    EXPECT_FALSE(d.mode);
    // The tokens are data, over the base's computed defaults (Design::tokens, kept).
    EXPECT_TRUE(std::ranges::contains(d.both.tokens, TokenOverride{"controlRadius", 8.0f}));
    EXPECT_TRUE(std::ranges::contains(d.both.tokens, TokenOverride{"density", 0.95f}));
    ASSERT_TRUE(d.tokens);
    Theme ocean;
    ocean.design = "ocean";
    const SkinTokens k = designTokens(ocean);
    EXPECT_FLOAT_EQ(k.controlRadius, 8.0f);
    EXPECT_FLOAT_EQ(k.density, 0.95f);
    EXPECT_FLOAT_EQ(k.controlHeight, designFor("material").tokens(Theme{}).controlHeight); // Material's
    ASSERT_TRUE(d.shape);
    EXPECT_FLOAT_EQ(d.shape->medium, 16.0f);
    EXPECT_FLOAT_EQ(d.shape->large, Theme::Shape{}.large); // the rest: the defaults
    EXPECT_EQ(d.spacing, 8.0f);
    const TextStyleInfo& body = d.typeScale[static_cast<std::size_t>(TextStyle::BodyMedium)];
    EXPECT_EQ(body.name, "bodyMedium");
    EXPECT_FLOAT_EQ(body.size, 15.0f);
    EXPECT_FLOAT_EQ(body.lineHeight, 22.0f);
    EXPECT_EQ(body.weight, Weight::Regular);
    const TextStyleInfo& label = d.typeScale[static_cast<std::size_t>(TextStyle::LabelLarge)];
    EXPECT_EQ(label.weight, Weight::Regular);
    EXPECT_FLOAT_EQ(label.size, designFor("material").typeScale[static_cast<std::size_t>(TextStyle::LabelLarge)].size);
    EXPECT_EQ(d.fonts.regular, "imlui:/fonts/Selawik-Regular.ttf");
    EXPECT_EQ(d.fonts.medium, "imlui:/fonts/Selawik-Semibold.ttf");
    ASSERT_EQ(d.icons.size(), 1u);
    EXPECT_EQ(d.icons[0].name, "close");
    EXPECT_EQ(d.icons[0].target, "material:close_fullscreen");
    ASSERT_EQ(d.style.size(), 1u);
    EXPECT_EQ(d.style[0].name, "ScrollbarRounding");
    EXPECT_EQ(d.iconPack, "material"); // the base's
    EXPECT_TRUE(d.imguiStyle);         // the base's
}

// base design -> the design's both modes -> its mode section -> the theme: maps per key, scalars replaced.
TEST_F(LuaDesignTest, AThemeStartsFromTheDesignAndItsOwnValuesWin) {
    run(oceanDesign);
    applyTheme(R"(theme { design = "ocean", dark = false })");
    EXPECT_TRUE(luaui::errors().empty()) << joined(luaui::errors());
    EXPECT_EQ(theme().design, "ocean");
    EXPECT_EQ(theme().seed, hex("#006874"));
    EXPECT_FALSE(theme().dark);
    EXPECT_EQ(theme().scheme.tertiary, hex("#7A5BA6"));
    EXPECT_EQ(theme().scheme.surface, hex("#F5FAFB"));
    const Scheme light = generateScheme(hex("#006874"), false);
    EXPECT_EQ(theme().scheme.primary, light.primary);
    EXPECT_FLOAT_EQ(theme().shape.medium, 16.0f);
    EXPECT_FLOAT_EQ(theme().spacing, 8.0f);
    EXPECT_FLOAT_EQ(skin().tokens().controlRadius, 8.0f);
    EXPECT_FLOAT_EQ(skin().tokens().density, 0.95f);
    EXPECT_FLOAT_EQ(fontSize(TextStyle::BodyMedium), 15.0f);
    EXPECT_EQ(textStyleInfo(TextStyle::LabelLarge).weight, Weight::Regular);
    EXPECT_EQ(designFonts(theme()).regular, "imlui:/fonts/Selawik-Regular.ttf");
    EXPECT_EQ(iconAlias("close"), "material:close_fullscreen");
    EXPECT_EQ(ImGui::GetStyle().ScrollbarRounding, 0.0f);
    EXPECT_EQ(Color::from(ImGui::GetStyle().Colors[ImGuiCol_TextSelectedBg]), light.primary.withAlpha(0.3f));
    EXPECT_EQ(skin().name(), "material");

    // Dark: the dark section's seed and colors, its ImGui color resolved against the dark scheme.
    applyTheme(R"(theme { design = "ocean", dark = true })");
    EXPECT_EQ(theme().seed, hex("#4FD8EB"));
    EXPECT_EQ(theme().scheme.surface, hex("#0B1416"));
    EXPECT_EQ(theme().scheme.tertiary, hex("#7A5BA6"));
    const Scheme dark = generateScheme(hex("#4FD8EB"), true);
    EXPECT_EQ(Color::from(ImGui::GetStyle().Colors[ImGuiCol_WindowBg]), dark.surface); // the generated one
    EXPECT_EQ(Color::from(ImGui::GetStyle().Colors[ImGuiCol_TextSelectedBg]), dark.primary.withAlpha(0.3f));

    // The theme's own values win, each on its own.
    applyTheme(R"(theme { design = "ocean", dark = false, seed = "#FF0000", colors = { tertiary = "#00FF00" },
                         imgui = { TextSelectedBg = "#123456" }, tokens = { density = 1 }, shape = { large = 20 },
                         spacing = 6, fonts = { medium = "imlui:/fonts/Roboto-Medium.ttf" },
                         icons = { close = "dismiss" }, style = { ScrollbarRounding = 3 } })");
    EXPECT_TRUE(luaui::errors().empty()) << joined(luaui::errors());
    EXPECT_EQ(theme().seed, hex("#FF0000"));
    EXPECT_EQ(theme().scheme.tertiary, hex("#00FF00"));
    EXPECT_EQ(theme().scheme.surface, hex("#F5FAFB")); // the design's, the theme sets none
    EXPECT_FLOAT_EQ(theme().shape.medium, 16.0f);      // the design's
    EXPECT_FLOAT_EQ(theme().shape.large, 20.0f);       // the theme's
    EXPECT_FLOAT_EQ(theme().spacing, 6.0f);
    EXPECT_FLOAT_EQ(skin().tokens().density, 1.0f);
    EXPECT_FLOAT_EQ(skin().tokens().controlRadius, 8.0f);
    EXPECT_EQ(designFonts(theme()).regular, "imlui:/fonts/Selawik-Regular.ttf");
    EXPECT_EQ(designFonts(theme()).medium, "imlui:/fonts/Roboto-Medium.ttf");
    EXPECT_EQ(iconAlias("close"), "dismiss");
    EXPECT_EQ(ImGui::GetStyle().ScrollbarRounding, 3.0f);
    EXPECT_EQ(Color::from(ImGui::GetStyle().Colors[ImGuiCol_TextSelectedBg]), hex("#123456"));

    // Back to Material: none of the design's.
    applyTheme(R"(theme { design = "material", dark = false })");
    EXPECT_EQ(theme().scheme.tertiary, generateScheme(theme().seed, false).tertiary);
    EXPECT_TRUE(iconAlias("close").empty());
    EXPECT_NE(fontSize(TextStyle::BodyMedium), 15.0f);
}

// A design's default mode, which the theme's `dark` overrides; "system" follows the OS and makes the theme again when
// it changes.
TEST_F(LuaDesignTest, TheDesignsDefaultMode) {
    run(R"(registerDesign("day", { base = "material", dark = false, modes = { light = { seed = "#00AA00" } } }))");
    applyTheme(R"(theme { design = "day" })");
    EXPECT_FALSE(theme().dark);
    EXPECT_FALSE(theme().systemDark);
    EXPECT_EQ(theme().seed, hex("#00AA00"));
    applyTheme(R"(theme { design = "day", dark = true })");
    EXPECT_TRUE(theme().dark);
    EXPECT_EQ(theme().seed, hex("#6750A4")); // no dark section: the base's seed

    setSystemColors({.dark = false, .palettes = {}});
    run(R"(registerDesign("os", { base = "material", dark = "system",
                                  modes = { light = { seed = "#AA0000" }, dark = { seed = "#0000AA" } } }))");
    applyTheme(R"(theme { design = "os" })");
    EXPECT_FALSE(theme().dark);
    EXPECT_TRUE(theme().systemDark);
    EXPECT_EQ(theme().seed, hex("#AA0000"));
    // The OS turns dark: ui.__systemColors makes the theme again.
    run("require('imlui.native').injectSystemColors { dark = true }");
    ASSERT_TRUE(applyPendingTheme());
    EXPECT_TRUE(theme().dark);
    EXPECT_EQ(theme().seed, hex("#0000AA"));
    // The theme's own `dark` wins and doesn't follow.
    applyTheme(R"(theme { design = "os", dark = false })");
    EXPECT_FALSE(theme().systemDark);
    run("require('imlui.native').injectSystemColors { dark = false }");
    EXPECT_FALSE(applyPendingTheme());
    // dark = "system" in the theme, on a design without a default mode.
    applyTheme(R"(theme { design = "day", dark = "system" })");
    EXPECT_TRUE(theme().systemDark);
    EXPECT_FALSE(theme().dark);
}

// A design is a snapshot of its base; a value both modes share wins over the base's mode section.
TEST_F(LuaDesignTest, ADesignIsASnapshotOfItsBase) {
    run(R"(registerDesign("a", { base = "material", seed = "#111111", colors = { tertiary = "#333333" },
                                 modes = { dark = { seed = "#222222", colors = { tertiary = "#444444" } } },
                                 tokens = { controlHeight = 44 } }))");
    run(R"(registerDesign("b", { base = "a", seed = "#555555", label = "B" }))");
    const Design& b = designFor("b");
    EXPECT_EQ(b.base, "a");
    EXPECT_EQ(b.both.seed, "#555555");
    EXPECT_TRUE(b.dark.seed.empty()); // the base's dark seed gave way to b's own for both modes
    Theme onB;
    onB.design = "b";
    EXPECT_FLOAT_EQ(designTokens(onB).controlHeight, 44.0f);
    EXPECT_EQ(skinOf("b"), "material");
    applyTheme(R"(theme { design = "b", dark = true })");
    EXPECT_EQ(theme().seed, hex("#555555"));
    EXPECT_EQ(theme().scheme.tertiary, hex("#444444")); // the base's dark section: b sets no tertiary
    // Re-registering the base changes nothing in b.
    run(R"(registerDesign("a", { base = "material", seed = "#999999" }))");
    EXPECT_EQ(designFor("b").both.seed, "#555555");
    EXPECT_FLOAT_EQ(designTokens(onB).controlHeight, 44.0f);
    Theme onA;
    onA.design = "a";
    EXPECT_FALSE(designTokens(onA).controlHeight == 44.0f);
    EXPECT_EQ(luaui::luaDesignNames(), (std::vector<std::string>{"a", "b"}));
}

// A problem with the call itself raises an error at the caller and registers nothing.
TEST_F(LuaDesignTest, FatalErrorsRegisterNothing) {
    const auto fatal = [&](std::string_view code, std::string_view message) {
        const std::string e = error(code);
        EXPECT_NE(e.find(message), std::string::npos) << code << "\n -> " << e;
        EXPECT_NE(e.find(":1:"), std::string::npos) << "the caller's line: " << e;
    };
    fatal(R"(registerDesign("9lives", { base = "material" }))",
          "registerDesign: '9lives' isn't a design name (a letter, then letters, digits, '_' or '-')");
    fatal(R"(registerDesign("my design", { base = "material" }))", "registerDesign: 'my design' isn't a design name");
    fatal(R"(registerDesign("", { base = "material" }))", "registerDesign: '' isn't a design name");
    fatal(R"(registerDesign("ocean", 5))", "registerDesign('ocean'): expected a table { base = ..., ... }, got 5");
    fatal(R"(registerDesign("ocean", { base = "materia" }))",
          "registerDesign('ocean').base: unknown design 'materia' (registered: 'fluent', 'material'; a Lua design is "
          "built on a design registered before it)");
    fatal(R"(registerDesign("ocean", {}))", "registerDesign('ocean').base: unknown design 'nil'");
    fatal(R"(registerDesign("material", { base = "fluent" }))",
          "registerDesign('material'): 'material' is a design registered in C++; a Lua design needs a name of its own");
    fatal(R"(registerDesign("fluent", { base = "material" }))", "registerDesign('fluent'): 'fluent' is a design");
    EXPECT_FALSE(hasDesign("ocean"));
    EXPECT_FALSE(skinOf("ocean"));
    EXPECT_TRUE(luaui::luaDesignNames().empty());
    EXPECT_TRUE(luaui::errors().empty()) << joined(luaui::errors());
    // ui.registerDesign the same.
    fatal(R"(ui.registerDesign("x y", {}))", "isn't a design name");
}

// A field's problem is reported as theme {} reports one, prefixed registerDesign('<name>'), and the field skipped; the
// design is registered with the rest.
TEST_F(LuaDesignTest, FieldProblemsAreReportedAndSkipped) {
    run(R"(registerDesign("bad", {
        base = "material",
        colours = {},
        [1] = "x",
        label = 5,
        seed = "#12",
        colors = { pirmary = "#FF0000", secondary = "nope", tertiary = "#00FF00" },
        imgui = { WindowBgg = "#000000", Text = 5 },
        light = {},
        defaultDark = true,
        modes = { light = { color = {}, seed = "#00FF00" }, dusk = {}, dark = 5 },
        dark = "night",
        tokens = { controlHeight = 300, nope = 1, gap = 6 },
        shape = 4,
        spacing = -1,
        type = { bodyHuge = {}, bodyLarge = 5, bodySmall = { size = 0, lineHeight = 20, weight = "bold", italic = true } },
        fonts = { regular = "imlui:/fonts/NoSuchFont.ttf", medium = 5 },
        icons = { ["material:close"] = "x", back = 5 },
        style = { FrameRoundin = 2, Alpha = 2, WindowPadding = 4 },
    }))");
    const std::vector<std::string> e = reported();
    const std::string all = joined(e);
    const std::string_view at = "registerDesign('bad')";
    const std::string_view known = "base, colors, dark, fonts, icons, imgui, label, modes, seed, shape, spacing, style, "
                                   "tokens, type";
    EXPECT_TRUE(has(e, std::format("{}: unknown field 'colours' (known: {})", at, known))) << all;
    EXPECT_TRUE(has(e, std::format("{}: unknown field 'light' (known: {}); a mode's values go in modes = {{ light = "
                                   "{{ ... }}, dark = {{ ... }} }}",
                                   at, known)))
        << all;
    EXPECT_TRUE(has(e, std::format("{}: unknown field 'defaultDark' (known: {}); the design's default mode is dark = "
                                   "true | false | \"system\"",
                                   at, known)))
        << all;
    EXPECT_TRUE(hasPrefix(e, std::format("{}: keys must be field names, got '1'", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.label: expected a string, got '5'", at))) << all;
    EXPECT_TRUE(hasPrefix(e, std::format("{}.seed: invalid color '#12': ", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.colors: unknown role 'pirmary'", at))) << all;
    EXPECT_TRUE(hasPrefix(e, std::format("{}.colors.secondary: invalid color: unknown role 'nope'", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.imgui: unknown ImGuiCol 'WindowBgg'", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.imgui.Text: invalid color", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.modes.light: unknown field 'color' (known: colors, imgui, seed, tokens)", at)))
        << all;
    EXPECT_TRUE(has(e, std::format("{}.modes: unknown field 'dusk' (known: dark, light)", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.modes.dark: expected a table {{ seed = ..., colors = {{ ... }}, imgui = {{ ... "
                                   "}}, tokens = {{ ... }} }}",
                                   at)))
        << all;
    EXPECT_TRUE(has(e, std::format("{}.dark: expected a boolean or \"system\" (the design's default mode), got 'night'",
                                   at)))
        << all;
    EXPECT_TRUE(has(e, std::format("{}.tokens.controlHeight: expected a number in 8..200", at))) << all;
    EXPECT_TRUE(hasPrefix(e, std::format("{}.tokens: unknown token 'nope' (known: ", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.shape: expected a table", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.spacing: expected a number in 0..10000", at))) << all;
    EXPECT_TRUE(hasPrefix(e, std::format("{}.type: unknown text style 'bodyHuge' (known: displayLarge, ", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.type.bodyLarge: expected a table {{ size = ..., lineHeight = ..., weight = ... "
                                   "}}",
                                   at)))
        << all;
    EXPECT_TRUE(has(e, std::format("{}.type.bodySmall: unknown field 'italic' (known: lineHeight, size, weight)", at)))
        << all;
    EXPECT_TRUE(has(e, std::format("{}.type.bodySmall.size: expected a number in 1..512", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.type.bodySmall.weight: expected \"regular\" or \"medium\", got 'bold'", at)))
        << all;
    EXPECT_TRUE(has(e, std::format("{}.fonts.regular: no font file 'imlui:/fonts/NoSuchFont.ttf'", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.fonts.medium: expected a resource name such as \"app:/fonts/Inter.ttf\"", at)))
        << all;
    EXPECT_TRUE(hasPrefix(e, std::format("{}.icons: 'material:close' isn't a plain icon name", at))) << all;
    EXPECT_TRUE(hasPrefix(e, std::format("{}.icons.back: expected an icon name", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.style: unknown ImGuiStyle field 'FrameRoundin'", at))) << all;
    EXPECT_TRUE(has(e, std::format("{}.style.Alpha: must be in 0..1", at))) << all;

    // The rest is the design.
    ASSERT_TRUE(hasDesign("bad"));
    const Design& d = designFor("bad");
    EXPECT_EQ(d.label, "bad");
    EXPECT_EQ(d.both.seed, designFor("material").both.seed);
    EXPECT_TRUE(std::ranges::contains(d.both.roles, std::pair<std::string, std::string>{"tertiary", "#00FF00"}));
    EXPECT_EQ(d.both.roles.size(), 1u);
    EXPECT_EQ(d.light.seed, "#00FF00");
    EXPECT_FALSE(d.mode);
    Theme bad;
    bad.design = "bad";
    EXPECT_FLOAT_EQ(designTokens(bad).gap, 6.0f);
    EXPECT_FLOAT_EQ(designTokens(bad).controlHeight, designFor("material").tokens(Theme{}).controlHeight);
    EXPECT_FALSE(d.shape);
    EXPECT_FALSE(d.spacing);
    EXPECT_FLOAT_EQ(d.typeScale[static_cast<std::size_t>(TextStyle::BodySmall)].lineHeight, 20.0f);
    EXPECT_EQ(d.typeScale[static_cast<std::size_t>(TextStyle::BodySmall)].size,
              designFor("material").typeScale[static_cast<std::size_t>(TextStyle::BodySmall)].size);
    EXPECT_EQ(d.fonts.regular, designFor("material").fonts.regular);
    EXPECT_TRUE(d.icons.empty());
    ASSERT_EQ(d.style.size(), 1u);
    EXPECT_EQ(d.style[0].name, "WindowPadding");
}

TEST_F(LuaDesignTest, SchemeForAndDesigns) {
    run(oceanDesign);
    run(R"(scheme = schemeFor { design = "ocean", dark = false })");
    run(R"(assert(scheme.tertiary == "#7A5BA6", scheme.tertiary); assert(scheme.surface == "#F5FAFB"))");
    run(R"(
        local list = designs()
        local byName = {}
        for i, d in ipairs(list) do
            byName[d.name] = d
            if i > 1 then assert(list[i - 1].name < d.name, "sorted") end
        end
        assert(byName.material.label == "Material" and byName.material.base == nil and byName.material.skin == "material")
        assert(byName.fluent.label == "Fluent" and byName.fluent.skin == "fluent")
        assert(byName.ocean.label == "Ocean" and byName.ocean.base == "material" and byName.ocean.skin == "material")
        -- The default mode (nil: none) and the script that registered a Lua design (nil: a C++ one).
        assert(byName.material.dark == nil and byName.fluent.dark == nil and byName.ocean.dark == nil)
        assert(byName.material.source == nil and byName.fluent.source == nil)
        assert(ui.designs == designs)
    )");
    const std::vector<DesignName> names = designNames();
    EXPECT_TRUE(std::ranges::any_of(names, [](const DesignName& d) { return d.name == "ocean"; }));
    EXPECT_FALSE(std::ranges::contains(skinNames(), std::string{"ocean"}));
}

// tokensOf(design) lists every token the design takes, the shared ones then its skin's, each with its kind, range
// or choices, doc and default per mode (colors as "#RRGGBBAA"); `value` is there only for the theme's design.
TEST_F(LuaDesignTest, TokensOfListsTheDesignsTokens) {
    run(R"(registerDesign("contrast", { base = "fluent", tokens = { controlHeight = 40 },
                                        modes = { dark = { tokens = { neutralStroke1 = "#FFFFFF" } } } }))");
    applyTheme(R"(theme { design = "contrast", dark = true, tokens = { neutralForeground1 = "#FFFF00" } })");
    run(R"(
        local list = tokensOf("contrast")
        local byName = {}
        for _, t in ipairs(list) do
            assert(byName[t.name] == nil, "listed once: " .. t.name)
            byName[t.name] = t
        end
        assert(list[1].skin == nil, "the shared tokens come first")
        local h = byName.controlHeight
        assert(h.kind == "number" and h.skin == nil and h.min < h.max and #h.doc > 0)
        assert(h.default.light == 40 and h.default.dark == 40 and h.value == 40)
        assert(byName.buttonFill.kind == "enum" and byName.buttonFill.choices[1] == "filled")
        local s = byName.neutralStroke1
        assert(s.kind == "color" and s.skin == "fluent")
        assert(s.default.dark == "#FFFFFFFF", s.default.dark)
        assert(s.default.light ~= "#FFFFFFFF" and s.default.light:match("^#%x%x%x%x%x%x%x%x$"), s.default.light)
        assert(byName.neutralForeground1.value == "#FFFF00FF", byName.neutralForeground1.value)
        assert(byName.hoverOpacity == nil, "Material's tokens aren't Fluent's")
        assert(ui.tokensOf == tokensOf)
    )");
    run(R"(
        local m = {}
        for _, t in ipairs(tokensOf("material")) do m[t.name] = t end
        assert(m.hoverOpacity.skin == "material" and m.hoverOpacity.value == nil, "not the theme's design")
        assert(math.abs(m.hoverOpacity.default.light - 0.08) < 1e-6)
        assert(m.ripple.kind == "boolean" and m.ripple.default.dark == true)
        assert(m.neutralStroke1 == nil)
        local current = tokensOf()
        assert(#current == #tokensOf("contrast"), "nil: the theme's design")
    )");
    EXPECT_NE(error("tokensOf('nope')").find("tokensOf: unknown design 'nope'"), std::string::npos);
}

// A skin whose TokenSchema gives no values for its tokens (no defaults, or a list of another size): tokensOf's list
// (pushTokenList) has the shared tokens and leaves the skin's out (logged), for the theme's design too, instead of
// reading past the values.
TEST_F(LuaDesignTest, TokensOfLeavesOutASkinsTokensWithoutValues) {
    static constexpr TokenSpec brokenSpecs[] = {
        {.name = "brokenOne", .kind = TokenKind::Number, .doc = "one", .min = 0.0f, .max = 1.0f},
        {.name = "brokenTwo", .kind = TokenKind::Bool, .doc = "two"},
    };
    static const TokenSchema noDefaults{.skin = "broken", .specs = brokenSpecs};
    static const TokenSchema tooFew{.skin = "broken", .specs = brokenSpecs, .defaults = [](const Theme&) {
                                        return std::vector<TokenResolved>{TokenResolved{0.5f}};
                                    }};
    lua::State* state = lua::newstate();
    const auto listed = [&](std::string_view design) {
        luaui::pushTokenList(state, design);
        const lua::Integer n = lua::rawlen(state, -1);
        for (lua::Integer i = 1; i <= n; ++i) {
            lua::rawgeti(state, -1, i);
            EXPECT_EQ(lua::getfield(state, -1, "skin"), lua::Type::Nil) << "only the shared tokens";
            lua::pop(state, 2);
        }
        lua::pop(state);
        return static_cast<std::size_t>(n);
    };
    for (const TokenSchema* schema : {&noDefaults, &tooFew}) {
        Design d = designFor("material");
        d.skinTokens = schema;
        registerDesign("broken", std::move(d));
        EXPECT_EQ(listed("broken"), sharedTokenSpecs().size());
        setTheme(themeFor("broken", false));
        applyPendingTheme();
        EXPECT_EQ(listed("broken"), sharedTokenSpecs().size()) << "the theme's design: with values";
        setTheme(Theme{});
        applyPendingTheme();
        unregisterDesign("broken");
    }
    lua::close(state);
}

// A design on Fluent draws with FluentSkin, the same instance as "fluent" itself, with the design's tokens and brand.
TEST_F(LuaDesignTest, AFluentDesignKeepsTheSkinAndDrawsWithItsTokens) {
    run(R"(registerDesign("brand", { base = "fluent", seed = "#7E3BD8", tokens = { controlHeight = 40 },
                                     imgui = { WindowBg = "#101010" } }))");
    applyTheme(R"(theme { design = "fluent", dark = false })");
    const Skin* fluentSkin = &skin();
    EXPECT_EQ(fluentSkin->name(), "fluent");
    EXPECT_FLOAT_EQ(fluentSkin->tokens().controlHeight, 32.0f);
    applyTheme(R"(theme { design = "brand", dark = false })");
    EXPECT_EQ(&skin(), fluentSkin); // the instance is kept
    EXPECT_FLOAT_EQ(skin().tokens().controlHeight, 40.0f);
    EXPECT_EQ(theme().seed, hex("#7E3BD8"));
    EXPECT_EQ(keyColor(theme()), hex("#7E3BD8"));
    EXPECT_EQ(Color::from(ImGui::GetStyle().Colors[ImGuiCol_WindowBg]), hex("#101010"));
    EXPECT_EQ(activeIconPack(), "fluent");
    // ImGui's frame follows the design's controlHeight (fluent::applyImGuiStyle draws with designTokens()).
    const float frameY = ImGui::GetStyle().FramePadding.y;
    applyTheme(R"(theme { design = "fluent", dark = false })");
    EXPECT_EQ(&skin(), fluentSkin);
    EXPECT_GT(frameY, ImGui::GetStyle().FramePadding.y);
}

// Registering the design of the theme in effect again makes the theme again from the new design (its seed and roles
// are made with the theme).
TEST_F(LuaDesignTest, ReRegisteringTheDesignInEffectAppliesTheThemeAgain) {
    run(R"(registerDesign("live", { base = "material", seed = "#112233" }))");
    applyTheme(R"(theme { design = "live", dark = false })");
    EXPECT_EQ(theme().seed, hex("#112233"));
    run(R"(registerDesign("live", { base = "material", seed = "#445566", colors = { tertiary = "#778899" } }))");
    ASSERT_TRUE(applyPendingTheme());
    EXPECT_EQ(theme().seed, hex("#445566"));
    EXPECT_EQ(theme().scheme.tertiary, hex("#778899"));
    // Another design's registration doesn't.
    run(R"(registerDesign("other", { base = "material" }))");
    EXPECT_FALSE(applyPendingTheme());
}

// Relative font names resolve against the folder of the script that registered the design; a missing file is reported.
TEST_F(LuaDesignTest, FontsResolveAgainstTheRegisteringScript) {
    m_h.resources().mount("app:/",
                          std::make_shared<test::MemoryMount>(std::initializer_list<std::pair<const std::string, std::string>>{
                              {"designs/fonts/Face.ttf", "not a font: only its name is checked here"},
                              {"designs/d.lua", R"(ui.registerDesign("rel", { base = "material",
                                  fonts = { regular = "fonts/Face.ttf", mono = "fonts/Mono.ttf" } }))"},
                          }));
    run(R"(ui.__load("app:/designs/d.lua"))");
    EXPECT_EQ(designFor("rel").fonts.regular, "app:/designs/fonts/Face.ttf");
    EXPECT_FALSE(designFor("rel").fonts.named.contains("mono"));
    EXPECT_TRUE(has(reported(), "registerDesign('rel').fonts.mono: no font file 'app:/designs/fonts/Mono.ttf'"));
}

// designs() gives each design's default mode (`dark`, nil when it has none) and the script that registered a Lua design
// (`source`), which a reload's save and restore keep.
TEST_F(LuaDesignTest, DesignsListTheDefaultModeAndTheSource) {
    m_h.resources().mount("app:/",
                          std::make_shared<test::MemoryMount>(std::initializer_list<std::pair<const std::string, std::string>>{
                              {"designs/d.lua", R"(ui.registerDesign("sys", { base = "material", dark = "system" })
                                  ui.registerDesign("day", { base = "fluent", dark = false }))"},
                          }));
    run(R"(ui.__load("app:/designs/d.lua"))");
    run(R"(registerDesign("night", { base = "day", dark = true }))");
    run(R"(
        local byName = {}
        for _, d in ipairs(designs()) do byName[d.name] = d end
        assert(byName.sys.dark == "system" and byName.day.dark == false and byName.night.dark == true)
        assert(byName.material.dark == nil and byName.fluent.dark == nil)
        assert(byName.sys.source == "app:/designs/d.lua" and byName.day.source == "app:/designs/d.lua",
               tostring(byName.sys.source))
        assert(byName.material.source == nil and byName.fluent.source == nil)
        -- Registered from a chunk that isn't a script's: no source (its fonts resolve against app:/ as before).
        assert(byName.night.source == nil, tostring(byName.night.source))
    )");
    EXPECT_EQ(luaui::luaDesignSource("day"), std::optional<std::string>{"app:/designs/d.lua"});
    EXPECT_EQ(luaui::luaDesignSource("material"), std::nullopt);
    EXPECT_EQ(luaui::luaDesignSource("nope"), std::nullopt);

    luaui::SavedLuaDesigns saved = luaui::saveLuaDesigns();
    luaui::clearLuaDesigns();
    EXPECT_EQ(luaui::luaDesignSource("day"), std::nullopt);
    luaui::restoreLuaDesigns(std::move(saved));
    EXPECT_EQ(luaui::luaDesignSource("sys"), std::optional<std::string>{"app:/designs/d.lua"});
}

TEST_F(LuaDesignTest, ThemeForMakesATheme) {
    run(oceanDesign);
    const Theme dark = themeFor("ocean", true);
    EXPECT_EQ(dark.design, "ocean");
    EXPECT_TRUE(dark.dark);
    EXPECT_EQ(dark.seed, hex("#4FD8EB"));
    EXPECT_EQ(dark.scheme.surface, hex("#0B1416"));
    EXPECT_EQ(dark.scheme.tertiary, hex("#7A5BA6"));
    EXPECT_FLOAT_EQ(dark.shape.medium, 16.0f);
    EXPECT_FLOAT_EQ(dark.spacing, 8.0f);
    ASSERT_EQ(dark.imguiColors.size(), 2u); // TextSelectedBg (both modes), then WindowBg (dark)
    EXPECT_EQ(dark.imguiColors[1].second, generateScheme(hex("#4FD8EB"), true).surface);
    const Theme light = themeFor("ocean", false);
    EXPECT_EQ(light.seed, hex("#006874"));
    EXPECT_EQ(light.scheme.surface, hex("#F5FAFB"));
    EXPECT_EQ(themeFor("material", false).seed, hex("#6750A4"));
}

// `dark` in a design is its default mode; a table there (a mode's values) is reported, pointing to `modes`.
TEST_F(LuaDesignTest, DarkIsTheDefaultModeAndModesHoldTheSections) {
    run(R"(registerDesign("hc", { base = "material", dark = true,
                                  modes = { dark = { colors = { surface = "#000000" } },
                                            light = { colors = { surface = "#FFFFFF" } } } }))");
    EXPECT_TRUE(reported().empty());
    EXPECT_EQ(designFor("hc").mode, DesignMode::Dark);
    applyTheme(R"(theme { design = "hc" })");
    EXPECT_TRUE(theme().dark);
    EXPECT_EQ(theme().scheme.surface, hex("#000000"));
    applyTheme(R"(theme { design = "hc", dark = false })");
    EXPECT_EQ(theme().scheme.surface, hex("#FFFFFF"));

    run(R"(registerDesign("old", { base = "material", dark = { seed = "#000000" } }))");
    EXPECT_TRUE(has(reported(), "registerDesign('old').dark: expected a boolean or \"system\" (the design's default "
                                "mode), got a table; a mode's values go in modes = { dark = { ... } }"));
    EXPECT_FALSE(designFor("old").mode);
    EXPECT_TRUE(designFor("old").dark.seed.empty());
}

// A design can't be its own ancestor: not its own base, nor built on a design built on it.
TEST_F(LuaDesignTest, ADesignCantBeItsOwnAncestor) {
    const auto fatal = [&](std::string_view code, std::string_view message) {
        const std::string e = error(code);
        EXPECT_NE(e.find(message), std::string::npos) << code << "\n -> " << e;
    };
    run(R"(registerDesign("a", { base = "material", seed = "#111111" }))");
    fatal(R"(registerDesign("a", { base = "a" }))",
          "registerDesign('a').base: 'a' is this design; a design can't be its own ancestor");
    run(R"(registerDesign("b", { base = "a" }))");
    run(R"(registerDesign("c", { base = "b" }))");
    fatal(R"(registerDesign("a", { base = "b" }))",
          "registerDesign('a').base: 'b' is built on 'a'; a design can't be its own ancestor");
    fatal(R"(registerDesign("a", { base = "c" }))", "registerDesign('a').base: 'c' is built on 'a'");
    fatal(R"(registerDesign("b", { base = "c" }))", "registerDesign('b').base: 'c' is built on 'b'");
    // Nothing changed: a is still built on material.
    EXPECT_EQ(designFor("a").base, "material");
    EXPECT_EQ(designFor("a").both.seed, "#111111");
    EXPECT_EQ(designFor("b").base, "a");
    // Re-registering on another base is fine.
    run(R"(registerDesign("a", { base = "fluent" }))");
    EXPECT_EQ(skinOf("a"), "fluent");
}

// A C++ skin registered under a Lua design's name takes the name: the alias goes, designs() lists it once, and the
// script's designs no longer include it, so a reload's clearLuaDesigns() leaves it.
TEST_F(LuaDesignTest, ASkinRegisteredUnderALuaDesignsNameTakesIt) {
    run(R"(registerDesign("taken", { base = "fluent", seed = "#123456" }))");
    run(R"(registerDesign("takenToo", { base = "fluent" }))");
    Design d;
    d.label = "Taken in C++";
    registerSkin("taken", d, {});
    EXPECT_EQ(skinOf("taken"), "taken");
    EXPECT_EQ(designFor("taken").label, "Taken in C++");
    EXPECT_EQ(std::ranges::count(designNames(), std::string{"taken"}, &DesignName::name), 1);
    EXPECT_FALSE(luaui::isLuaDesign("taken"));
    EXPECT_EQ(luaui::luaDesignNames(), (std::vector<std::string>{"takenToo"}));
    luaui::clearLuaDesigns();
    EXPECT_TRUE(hasDesign("taken"));
    EXPECT_EQ(skinOf("taken"), "taken");
    EXPECT_FALSE(skinOf("takenToo"));
    // A script can't take it back.
    EXPECT_NE(error(R"(registerDesign("taken", { base = "material" }))").find("is a design registered in C++"),
              std::string::npos);

    // registerSkin(name, factory), without a design: the Lua design's Design goes with its alias.
    run(R"(registerDesign("takenThree", { base = "material", seed = "#654321" }))");
    registerSkin("takenThree", {});
    EXPECT_FALSE(hasDesign("takenThree"));
    EXPECT_EQ(skinOf("takenThree"), "takenThree");
    EXPECT_FALSE(luaui::isLuaDesign("takenThree"));
}

// A design's fonts are files: a folder isn't one, a system font (system:/fonts/<file>) is when the OS has it; a
// fallback list whose files are all missing keeps the base's.
TEST_F(LuaDesignTest, FontsAreFilesSystemFontsIncluded) {
    EXPECT_TRUE(fontFileExists("imlui:/fonts/Selawik-Regular.ttf"));
    EXPECT_FALSE(fontFileExists("imlui:/fonts"));
    EXPECT_FALSE(fontFileExists("imlui:/fonts/"));
    EXPECT_FALSE(fontFileExists("not a name"));
    EXPECT_FALSE(fontFileExists("system:/fonts/no-such-font-here.ttf"));
    EXPECT_FALSE(fontFileExists("system:/fonts/"));
    run(R"(registerDesign("folder", { base = "material", fonts = { regular = "imlui:/fonts" } }))");
    EXPECT_TRUE(has(reported(), "registerDesign('folder').fonts.regular: no font file 'imlui:/fonts'"));

    run(R"(registerDesign("fb", { base = "material", fonts = { fallback = { "imlui:/fonts/Selawik-Regular.ttf" } } }))");
    run(R"(registerDesign("fb2", { base = "fb", fonts = { fallback = { "imlui:/fonts/Missing.ttf" } } }))");
    EXPECT_TRUE(has(reported(), "registerDesign('fb2').fonts.fallback: no font file 'imlui:/fonts/Missing.ttf'"));
    EXPECT_EQ(designFor("fb2").fonts.fallback, (std::vector<std::string>{"imlui:/fonts/Selawik-Regular.ttf"}));

    setSystemFontsEnabled(true); // the test frame turns them off
    struct Off {
        Off() = default;
        Off(const Off&) = delete;
        Off& operator=(const Off&) = delete;
        Off(Off&&) = delete;
        Off& operator=(Off&&) = delete;
        ~Off() { setSystemFontsEnabled(false); }
    } off;
    std::optional<std::string> system;
    for (const std::string_view file : {"arial.ttf", "segoeui.ttf", "DejaVuSans.ttf"})
        if (!system) system = systemFont(file);
    if (!system) GTEST_SKIP() << "no system font folder with a known font here";
    EXPECT_TRUE(fontFileExists(*system));
    run(std::format(R"(registerDesign("sys", {{ base = "material", fonts = {{ mono = "{}" }} }}))", *system));
    EXPECT_TRUE(reported().empty());
    EXPECT_EQ(designFor("sys").fonts.named.at("mono"), *system);
}

// A system font this run can't read (system fonts off, as in every test) isn't reported when a design names it: a face
// or fallback list leaves the base's, and a named font is still declared (it draws in the style's face).
TEST_F(LuaDesignTest, SystemFontsThisRunHasntAreLeftOutQuietly) {
    run(R"(registerDesign("sysOff", { base = "material", fonts = {
        regular = "system:/fonts/arial.ttf", fallback = { "system:/fonts/segoeui.ttf" },
        mono = "system:/fonts/consola.ttf" } }))");
    EXPECT_TRUE(reported().empty());
    const Design& d = designFor("sysOff");
    EXPECT_EQ(d.fonts.regular, designFor("material").fonts.regular);
    EXPECT_EQ(d.fonts.fallback, designFor("material").fonts.fallback);
    EXPECT_EQ(d.fonts.named.at("mono"), "system:/fonts/consola.ttf");
}
