// A design lives with its skin: no code outside src/imlui/skin/fluent/ knows the Fluent design, so a new design is
// added by registering it (registerSkin(name, design, factory)), with no edit to the theme, icon, Lua or element code.
// The sources are read from the source tree (IMLUI_SOURCE_DIR): no module outside the Fluent folder imports a
// imlui.skin.fluent.* module, and none names fluent:: or compares a design with "fluent" in its code (comments may
// mention Fluent's look), except the registry's built-in registration and the imlui.skin umbrella.
#include <gtest/gtest.h>

import std;

namespace {

namespace fs = std::filesystem;

/// The files allowed to know the Fluent design, relative to src/ with '/' separators, and why.
const std::set<std::string, std::less<>> allowed = {
    "imlui/skin/registry.cppm", // registers it built in, through registerSkin(name, design, factory)
    "imlui/skin/skin.cppm",     // the umbrella that exports the built-in skins
};

/// `line` without its `//` comment (a `//` inside a string literal cuts it short too: that only checks less).
std::string_view code(std::string_view line) {
    const std::size_t comment = line.find("//");
    return comment == std::string_view::npos ? line : line.substr(0, comment);
}

/// Whether `line`'s code names the Fluent design: imports one of its modules, names fluent::, or says "fluent".
bool namesFluent(std::string_view line) {
    static const std::regex fluentImport{R"(^\s*(export\s+)?import\s+imlui\.skin\.fluent\b)"};
    const std::string c{code(line)};
    return std::regex_search(c, fluentImport) || c.find("fluent::") != std::string::npos ||
           c.find("\"fluent\"") != std::string::npos;
}

} // namespace

TEST(DesignIsolation, OnlyTheFluentFolderKnowsTheFluentDesign) {
    const fs::path src{IMLUI_SOURCE_DIR};
    ASSERT_TRUE(fs::is_directory(src / "imlui" / "skin" / "fluent")) << src;
    std::size_t files = 0;
    std::vector<std::string> offenders;
    for (const auto& entry : fs::recursive_directory_iterator{src}) {
        const fs::path& path = entry.path();
        if (!entry.is_regular_file() || (path.extension() != ".cppm" && path.extension() != ".cpp")) continue;
        const std::string rel = path.lexically_relative(src).generic_string();
        if (rel.starts_with("imlui/skin/fluent/") || allowed.contains(rel)) continue;
        ++files;
        std::ifstream in{path};
        std::string line;
        for (int n = 1; std::getline(in, line); ++n)
            if (namesFluent(line)) offenders.push_back(std::format("{}:{}: {}", rel, n, line));
    }
    EXPECT_GT(files, 100u); // the walk found the sources
    for (const std::string& o : offenders)
        ADD_FAILURE() << "knows the Fluent design outside src/imlui/skin/fluent/: " << o;
}

// The check itself: what it catches and what it lets through.
TEST(DesignIsolation, TheCheckSeesImportsAndCode) {
    EXPECT_TRUE(namesFluent("import imlui.skin.fluent.colors;"));
    EXPECT_TRUE(namesFluent("export import imlui.skin.fluent.design;"));
    EXPECT_TRUE(namesFluent("    if (t.design == \"fluent\") x();"));
    EXPECT_TRUE(namesFluent("    t.seed = fluent::webBrandKey;"));
    EXPECT_FALSE(namesFluent("// under design \"fluent\", fluent::Colors"));
    EXPECT_FALSE(namesFluent("/// Fluent's ToastTitle"));
    EXPECT_FALSE(namesFluent("import imlui.skin.base;"));
    EXPECT_FALSE(namesFluent("    \"its icon under design \\\"fluent\\\"\";")); // an escaped quote in a doc string
}
