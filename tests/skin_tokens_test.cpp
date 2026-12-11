// Skins' own tokens (imlui.theme.skin_tokens, Design::skinTokens): Fluent's alias colors and Material's MaterialLook
// declared as data, set by name from a theme and from a Lua design (for both modes and per mode, the mode's winning,
// the theme's over both), checked against the design's skin (with a hint naming the skin a token belongs to), Color
// tokens resolved against the theme's final scheme, setTheme() dropping what a C++ Theme gets wrong, the defaults
// being exactly what the skins drew with before, and the schemas themselves well formed.
#include <gtest/gtest.h>

import std;

import imlui.color;
import imlui.lua.design_table;
import imlui.lua.errors;
import imlui.skin;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.design;
import imlui.skin.fluent.look;
import imlui.skin.material.design;
import imlui.theme.scheme;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.theme.theme_for;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

Color hex(std::string_view s) { return *parseHex(s); }

class SkinTokensTest : public ::testing::Test {
protected:
    SkinTokensTest() { luaui::clearErrors(); }
    ~SkinTokensTest() override {
        luaui::clearLuaDesigns();
        setTheme(Theme{});
        applyPendingTheme();
        luaui::clearErrors();
    }

    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }
    static bool hasError(std::string_view message) {
        return std::ranges::contains(luaui::errors(), std::string{message});
    }
    static std::string errors() {
        std::string out;
        for (const std::string& e : luaui::errors())
            out += e + "\n";
        return out;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

// Without overrides the skins draw exactly what they drew before their tokens were declared: Fluent's palette, Material
// 3's opacities.
TEST_F(SkinTokensTest, TheDefaultsAreTheSkinsOwnValues) {
    for (const bool dark : {false, true}) {
        const Theme t = themeFor("fluent", dark);
        EXPECT_EQ(fluent::colorsFor(t), fluent::colorsFor(keyColor(t), dark));
        const Theme m = themeFor("material", dark);
        EXPECT_EQ(material::lookFor(m), material::MaterialLook{});
    }
    applyTheme(R"(theme { design = "fluent", dark = true })");
    EXPECT_EQ(fluent::colorsFor(theme()), fluent::colorsFor(keyColor(theme()), true));
    EXPECT_EQ(skinTokenValues().schema, &fluent::tokenSchema());
    EXPECT_EQ(skinTokenValues().values.size(), fluent::tokenSchema().specs.size());
    EXPECT_EQ(skinTokenValues().generation, themeGeneration());
    applyTheme(R"(theme { design = "material", dark = false })");
    EXPECT_EQ(material::themeLook(), material::MaterialLook{});
    EXPECT_EQ(skinTokenValues().schema, &material::tokenSchema());
}

// A theme sets a skin's token by its flat name; a Color token's role resolves against the theme's final scheme (after
// its `colors`), a table {r, g, b, a} is taken too.
TEST_F(SkinTokensTest, AThemeSetsFluentColors) {
    applyTheme(R"(theme { design = "fluent", dark = false, colors = { surface = "#123456" },
                          tokens = { neutralBackground1 = "#000000", neutralForeground1 = "surface",
                                     statusDangerForeground1 = { 1, 0, 0, 1 }, neutralShadowKey = "#FF000080",
                                     controlHeight = 40 } })");
    EXPECT_TRUE(luaui::errors().empty()) << errors();
    const fluent::Colors c = fluent::colorsFor(theme());
    EXPECT_EQ(c.neutralBackground1, hex("#000000"));
    EXPECT_EQ(c.neutralForeground1, hex("#123456"));
    EXPECT_EQ(c.statusDanger.foreground1, hex("#FF0000"));
    EXPECT_EQ(c.shadow16.key, hex("#FF000080")); // every shadow follows its colors
    EXPECT_EQ(c.shadow2.key, hex("#FF000080"));
    EXPECT_EQ(c.neutralStroke1, fluent::colorsFor(keyColor(theme()), false).neutralStroke1); // the rest: Fluent's
    EXPECT_FLOAT_EQ(designTokens(theme()).controlHeight, 40.0f); // shared tokens in the same table
}

// A design's tokens for both modes, then its mode's, then the theme's: the later wins.
TEST_F(SkinTokensTest, ADesignsTokensPerMode) {
    run(R"(registerDesign("contrast", { base = "fluent",
        tokens = { neutralStroke1 = "#111111", neutralBackground2 = "#222222", strokeWidth = 2 },
        modes = { dark = { tokens = { neutralStroke1 = "#333333", strokeWidth = 3 } } },
    }))");
    EXPECT_TRUE(luaui::errors().empty()) << errors();
    const Design& d = designFor("contrast");
    EXPECT_EQ(d.skinTokens, &fluent::tokenSchema()); // its base's skin's
    EXPECT_EQ(d.both.tokens.size(), 3u);
    EXPECT_EQ(d.dark.tokens.size(), 2u);

    applyTheme(R"(theme { design = "contrast", dark = false })");
    EXPECT_EQ(fluent::themeColors().neutralStroke1, hex("#111111"));
    EXPECT_FLOAT_EQ(designTokens(theme()).strokeWidth, 2.0f);
    applyTheme(R"(theme { design = "contrast", dark = true })");
    EXPECT_EQ(fluent::themeColors().neutralStroke1, hex("#333333"));
    EXPECT_EQ(fluent::themeColors().neutralBackground2, hex("#222222"));
    EXPECT_FLOAT_EQ(designTokens(theme()).strokeWidth, 3.0f);
    applyTheme(R"(theme { design = "contrast", dark = true, tokens = { neutralStroke1 = "#444444" } })");
    EXPECT_EQ(fluent::themeColors().neutralStroke1, hex("#444444"));

    // A design built on it keeps them; one for both modes takes the base's mode's away.
    run(R"(registerDesign("contrast2", { base = "contrast", tokens = { neutralStroke1 = "#555555" } }))");
    EXPECT_TRUE(designFor("contrast2").dark.tokens.size() == 1u); // strokeWidth stays, neutralStroke1 went
    applyTheme(R"(theme { design = "contrast2", dark = true })");
    EXPECT_EQ(fluent::themeColors().neutralStroke1, hex("#555555"));
    EXPECT_FLOAT_EQ(designTokens(theme()).strokeWidth, 3.0f);
}

TEST_F(SkinTokensTest, MaterialsOwnTokens) {
    applyTheme(R"(theme { design = "material", tokens = { hoverOpacity = 0.2, ripple = false, rippleDuration = 1 } })");
    EXPECT_TRUE(luaui::errors().empty()) << errors();
    EXPECT_FLOAT_EQ(material::themeLook().hoverOpacity, 0.2f);
    EXPECT_FALSE(material::themeLook().ripple);
    EXPECT_FLOAT_EQ(material::themeLook().rippleDuration, 1.0f);
    EXPECT_FLOAT_EQ(material::themeLook().pressedOpacity, 0.10f);
}

// A token is checked against the design's skin: another skin's is reported as that skin's, a bad value with what the
// token takes; each is skipped.
TEST_F(SkinTokensTest, ProblemsAreReportedPerSkin) {
    applyTheme(R"(theme { design = "material", tokens = { neutralBackground1 = "#000000", hoverOpacity = 2,
                                                          ripple = "yes", nope = 1 } })");
    EXPECT_TRUE(hasError("theme.tokens: unknown token 'neutralBackground1' for design 'material' (skin 'material'); "
                         "it is a token of skin 'fluent'"))
        << errors();
    EXPECT_TRUE(hasError("theme.tokens.hoverOpacity: expected a number in 0..1")) << errors();
    EXPECT_TRUE(hasError("theme.tokens.ripple: expected a boolean")) << errors();
    EXPECT_TRUE(std::ranges::any_of(luaui::errors(), [](const std::string& e) {
        return e.starts_with("theme.tokens: unknown token 'nope' (known: controlHeight") && e.contains("hoverOpacity");
    })) << errors();
    EXPECT_TRUE(theme().tokens.empty());
    luaui::clearErrors();

    run(R"(registerDesign("hc", { base = "fluent", tokens = { hoverOpacity = 0.5 },
        modes = { dark = { tokens = { neutralStroke1 = "surfce", neutralStroke2 = 5 } } } }))");
    EXPECT_TRUE(hasError("registerDesign('hc').tokens: unknown token 'hoverOpacity' for design 'hc' (skin 'fluent'); "
                         "it is a token of skin 'material'"))
        << errors();
    EXPECT_TRUE(hasError("registerDesign('hc').modes.dark.tokens.neutralStroke1: invalid color: unknown role 'surfce'"))
        << errors();
    EXPECT_TRUE(hasError("registerDesign('hc').modes.dark.tokens.neutralStroke2: expected a color: \"#RRGGBB[AA]\", "
                         "a role, \"role/alpha\" or {r, g, b, a}"))
        << errors();
    EXPECT_TRUE(designFor("hc").both.tokens.empty());
    EXPECT_TRUE(designFor("hc").dark.tokens.empty());
}

// A Theme built in C++ is held to the same rules: setTheme() drops a token its design doesn't have or can't take.
TEST_F(SkinTokensTest, SetThemeDropsWhatTheDesignCantTake) {
    Theme t = themeFor("material", false);
    t.tokens = {{"hoverOpacity", 0.3f},
                {"neutralBackground1", std::string{"#000000"}},
                {"focusOpacity", 7.0f},
                {"ripple", true}};
    setTheme(t);
    ASSERT_TRUE(applyPendingTheme());
    ASSERT_EQ(theme().tokens.size(), 2u);
    EXPECT_EQ(theme().tokens[0].name, "hoverOpacity");
    EXPECT_EQ(theme().tokens[1].name, "ripple");

    t = themeFor("fluent", false);
    t.tokens = {{"neutralBackground1", std::string{"#00FF00"}}, {"neutralStroke1", std::string{"nope"}}};
    setTheme(t);
    ASSERT_TRUE(applyPendingTheme());
    ASSERT_EQ(theme().tokens.size(), 1u);
    EXPECT_EQ(fluent::themeColors().neutralBackground1, hex("#00FF00"));
}

// Each schema names its tokens once, none a shared token's, each with a doc and a default of its kind in range.
TEST_F(SkinTokensTest, TheSchemasAreWellFormed) {
    for (const TokenSchema* schema : {&fluent::tokenSchema(), &material::tokenSchema()}) {
        std::set<std::string_view> names;
        for (const TokenSpec& spec : schema->specs) {
            EXPECT_TRUE(names.insert(spec.name).second) << spec.name;
            EXPECT_EQ(findToken(spec.name), nullptr) << spec.name << " is a shared token's name";
            EXPECT_FALSE(spec.doc.empty()) << spec.name;
        }
        for (const bool dark : {false, true}) {
            const std::vector<TokenResolved> defaults = schema->defaults(themeFor(schema->skin, dark));
            ASSERT_EQ(defaults.size(), schema->specs.size());
            for (std::size_t i = 0; i < defaults.size(); ++i) {
                const TokenSpec& spec = schema->specs[i];
                const TokenValue v = tokenValueOf(spec, defaults[i]);
                EXPECT_EQ(tokenValueProblem(spec, v), "") << spec.name;
                // The value given back resolves to the default again (a color to the byte its hex holds).
                const std::optional<TokenResolved> back = resolveToken(spec, v, Scheme{});
                ASSERT_TRUE(back) << spec.name;
                if (const Color* c = std::get_if<Color>(&defaults[i])) {
                    const Color b = std::get<Color>(*back);
                    for (const auto& [x, y] : {std::pair{c->r, b.r}, {c->g, b.g}, {c->b, b.b}, {c->a, b.a}})
                        EXPECT_NEAR(x, y, 0.5f / 255.0f + 1e-6f) << spec.name;
                } else {
                    EXPECT_EQ(*back, defaults[i]) << spec.name;
                }
            }
        }
    }
    EXPECT_EQ(fluent::tokenSchema().skin, "fluent");
    EXPECT_EQ(material::tokenSchema().skin, "material");
    EXPECT_TRUE(std::ranges::contains(tokenSchemas(), &fluent::tokenSchema()));
    EXPECT_TRUE(std::ranges::contains(tokenSchemas(), &material::tokenSchema()));
}
