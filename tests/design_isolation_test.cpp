// A design lives with its skin: no code outside src/imlui/skin/fluent/ knows the Fluent design and none outside
// src/imlui/skin/material/ knows the Material design (both add-on skins the library itself never imports: programs
// link them when they choose them, imlui.skin.linked), so a design is added by registering it (registerSkin(name,
// design, factory)), with no edit to the core's theme, icon, Lua, widget or element code. The sources are read from the
// source tree (IMLUI_SOURCE_DIR): no module outside a design's folder imports one of its imlui.skin.<design>.*
// modules, names its namespaces (<design>::, Material's controls' md::) or its skin class, or compares a design with
// "<design>" in its code (comments may mention its look), except the files each design lists below with the reason,
// and a feature's look for the design (imlui/features/<feature>/looks/<design>.cppm: a target of its own, linked only
// into a program that has both the feature and the skin, imlui_feature_look).
#include <gtest/gtest.h>

import std;

namespace {

namespace fs = std::filesystem;

/// A built-in design: its folder (relative to src/, '/' separators), what in a line's code names it, and the files
/// outside its folder allowed to, each with its reason.
struct BuiltInDesign {
    std::string_view name;
    std::string folder;
    std::regex import;
    std::vector<std::string> qualifiers; ///< "<design>::", its other namespaces, its skin class
    std::string literal;                 ///< "\"<design>\""
    std::set<std::string, std::less<>> allowed;
};

const std::vector<BuiltInDesign>& designs() {
    static const std::vector<BuiltInDesign> all = {
        {"fluent",
         "imlui/skin/fluent/",
         std::regex{R"(^\s*(export\s+)?import\s+imlui\.skin\.fluent\b)"},
         {"fluent::", "FluentSkin"},
         "\"fluent\"",
         // Fluent is an add-on (its own target), which a program links when it chooses it. The library reaches it
         // only through the generated linkedSkins() (imlui.skin.linked), never by name.
         {
             // The icon pack "fluent", an add-on of its own that the skin names: the pack's name, not the design.
             "imlui/icons/fluent/linked.cppm",
             "imlui/icons/fluent/linked.cpp", // its archive's embedded:: namespace: imlui_icons_fluent::
         }},
        {"material",
         "imlui/skin/material/",
         std::regex{R"(^\s*(export\s+)?import\s+imlui\.skin\.material\b)"},
         {"material::", "md::", "MaterialSkin"},
         "\"material\"",
         // Material is an add-on (its own target, its controls the md:: widgets, its skin MaterialSkin) as Fluent is.
         {
             // "material" there is the old Lua name of ThemePreset::Design (ImGui's style from the design), an alias
             // still read, not the design.
             "imlui/ui/enum_names.cppm",
             // The icon pack "material", an add-on of its own that the design names: the pack's name.
             "imlui/icons/material/linked.cppm",
             "imlui/icons/material/linked.cpp", // its archive's embedded:: namespace: imlui_icons_material::
             // A skin built on Material's, which its target links (BASE material).
             "imlui/skin/terminal/terminal_skin.cppm",
         }},
    };
    return all;
}

/// `line` without its `//` comment (a `//` inside a string literal cuts it short too: that only checks less).
std::string_view code(std::string_view line) {
    const std::size_t comment = line.find("//");
    return comment == std::string_view::npos ? line : line.substr(0, comment);
}

/// Whether `line`'s code names `design`: imports one of its modules, names one of its qualifiers, or says "<design>".
bool names(const BuiltInDesign& design, std::string_view line) {
    const std::string c{code(line)};
    return std::regex_search(c, design.import) || c.find(design.literal) != std::string::npos ||
           std::ranges::any_of(design.qualifiers, [&](const std::string& q) { return c.find(q) != std::string::npos; });
}

/// Whether `rel` is a feature's look for `design`: imlui/features/<feature>/looks/<design>.cppm.
bool isFeatureLook(std::string_view rel, std::string_view design) {
    constexpr std::string_view features = "imlui/features/";
    if (!rel.starts_with(features)) return false;
    const std::string_view rest = rel.substr(features.size());
    const std::size_t slash = rest.find('/');
    return slash != std::string_view::npos && rest.substr(slash) == std::format("/looks/{}.cppm", design);
}

const BuiltInDesign& design(std::string_view name) { return *std::ranges::find(designs(), name, &BuiltInDesign::name); }

/// Fails for every line that names `design` in a source file outside its folder and its allowed files.
void expectIsolated(const BuiltInDesign& design) {
    const fs::path src{IMLUI_SOURCE_DIR};
    ASSERT_TRUE(fs::is_directory(src / design.folder)) << src;
    std::size_t files = 0;
    std::vector<std::string> offenders;
    for (const auto& entry : fs::recursive_directory_iterator{src}) {
        const fs::path& path = entry.path();
        if (!entry.is_regular_file() || (path.extension() != ".cppm" && path.extension() != ".cpp")) continue;
        const std::string rel = path.lexically_relative(src).generic_string();
        if (rel.starts_with(design.folder) || design.allowed.contains(rel) || isFeatureLook(rel, design.name)) continue;
        ++files;
        std::ifstream in{path};
        std::string line;
        for (int n = 1; std::getline(in, line); ++n)
            if (names(design, line)) offenders.push_back(std::format("{}:{}: {}", rel, n, line));
    }
    EXPECT_GT(files, 100u); // the walk found the sources
    for (const std::string& o : offenders)
        ADD_FAILURE() << "knows the " << design.name << " design outside src/" << design.folder << ": " << o;
}

} // namespace

TEST(DesignIsolation, OnlyTheFluentFolderKnowsTheFluentDesign) { expectIsolated(design("fluent")); }

TEST(DesignIsolation, OnlyTheMaterialFolderKnowsTheMaterialDesign) { expectIsolated(design("material")); }

// The designs from Lua and a theme's starting values are design-neutral too: the files that build and apply them are
// walked (no allowed entry) and name neither design.
TEST(DesignIsolation, LuaDesignsNameNoDesign) {
    const fs::path src{IMLUI_SOURCE_DIR};
    for (const std::string rel : {"imlui/lua/design_table.cppm", "imlui/theme/theme_for.cppm"}) {
        ASSERT_TRUE(fs::is_regular_file(src / rel)) << rel;
        std::ifstream in{src / rel};
        std::string line;
        for (int n = 1; std::getline(in, line); ++n)
            for (const BuiltInDesign& d : designs()) {
                EXPECT_FALSE(d.allowed.contains(rel)) << rel;
                EXPECT_FALSE(names(d, line)) << rel << ":" << n << " names " << d.name << ": " << line;
            }
    }
}

// Every allowed file exists: a stale entry would let a new file of that name through.
TEST(DesignIsolation, EveryAllowedFileExists) {
    const fs::path src{IMLUI_SOURCE_DIR};
    for (const BuiltInDesign& d : designs())
        for (const std::string& rel : d.allowed)
            EXPECT_TRUE(fs::is_regular_file(src / rel)) << d.name << ": " << rel;
}

// The check itself: what it catches and what it lets through.
TEST(DesignIsolation, TheCheckSeesImportsAndCode) {
    const BuiltInDesign& fluent = design("fluent");
    EXPECT_TRUE(names(fluent, "import imlui.skin.fluent.colors;"));
    EXPECT_TRUE(names(fluent, "export import imlui.skin.fluent.design;"));
    EXPECT_TRUE(names(fluent, "    if (t.design == \"fluent\") x();"));
    EXPECT_TRUE(names(fluent, "    t.seed = fluent::webBrandKey;"));
    EXPECT_TRUE(names(fluent, "    const FluentSkin& s = fluentSkin();"));
    EXPECT_FALSE(names(fluent, "// under design \"fluent\", fluent::Colors"));
    EXPECT_FALSE(names(fluent, "/// Fluent's ToastTitle"));
    EXPECT_FALSE(names(fluent, "import imlui.skin.base;"));
    EXPECT_FALSE(names(fluent, "    \"its icon under design \\\"fluent\\\"\";")); // an escaped quote in a doc string

    const BuiltInDesign& material = design("material");
    EXPECT_TRUE(names(material, "import imlui.skin.material.design;"));
    EXPECT_TRUE(names(material, "export import imlui.skin.material.material_skin;"));
    EXPECT_TRUE(names(material, "    if (t.design == \"material\") x();"));
    EXPECT_TRUE(names(material, "    SkinTokens k = material::tokens();"));
    EXPECT_FALSE(names(material, "// Material's tokens, material::tokens()"));
    EXPECT_TRUE(names(material, "    md::button(label, variant, size, icon);")); // Material's controls
    EXPECT_TRUE(names(material, "class FlatSkin : public MaterialSkin {"));
    EXPECT_FALSE(names(material, "    widgets::beginCard(id, style, width, padding, height);"));
    EXPECT_FALSE(names(material, "import imlui.widgets.card;"));
    EXPECT_FALSE(names(material, "import imlui.skin.fluent.design;"));
}
