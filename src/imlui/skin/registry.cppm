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
import imlui.color;
import imlui.controls;
import imlui.log;
import imlui.skin.base;
import imlui.skin.linked;
import imlui.theme.theme;

export namespace imlui {

/// Makes a skin; registered by name with registerSkin().
using SkinFactory = std::function<std::unique_ptr<Skin>()>;

/// The active skin: the one registered under theme().design (the default design's when no skin has that name or its
/// factory makes none; a skin that draws nothing, logged, when that one can't be made either). Called per control
/// per frame: two compares and a pointer read, except on the first call after the theme or a registration changed,
/// which resolves the name (and makes the skin when the name or its registration changed).
[[nodiscard]] const Skin& skin();

/// The name the active skin is registered under (skin()'s: an alias resolved to its skin's, "material" for a Lua design
/// built on Material); empty when no skin is. What a feature's look is looked up by (imlui.features.looks).
[[nodiscard]] std::string_view activeSkinName();

/// Registers `factory` under `name`, replacing a skin of that name (a linked one included). It takes effect from the
/// next ImGui frame (or the next skin() call, when no ImGui context exists), never in the middle of a frame: replacing
/// the active design's skin makes it again from the new factory. A factory that is empty or returns null draws with
/// the default design's skin. The design registered under `name` stays (registerDesign()); a name with none
/// draws with the default design's. A design alias of that name (a Lua design, registerSkinAlias()) is replaced: the
/// alias and its Design go, and the name is the skin's from then on.
void registerSkin(std::string name, SkinFactory factory);

/// Registers `design` under `name` (registerDesign(): from the next theme applied; the theme in effect, when it has
/// that design, is applied again), then `factory` as registerSkin(name, factory) does: a whole new design in one
/// call, `theme { design = name }` drawing its controls with the skin and the rest with the design.
void registerSkin(std::string name, Design design, SkinFactory factory);

/// Registers `name` as a design drawn by the skin of `base` (a registered skin, or another alias: its skin), as a Lua
/// design built on `base` is (`registerDesign(name, { base = ... })`, imlui.lua.design_table, which registers its Design
/// under `name` too). The skin is looked up now: an alias of an alias draws with the first one's skin, whatever is
/// registered later. Switching between designs of one skin keeps the skin's instance. Replaces an alias of that name;
/// false (nothing registered) when `base` is neither a skin nor an alias, or `name` is a skin's. Takes effect as
/// registerSkin() does.
bool registerSkinAlias(std::string name, std::string_view base);
/// Removes the alias `name`; false when there is none.
bool removeSkinAlias(std::string_view name);

/// Whether a skin is registered under `name` (skinNames(): a skin itself, not an alias).
[[nodiscard]] bool hasSkin(std::string_view name);

/// The skin a theme with `design = <design>` draws with: `design` itself when it is a skin, an alias's skin, nothing
/// when it is neither (what `theme { design = ... }` accepts: a name with a skin).
[[nodiscard]] std::optional<std::string> skinOf(std::string_view design);

/// A design a theme can name: a skin, or an alias of one (a Lua design).
struct DesignName {
    std::string name;
    std::string label; ///< Design::label, else the name
    std::string base;  ///< the design it was built on (Design::base); empty for a skin
    std::string skin;  ///< the skin that draws it (skinOf())
};
/// Every name `theme { design = ... }` accepts, sorted by name: the skins and the aliases (Lua's `designs()`).
[[nodiscard]] std::vector<DesignName> designNames();

/// The registered skin names, sorted: the skins the program's build chose ("material", "fluent", ...) and the app's
/// own.
[[nodiscard]] std::vector<std::string> skinNames();

/// Whether any skin is registered: false only in a program whose build chose `SKINS none` (imlui_set_skins(<target>
/// none): it links imlui and draws no UI) and that registered no skin of its own.
[[nodiscard]] bool hasAnySkin();

/// The error such a program gives where it needs a skin (`needs`: "a frame", "a theme", ...): "this program was built
/// with SKINS none ...", with how to choose skins. A frame (the Renderer, the Engine's run) and a theme
/// (`theme {}`, native setTheme) report it instead of drawing with no skin; skin() logs it once and gives a skin that draws nothing.
[[nodiscard]] std::string noSkinsError(std::string_view needs);

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// Last resort when neither the design's skin nor the default design's can be made (a factory that gives none, no skin
/// registered at all): draws nothing and measures nothing. A program that draws links at least one skin (its build
/// names them, cmake/ImluiSkins.cmake), so only an app that registers an empty factory for the default design gets
/// here, or a program built with SKINS none that asks for a skin anyway; resolve() logs it.
class NullSkin final : public Skin {
public:
    void focusRing(ImDrawList*, ImVec2, ImVec2, float) const override {}
    std::string_view name() const override { return {}; }
    std::span<const std::string_view> iconNames() const override { return {}; }
    bool button(const char*, ButtonVariant, ImVec2, std::string_view) const override { return false; }
    ImVec2 buttonSize(const char*, ButtonVariant, ImVec2, std::string_view) const override { return {}; }
    bool iconButton(const char*, std::string_view, IconButtonVariant, bool, bool, std::optional<Color>) const override {
        return false;
    }
    ImVec2 iconButtonSize() const override { return {}; }
    bool checkbox(const char*, bool*, bool) const override { return false; }
    ImVec2 checkboxSize(const char*) const override { return {}; }
    bool radio(const char*, bool) const override { return false; }
    ImVec2 radioSize(const char*) const override { return {}; }
    bool switchToggle(const char*, bool*, bool) const override { return false; }
    ImVec2 switchSize(const char*) const override { return {}; }
    ChipResult chip(const char*, bool, ChipVariant, std::string_view, bool) const override { return {}; }
    ImVec2 chipSize(const char*, bool, ChipVariant, std::string_view, bool) const override { return {}; }
    bool segmented(const char*, const std::vector<std::string>&, int*, float,
                   const std::vector<std::string>&) const override {
        return false;
    }
    ImVec2 segmentedSize(const std::vector<std::string>&, float) const override { return {}; }
    bool slider(const char*, double*, double, double, double, float, const char*) const override { return false; }
    ImVec2 sliderSize(float) const override { return {}; }
    void progress(float, float) const override {}
    ImVec2 progressSize(float) const override { return {}; }
    void circularProgress(float, float, float) const override {}
    ImVec2 circularProgressSize(float) const override { return {}; }
    void refreshIndicator(ImDrawList*, ImVec2, float, bool) const override {}
    float refreshIndicatorSize() const override { return 0.0f; }
    TextFieldResult textField(const char*, std::string&, const TextFieldOptions&) const override { return {}; }
    ImVec2 textFieldSize(const TextFieldOptions&) const override { return {}; }
    bool spinBox(const char*, double*, double, double, double, int, std::string_view, float, bool,
                 const FieldOptions&) const override {
        return false;
    }
    ImVec2 spinBoxSize(std::string_view, float, bool, const FieldOptions&) const override { return {}; }
    bool dropdown(const char*, const std::vector<std::string>&, int*, const DropdownOptions&,
                  const std::vector<std::string>&) const override {
        return false;
    }
    ImVec2 dropdownSize(const DropdownOptions&) const override { return {}; }
    bool colorField(const char*, Color*, std::string_view, bool, float, const FieldOptions&) const override {
        return false;
    }
    ImVec2 colorFieldSize(Color, std::string_view, float, const FieldOptions&) const override { return {}; }
    CalendarResult calendar(const char*, CalendarState&, const CalendarOptions&) const override { return {}; }
    ImVec2 calendarSize(const CalendarOptions&) const override { return {}; }
    DatePopupResult datePopup(const char*, ImVec2, ImVec2, DatePopupState&, const CalendarOptions&) const override {
        return {};
    }
    TimePopupResult timePopup(const char*, ImVec2, ImVec2, TimePopupState&, const TimePopupOptions&) const override {
        return {};
    }
    bool listItem(const char*, const ListItemOptions&) const override { return false; }
    ImVec2 listItemSize(const ListItemOptions&) const override { return {}; }
    bool expander(const char*, std::string_view, std::string_view, bool*, float) const override { return false; }
    ImVec2 expanderSize(std::string_view, float) const override { return {}; }
    bool menuItem(const char*, const MenuItemOptions&) const override { return false; }
    bool beginMenu(const char*, float) const override { return false; }
    SplitMenuResult beginSplitMenu(const char*, float) const override { return {}; }
    void endMenu() const override {}
    bool beginAnchoredMenu(const char*, ImVec2, ImVec2, float) const override { return false; }
    void endAnchoredMenu() const override {}
    bool tabs(const char*, const std::vector<TabInfo>&, int*, bool, float) const override { return false; }
    ImVec2 tabsSize(const std::vector<TabInfo>&, bool, float) const override { return {}; }
    bool navigationItem(const char*, std::string_view, std::string_view, bool, std::string_view, float) const override {
        return false;
    }
    ImVec2 navigationItemSize(float) const override { return {}; }
    bool navigationBarItem(const char*, std::string_view, std::string_view, bool, std::string_view,
                           float) const override {
        return false;
    }
    ImVec2 navigationBarItemSize(float) const override { return {}; }
    ImVec2 navigationBarSize(float) const override { return {}; }
    bool navigationRailItem(const char*, std::string_view, std::string_view, bool, std::string_view,
                            float) const override {
        return false;
    }
    ImVec2 navigationRailItemSize(float) const override { return {}; }
    bool beginModalDrawer(const char*, bool*, float) const override { return false; }
    void endModalDrawer() const override {}
    bool beginCard(const char*, CardVariant, float, float, float, std::optional<Color>, float) const override {
        return false;
    }
    void endCard() const override {}
    ImVec2 cardSize(float, float, float, float) const override { return {}; }
    bool beginDialog(const char*, bool*, float, std::string_view) const override { return false; }
    void endDialog() const override {}
    bool beginBottomSheet(const char*, bool*, const BottomSheetOptions&) const override { return false; }
    void endBottomSheet() const override {}
    SnackbarResult snackbar(const SnackbarContent&, float) const override { return {}; }
    void tooltip(std::string_view, TooltipAppearance) const override {}
    void divider(float, float, float) const override {}
    ImVec2 dividerSize(float) const override { return {}; }
    void verticalDivider(float, float, float) const override {}
    ImVec2 verticalDividerSize(float) const override { return {}; }
    void tableHeaderCell(std::string_view, float, const TableHeaderOptions&) const override {}
    void tableCell(std::string_view, float, std::optional<Color>, float) const override {}
    void brokenImage(ImVec2, ImVec2, float) const override {}
    std::optional<Color> applicationBackground() const override { return {}; }
    WindowChrome windowChrome() const override { return {}; }
    void windowShadow() const override {}
    float scrollViewRounding() const override { return 0.0f; }
    Overscroll overscroll() const override { return Overscroll::None; }
    Color navigationBarColor() const override { return {}; }
    Color navigationRailColor() const override { return {}; }
    TopAppBarChrome topAppBarChrome(TopAppBarVariant) const override { return {}; }
    TableChrome tableChrome() const override { return {}; }
    PickerChrome pickerChrome() const override { return {}; }
    Color separatorTextColor() const override { return {}; }
    std::optional<Color> linkColor() const override { return {}; }
    SnackbarTiming snackbarTiming() const override { return {}; }
    DialogActionsChrome dialogActionsChrome() const override { return {}; }
    TitleBarChrome titleBarChrome() const override { return {}; }
    bool captionButton(const char*, CaptionButton, ImVec2, bool) const override { return false; }
    DockChrome dockChrome() const override { return {}; }
    void dockTab(ImDrawList*, const DockTab&) const override {}
    void dockFloatingFrame(ImDrawList*, ImVec2, ImVec2, float) const override {}
};

const NullSkin nullSkin{};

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
    /// registerSkinAlias(): a design's name -> the skin that draws it.
    std::map<std::string, std::string, std::less<>> aliases;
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
    std::unique_ptr<Skin> owned; ///< null: nullSkin
    const Skin* skin = &nullSkin;
    std::string design;     ///< the skin's registry name it was made from ("" before the first resolve): an alias's skin
    std::uint64_t made = 0; ///< the SkinEntry::version of the registration it was made from
    std::uint64_t seen = 0; ///< Registry::version at the last resolve
    std::uint64_t generation = std::numeric_limits<std::uint64_t>::max(); ///< themeGeneration() it is current for
};

Active active;

void resolve() {
    Registry& reg = registry();
    active.seen = reg.version;
    if (reg.factories.empty()) {
        // SKINS none, and no skin of the app's own: said once, not at each theme change.
        static bool reported = false;
        if (!reported) log::error("{}: the controls draw nothing", noSkinsError("its controls"));
        reported = true;
        active.owned.reset();
        active.skin = &nullSkin;
        active.design.clear();
        active.made = 0;
        return;
    }
    std::string_view design = theme().design;
    if (design.empty()) design = defaultDesign(); // a theme made before the default was set: no warning
    // A design that is an alias draws with its skin: the same instance as the skin's own name, when it is in effect.
    if (const auto alias = reg.aliases.find(design); alias != reg.aliases.end()) design = alias->second;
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
    if (!made && design != defaultDesign()) {
        // The default design's skin instead.
        const auto fallback = reg.factories.find(defaultDesign());
        if (fallback != reg.factories.end() && fallback->second.make) made = fallback->second.make();
        if (made) log::warn("the skin factory of '{}' made no skin: using '{}'", design, defaultDesign());
    }
    if (!made) log::error("no skin could be made for design '{}': the controls draw nothing", design);
    active.owned = std::move(made);
    active.skin = active.owned ? active.owned.get() : &nullSkin;
    active.design = std::string{design};
    active.made = version;
}

/// Drops the alias `name` (registerSkin() of that name replacing a Lua design); whether there was one.
bool dropSkinAlias(Registry& reg, std::string_view name) {
    const auto it = reg.aliases.find(name);
    if (it == reg.aliases.end()) return false;
    reg.aliases.erase(it);
    return true;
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

std::string_view activeSkinName() {
    (void)skin();
    return active.design;
}

void registerSkin(std::string name, SkinFactory factory) {
    registerBuiltIns(); // first: a built-in registered later would replace this one
    Registry& reg = registry();
    if (dropSkinAlias(reg, name)) (void)unregisterDesign(name); // the Lua design's Design isn't the skin's
    ++reg.version;
    reg.factories.insert_or_assign(std::move(name), SkinEntry{std::move(factory), reg.version});
    reg.frame = ImGui::GetCurrentContext() ? std::optional{ImGui::GetFrameCount()} : std::nullopt;
}

void registerSkin(std::string name, Design design, SkinFactory factory) {
    registerBuiltIns();
    (void)dropSkinAlias(registry(), name); // before registerDesign(): the Design registered here is the skin's
    registerDesign(name, std::move(design));
    registerSkin(std::move(name), std::move(factory));
}

bool registerSkinAlias(std::string name, std::string_view base) {
    registerBuiltIns();
    Registry& reg = registry();
    if (reg.factories.contains(name)) return false;
    const std::optional<std::string> skinName = skinOf(base);
    if (!skinName) return false;
    ++reg.version;
    reg.aliases.insert_or_assign(std::move(name), *skinName);
    reg.frame = ImGui::GetCurrentContext() ? std::optional{ImGui::GetFrameCount()} : std::nullopt;
    return true;
}

bool removeSkinAlias(std::string_view name) {
    Registry& reg = registry();
    const auto it = reg.aliases.find(name);
    if (it == reg.aliases.end()) return false;
    reg.aliases.erase(it);
    ++reg.version;
    reg.frame = ImGui::GetCurrentContext() ? std::optional{ImGui::GetFrameCount()} : std::nullopt;
    return true;
}

bool hasSkin(std::string_view name) {
    registerBuiltIns();
    return registry().factories.contains(name);
}

std::optional<std::string> skinOf(std::string_view design) {
    registerBuiltIns();
    const Registry& reg = registry();
    if (reg.factories.contains(design)) return std::string{design};
    if (const auto it = reg.aliases.find(design); it != reg.aliases.end()) return it->second;
    return std::nullopt;
}

std::vector<DesignName> designNames() {
    registerBuiltIns();
    const Registry& reg = registry();
    std::vector<DesignName> out;
    const auto add = [&](const std::string& name, const std::string& skinName) {
        DesignName entry{.name = name, .label = name, .base = {}, .skin = skinName};
        if (hasDesign(name)) {
            const Design& design = designFor(name);
            if (!design.label.empty()) entry.label = design.label;
            entry.base = design.base;
        }
        out.push_back(std::move(entry));
    };
    for (const auto& [name, entry] : reg.factories)
        add(name, name);
    for (const auto& [name, skinName] : reg.aliases)
        add(name, skinName);
    std::ranges::sort(out, {}, &DesignName::name);
    return out;
}

std::vector<std::string> skinNames() {
    registerBuiltIns();
    std::vector<std::string> names;
    for (const auto& entry : registry().factories)
        names.push_back(entry.first);
    return names;
}

bool hasAnySkin() {
    registerBuiltIns();
    return !registry().factories.empty();
}

std::string noSkinsError(std::string_view needs) {
    return std::format("this program was built with SKINS none (a program that draws no UI) and has no skin for {}: "
                       "name the skins it draws with (imlui_add_app's SKINS, imlui_set_skins)",
                       needs);
}

} // namespace imlui
