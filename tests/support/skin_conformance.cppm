// The skins the skin conformance suite (tests/skin_conformance_test.cpp, SkinConformanceTest) runs, each its
// parameter: the built-in designs ("material" and "fluent", the ones the library registers itself), and any skin a test
// file adds with addConformanceSkin(). Test-only.
//
// A test file adds its own skin with one declaration at namespace scope, before main() (static initialization, so it is
// there when GoogleTest expands the suite's parameters in InitGoogleTest):
//
//   import imlui.test.skin_conformance;
//   const bool flatInSuite = imlui::test::addConformanceSkin(
//       {.name = "flat", .design = flatDesign(), .factory = [] { return std::make_unique<FlatSkin>(); }});
//
// The suite registers it (registerSkin(name, design, factory), or registerSkin(name, factory) without a design) when
// one of its tests starts, not before: a skin a test adds isn't in skinNames() for the tests outside the suite.
export module imlui.test.skin_conformance;

import std;

import imlui.skin.base;
import imlui.skin.registry;
import imlui.theme.theme;

export namespace imlui::test {

/// A skin under test: the name `theme { design = ... }` picks it by and, for a skin the library doesn't register, how
/// to make it.
struct ConformanceSkin {
    std::string name;
    /// Its design (seed, tokens, type ramp, fonts, icons, ImGui style); none: Material's.
    std::optional<Design> design{};
    /// Makes the skin; empty for a built-in (the library registered it).
    SkinFactory factory{};
};

/// Prints the skin's name (GoogleTest's messages name a test's parameter with it).
void PrintTo(const ConformanceSkin& skin, std::ostream* os);

/// The designs the library itself registers, which the suite always runs: "material" and "fluent".
inline constexpr std::array<std::string_view, 2> builtInSkins{"fluent", "material"};

/// Adds `skin` to the suite (a name already there replaces it). Returns true, for a namespace-scope initializer.
bool addConformanceSkin(ConformanceSkin skin);

/// The suite's parameters: the built-in skins, then those added, in the order added.
[[nodiscard]] std::vector<ConformanceSkin> conformanceSkins();

/// skinNames() as it was the first time this was called: the suite calls it while GoogleTest expands its parameters,
/// before any test registered a skin of its own, so these are the skins the library registers.
[[nodiscard]] const std::vector<std::string>& librarySkinNames();

/// Registers `skin` (a built-in: nothing to do).
void registerConformanceSkin(const ConformanceSkin& skin);

} // namespace imlui::test

module :private;

namespace imlui::test {

namespace {

std::vector<ConformanceSkin>& added() {
    static std::vector<ConformanceSkin> skins;
    return skins;
}

} // namespace

void PrintTo(const ConformanceSkin& skin, std::ostream* os) { *os << '"' << skin.name << '"'; }

bool addConformanceSkin(ConformanceSkin skin) {
    auto& skins = added();
    std::erase_if(skins, [&](const ConformanceSkin& s) { return s.name == skin.name; });
    skins.push_back(std::move(skin));
    return true;
}

std::vector<ConformanceSkin> conformanceSkins() {
    (void)librarySkinNames(); // taken now, before any test runs
    std::vector<ConformanceSkin> out;
    for (const std::string_view name : builtInSkins)
        out.push_back({.name = std::string{name}});
    for (const ConformanceSkin& s : added()) {
        std::erase_if(out, [&](const ConformanceSkin& o) { return o.name == s.name; });
        out.push_back(s);
    }
    return out;
}

const std::vector<std::string>& librarySkinNames() {
    static const std::vector<std::string> names = skinNames();
    return names;
}

void registerConformanceSkin(const ConformanceSkin& skin) {
    if (!skin.factory) return;
    if (skin.design)
        registerSkin(skin.name, *skin.design, skin.factory);
    else
        registerSkin(skin.name, skin.factory);
}

} // namespace imlui::test
