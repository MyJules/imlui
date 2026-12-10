// A design lives with its skin: no code outside src/imlui/skin/fluent/ knows the Fluent design (an add-on skin the
// library itself never imports: programs link it when they choose it, imlui.skin.linked), and none outside
// src/imlui/skin/material/ knows the Material design's data, so a design is added by registering it
// (registerSkin(name, design, factory)), with no edit to the theme, icon, Lua or element code. The sources are read
// from the source tree (IMLUI_SOURCE_DIR): no module outside a design's folder imports one of its imlui.skin.<design>.*
// modules, names <design>:: or compares a design with "<design>" in its code (comments may mention its look), except
// the files each design lists below with the reason.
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
    std::string qualifier; ///< "<design>::"
    std::string literal;   ///< "\"<design>\""
    std::set<std::string, std::less<>> allowed;
};

const std::vector<BuiltInDesign>& designs() {
    static const std::vector<BuiltInDesign> all = {
        {"fluent",
         "imlui/skin/fluent/",
         std::regex{R"(^\s*(export\s+)?import\s+imlui\.skin\.fluent\b)"},
         "fluent::",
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
         "material::",
         "\"material\"",
         {
             "imlui/skin/registry.cppm", // registers it built in, through registerSkin(name, design, factory)
             "imlui/skin/skin.cppm",     // the umbrella that exports the built-in skins
                                     // The theme layer's fallbackDesign: the name only (Theme::design's default, what
                                     // an unregistered name draws with), none of the design's data.
             "imlui/theme/theme.cppm",
             // The md:: widgets are Material's controls: called outside a skin, md::tokens() is material::tokens()
             // (the widgets and the skins are one layer).
             "imlui/widgets/tokens.cppm",
             // The Skin base class's bodies are Material's controls (the md:: widgets), the fallback every skin
             // inherits: Skin::name()'s default is "material".
             "imlui/skin/base.cppm",
             // "material" there is the Lua name of ThemePreset::Material (ImGui's style from the design), not the
             // design.
             "imlui/ui/enum_names.cppm",
             // The icon pack "material", an add-on of its own that the design names: the pack's name.
             "imlui/icons/material/linked.cppm",
             "imlui/icons/material/linked.cpp", // its archive's embedded:: namespace: imlui_icons_material::
         }},
    };
    return all;
}

/// `line` without its `//` comment (a `//` inside a string literal cuts it short too: that only checks less).
std::string_view code(std::string_view line) {
    const std::size_t comment = line.find("//");
    return comment == std::string_view::npos ? line : line.substr(0, comment);
}

/// Whether `line`'s code names `design`: imports one of its modules, names <design>::, or says "<design>".
bool names(const BuiltInDesign& design, std::string_view line) {
    const std::string c{code(line)};
    return std::regex_search(c, design.import) || c.find(design.qualifier) != std::string::npos ||
           c.find(design.literal) != std::string::npos;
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
        if (rel.starts_with(design.folder) || design.allowed.contains(rel)) continue;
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
    EXPECT_FALSE(names(material, "    md::button(label, variant, size, icon);")); // the md:: widgets aren't its data
    EXPECT_FALSE(names(material, "import imlui.widgets.button;"));
    EXPECT_FALSE(names(material, "import imlui.skin.fluent.design;"));
}
