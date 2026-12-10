// The skin registry: skin() is the active skin, the one registered under theme().design; registerSkin() adds one,
// with its design (imlui.theme.theme's Design: tokens, seed, type ramp, fonts, icons, ImGui style) when it has one.
// The skins the program's build chose (imlui.skin.linked: "material", "fluent", an app's own, in the order its build
// listed them) are registered through registerSkin(name, design, factory) like an app's own, at static
// initialization, before main(): the first theme applied finds them. The first one is the default design (the theme
// layer's defaultDesign(): Theme::design's default, what an unregistered name draws with); no skin is built in.
//
// The active skin: skin() is resolved from theme().design when the theme generation moved, so a design switches
// with the theme, between frames (themeGeneration() moves only in applyPendingTheme()), never mid-frame. The theme
// keeps only the name: imlui.theme can't import the skins (the widgets import the theme, and Skin calls the
// widgets), and a lookup here, keyed by the generation, needs no hook in applyPendingTheme() nor a call from every
// place that applies a theme (the engine, the tests). A registration is resolved again too, from the first skin()
// call of a later ImGui frame (ImGui::GetFrameCount() moved since registerSkin()), so a skin registered or replaced
// mid-frame doesn't switch in the middle of that frame. Main thread only, like the theme.
export module imlui.skin.registry;

import std;

import imgui;
import imlui.log;
import imlui.skin.base;
import imlui.skin.linked;
import imlui.theme.theme;

export namespace imlui {

/// Makes a skin; registered by name with registerSkin().
using SkinFactory = std::function<std::unique_ptr<Skin>()>;

/// The active skin: the one registered under theme().design (the default design's when no skin has that name; the base
/// Skin, which draws Material, when that one isn't registered either). Called per control
/// per frame: two compares and a pointer read, except on the first call after the theme or a registration changed,
/// which resolves the name (and makes the skin when the name or its registration changed).
[[nodiscard]] const Skin& skin();

/// Registers `factory` under `name`, replacing a skin of that name (a linked one included). It takes effect from the
/// next ImGui frame (or the next skin() call, when no ImGui context exists), never in the middle of a frame: replacing
/// the active design's skin makes it again from the new factory. A factory that is empty or returns null draws with
/// the base Skin (Material's drawing). The design registered under `name` stays (registerDesign()); a name with none
/// draws with the default design's.
void registerSkin(std::string name, SkinFactory factory);

/// Registers `design` under `name` (registerDesign(): from the next theme applied; the theme in effect, when it has
/// that design, is applied again), then `factory` as registerSkin(name, factory) does: a whole new design in one
/// call, `theme { design = name }` drawing its controls with the skin and the rest with the design.
void registerSkin(std::string name, Design design, SkinFactory factory);

/// Whether a skin is registered under `name` (what `theme { design = ... }` accepts).
[[nodiscard]] bool hasSkin(std::string_view name);

/// The registered skin names, sorted: the skins the program's build chose ("material", "fluent", ...) and the app's
/// own.
[[nodiscard]] std::vector<std::string> skinNames();

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// Last resort when a factory gives no skin or no skin is registered under the name: the base class, which draws
/// Material.
const Skin baseFallback{};

/// A registered skin: its factory, and the Registry::version it was registered at. Not `Entry`: imported
/// imlui.theme.font_library has a std::map<std::string, Entry, std::less<>> of its own `imlui::(anonymous)::Entry`,
/// with the Itanium ABI (Linux, Android) clang 22 emits both maps' hidden-friend iterator operator!= under one mangled
/// name and fails ("definition with same mangled name"): anonymous-namespace types of different modules clash there.
struct SkinEntry {
    SkinFactory make;
    std::uint64_t version = 0;
};

struct Registry {
    std::map<std::string, SkinEntry, std::less<>> factories;
    /// Moves on every registerSkin(): skin() resolves again once the frame of `frame` is over (the active skin is made
    /// again only when its own registration is the one that changed).
    std::uint64_t version = 0;
    /// ImGui::GetFrameCount() at the last registerSkin(); nullopt when it had no ImGui context (no frame in progress).
    std::optional<int> frame;
};

Registry& registry() {
    static Registry r;
    return r;
}

/// Registers the skins the program links once, through the public registerSkin(), as an app registers its own, in
/// the order its build listed them (linkedSkins(): code the build generates for the program, so imlui_core imports
/// none of them), after making the first one the theme layer's default design. Every entry point calls it first, so
/// an app's registration of a linked name (made after it) replaces the linked one.
void registerBuiltIns() {
    static bool done = false;
    if (done) return;
    done = true;
    const std::span<const LinkedSkin> skins = linkedSkins();
    if (!skins.empty()) setDefaultDesign(std::string{skins.front().name});
    for (const LinkedSkin& linked : skins)
        if (linked.add) linked.add();
}

/// At static initialization, before main(): a theme applied before the first skin() call (a test's setTheme(), the
/// engine's first theme) finds the linked skins' designs registered, and text measured before the first theme applies
/// has the default design's type scale (registerDesign() of the default theme's design). This may run before
/// the globals of the modules it calls are initialized: the order of initialization across modules follows the link
/// order, not the imports (a program's own objects come first, the generated list of linked skins among them, and
/// the archives' members after in the order they're pulled in). So everything it reaches keeps its state in
/// function-local statics or constants: the registry here, the theme's design table, theme in effect and type scale
/// (imlui.theme.theme, imlui.theme.typography), and each LinkedSkin::add (Fluent's builds its design from constants
/// and function-local statics).
[[maybe_unused]] const bool builtInsRegistered = (registerBuiltIns(), true);

/// The skin in effect and what it was resolved from.
struct Active {
    std::unique_ptr<Skin> owned; ///< null: baseFallback
    const Skin* skin = &baseFallback;
    std::string design;     ///< the registry name it was made from ("" before the first resolve)
    std::uint64_t made = 0; ///< the SkinEntry::version of the registration it was made from
    std::uint64_t seen = 0; ///< Registry::version at the last resolve
    std::uint64_t generation = std::numeric_limits<std::uint64_t>::max(); ///< themeGeneration() it is current for
};

Active active;

void resolve() {
    Registry& reg = registry();
    active.seen = reg.version;
    std::string_view design = theme().design;
    if (design.empty()) design = defaultDesign(); // a theme made before the default was set: no warning
    auto it = reg.factories.find(design);
    if (it == reg.factories.end() && design != defaultDesign()) {
        log::warn("theme design '{}' is not a registered skin: using '{}'", design, defaultDesign());
        design = defaultDesign();
        it = reg.factories.find(design);
    }
    const std::uint64_t version = it != reg.factories.end() ? it->second.version : 0;
    if (design == active.design && version == active.made) return; // same skin: keep its instance
    std::unique_ptr<Skin> made;
    if (it != reg.factories.end() && it->second.make) made = it->second.make();
    if (!made && it != reg.factories.end()) log::warn("the skin factory of '{}' made no skin: using Material", design);
    active.owned = std::move(made);
    active.skin = active.owned ? active.owned.get() : &baseFallback;
    active.design = std::string{design};
    active.made = version;
}

} // namespace

const Skin& skin() {
    registerBuiltIns();
    const std::uint64_t generation = themeGeneration();
    if (active.generation != generation) {
        active.generation = generation;
        resolve();
    } else if (const Registry& reg = registry(); reg.version != active.seen) {
        // A registration since the last resolve: from the next frame on (a frame never switches skins mid-way).
        if (!reg.frame || !ImGui::GetCurrentContext() || ImGui::GetFrameCount() != *reg.frame) resolve();
    }
    return *active.skin;
}

void registerSkin(std::string name, SkinFactory factory) {
    registerBuiltIns(); // first: a built-in registered later would replace this one
    Registry& reg = registry();
    ++reg.version;
    reg.factories.insert_or_assign(std::move(name), SkinEntry{std::move(factory), reg.version});
    reg.frame = ImGui::GetCurrentContext() ? std::optional{ImGui::GetFrameCount()} : std::nullopt;
}

void registerSkin(std::string name, Design design, SkinFactory factory) {
    registerDesign(name, std::move(design));
    registerSkin(std::move(name), std::move(factory));
}

bool hasSkin(std::string_view name) {
    registerBuiltIns();
    return registry().factories.contains(name);
}

std::vector<std::string> skinNames() {
    registerBuiltIns();
    std::vector<std::string> names;
    for (const auto& entry : registry().factories)
        names.push_back(entry.first);
    return names;
}

} // namespace imlui
