// The optional features a program links: the ones its build named (imlui_add_app's FEATURES, imlui_set_features;
// cmake/ImluiFeatures.cmake), and no other; none named, the core alone. A feature is an add-on, like a skin: its
// modules, its files and its Lua part are a CMake target of its own (imlui's: src/imlui/features/<name>/, e.g.
// imlui_feature_notifications), so a program that doesn't use it carries none of it.
//
// imlui_core refers to no feature: the build generates linkedFeatures()'s definition for each program, an
// implementation unit of this module that lists the features it chose (imlui_app/<target>/imlui_features.cpp in its
// binary folder, written with its skins' list, as linkedSkins() is: imlui.skin.linked). The core reaches a feature only
// through its LinkedFeature: the Lua functions it adds to `imlui.native`, its part of the DSL (imlui:/imlui/_features/
// <name>.lua, in its files, run after the core's parts; native.features() lists the names), its files, and the hooks
// below, each called for every linked feature that has it.
// Declarations only: linked.cpp defines the rest (a module with a private fragment can have no other unit).
export module imlui.features.linked;

import std;

import lua;
import imgui;
import imlui.controls;
import imlui.platform.window;
import imlui.resources;
import imlui.resources.package;
import imlui.theme.skin_tokens;
import imlui.theme.theme;
import imlui.types.registry;

export namespace imlui {

/// A function a feature adds to `imlui.native` (`native.<name>`): run with C++ exceptions turned into Lua errors that
/// name it, as the core's own are.
struct FeatureFunction {
    const char* name = nullptr;
    lua::CFunction fn = nullptr;
};

/// How a feature's control is drawn by the skin test kit (FeatureControl): a label (with "##"), an icon name, its second
/// look (`on`: bars rather than lines, selected, ...) and a width in the md:: convention (0 natural, > 0 fixed, -1 fill).
struct FeatureControlArgs {
    const char* label = "";
    std::string_view icon;
    bool on = false;
    float width = 0.0f;
};

/// A control a feature draws through its look (a Chart, a Calendar): what the skin test kit draws under every skin the
/// program links, as it draws the skins' own controls (footprints, states, bounds, contrast). Drawn with the active
/// skin's look for the feature (imlui.features.looks).
struct FeatureControl {
    std::string_view name; ///< "chart", "chart bars": the kit's name for it, "<kind> <variant>"
    void (*draw)(const FeatureControlArgs&) = nullptr;
    /// Its size for the same arguments: the ImGui item draw() makes must be exactly this.
    ImVec2 (*size)(const FeatureControlArgs&) = nullptr;
    /// How far the active look may draw past the item rect (Skin::drawOutset()'s, for the feature's control); null:
    /// none.
    Outset (*outset)() = nullptr;
};

/// What a feature's look derives from (docs/extending.md, "Feature looks"): a skin interface the feature defines for
/// its controls (the charts' ChartLook), implemented once per skin (features/<name>/looks/<skin>.cppm, linked when a
/// program has both the feature and that skin), and once neutral, by the feature itself, drawn only through the active
/// skin's core controls and the shared tokens. imlui.features.looks finds the one for the active skin.
class FeatureLook {
public:
    virtual ~FeatureLook() = default;
};

/// A feature's look for one skin, as the build links it (imlui_feature_look, cmake/ImluiFeatures.cmake): the generated
/// list of a program (linkedLooks()) names the pairs of its features and skins (and their bases) that have one.
struct LinkedLook {
    std::string_view feature; ///< the feature's name ("charts")
    std::string_view skin;    ///< the skin it draws for ("material")
    std::unique_ptr<FeatureLook> (*make)() = nullptr;
};

/// What a feature does only in one backend, with that backend's libraries (imlui_feature_backend,
/// cmake/ImluiFeatures.cmake): linked into a program that has both, so a feature alone brings no library of a backend
/// (the file dialogs' system dialogs are SDL's, and gui's part). The generated list of a program
/// (linkedBackendParts()) names the pairs it has.
struct FeatureBackendPart {
    std::string_view feature; ///< the feature's name ("filedialogs")
    std::string_view backend; ///< "gui"
    /// Called when the app's backend is known, before its first Lua state, and when its window is gone: whether the app
    /// is shown in this one, so whether the feature uses the part. Null: nothing to do then.
    void (*use)(bool on) = nullptr;
    /// Its functions in `imlui.native`, after the features': in every Lua state of a program that links the part,
    /// whatever the app is shown in. Null for none.
    std::span<const FeatureFunction> (*functions)() = nullptr;
};

/// A skin built on another (imlui_skin(<name> BASE <base>)): its looks for the features it has none for are its base's,
/// then the base's base's, before the feature's neutral one.
struct LinkedSkinBase {
    std::string_view skin;
    std::string_view base;
};

/// A runtime permission a feature owns (permission(), requestPermission(): imlui.runtime.permissions), as the core's
/// own names are described there: the name exists only in a program that links the feature. Its manifest lines come
/// from the feature's build (imlui_feature_permission, cmake/ImluiAndroid.cmake).
struct FeaturePermission {
    std::string_view name; ///< what a script asks for: "notifications"
    /// The Android permissions to check and request together, from SDK level `androidSince` on; below it (and when
    /// empty) there is nothing to ask: granted.
    std::span<const std::string_view> android;
    int androidSince = 0;
    /// The key under Windows' CapabilityAccessManager\ConsentStore whose "Deny" blocks it; empty: none.
    std::string_view windowsConsentStore;
    /// Its Windows settings page (openAppSettings(name)); empty: the privacy overview.
    std::string_view windowsSettingsUri;
};

/// A name a feature brings, for the errors a program that doesn't link it gives: one of its Lua functions (`notify`),
/// or one of its permissions (`notifications`).
struct FeatureName {
    enum class Kind { Lua, Permission };
    Kind kind = Kind::Lua;
    std::string_view name;
    std::string_view feature;
};

/// A feature the build declared, linked in this program or not: its name (what FEATURES takes) and imlui_feature's
/// DESCRIPTION, one line (empty when it has none).
struct DeclaredFeature {
    std::string_view name;
    std::string_view description;
};

/// One feature, as its module describes it to the programs that link it (notifications': notifications::linkedFeature).
/// Every hook may be null: the feature has nothing to do then.
struct LinkedFeature {
    std::string_view name; ///< what FEATURES names, and what native.features() lists
    /// The runtime permissions it owns (imlui.runtime.permissions consults them after its own names).
    std::span<const FeaturePermission> permissions;
    /// Its functions in `imlui.native`, added to every Lua state's table.
    std::span<const FeatureFunction> (*functions)() = nullptr;
    /// A new Lua state is being made (the first load, a reload, a test's): drop what the previous state set up (an
    /// injected platform, ...). Called before the state's `imlui.native` is opened.
    void (*newState)() = nullptr;
    /// Engine::run is ending: close the platform's connections (a thread of its own, ...). A later run starts again.
    void (*shutdown)() = nullptr;
    /// The app's icon changed (ApplicationWindow's `icon`): its bytes as a PNG, empty for none (or not a PNG).
    void (*appIcon)(std::span<const std::byte> png) = nullptr;
    /// Whether the platform blocks the permission `name` (imlui.app.permissions' query on a desktop), for a permission
    /// the feature knows more of than the privacy settings: the notifications' switch in Windows' settings. False:
    /// not blocked, as far as the feature knows.
    bool (*permissionBlocked)(std::string_view name) = nullptr;
    /// Its resource packages (its Lua part, its editor definitions, data), which defaultConfig() mounts with the
    /// library's own.
    std::vector<ResourcePackage> (*packages)() = nullptr;
    /// Mounts its packages' files (a test harness, which mounts without defaultConfig()).
    void (*mount)(Resources&) = nullptr;
    /// Whether its packages hold a Lua part (imlui:/imlui/_features/<name>.lua), which the DSL runs and must find:
    /// false for files without one (twemoji's font and its license).
    bool luaPart = true;
    /// A color emoji font in its files (a full resource name), which every text face draws emoji from before the
    /// system's (setEmojiFonts(), set at static initialization): the twemoji feature's. Empty: none.
    std::string_view emojiFont{};
    /// Registers its element types (the charts' Plot) with a program's registry, after the built-in ones
    /// (registerLinkedFeatureTypes()).
    void (*registerTypes)(TypeRegistry&) = nullptr;
    /// The tokens its looks draw with ("chart.lineWidth": named `<feature>.<name>`), which a theme's and a design's
    /// `tokens` take while the feature is linked (imlui.theme.theme, registerFeatureTokens()).
    std::span<const TokenSpec> (*tokens)() = nullptr;
    /// The values of those tokens under a theme, in their order: the look of the theme's design's skin (or the neutral
    /// one), its defaults with the design's and the theme's overrides (tokensOf() lists them).
    std::vector<TokenResolved> (*tokenValues)(const Theme&) = nullptr;
    /// Its controls, for the skin test kit (a feature declared with CONTROLS has some).
    std::span<const FeatureControl> (*controls)() = nullptr;
    /// Lua: a sample of each of its element types, each followed by a comma and with the id `k_<Type>`
    /// (`Plot { id = "k_Plot", values = { 3, 1, 4 } },`), for the skin test kit's page of every registered type
    /// (SkinSwitch). Empty for a feature without elements.
    std::string_view sampleElements{};
    /// The app left the foreground (false) or came back (true), on a phone: the one is the last that runs until the
    /// other, so what mustn't go on meanwhile (a camera) stops here.
    void (*foreground)(bool on) = nullptr;
};

/// The features this program links, in the order its build listed them (a feature after those it depends on). Defined
/// by the unit the build generates for the program (see above), not by imlui_core.
[[nodiscard]] std::span<const LinkedFeature> linkedFeatures();

/// The backends this program links (the features declared with BACKEND: `gui`, `tui`), in the order its build
/// listed them: what the Engine can show the app in. Apart from linkedFeatures(), whose features are the app's extras.
/// Generated with it.
[[nodiscard]] std::span<const platform::Backend> linkedBackends();
/// The linked backend `name`, else (empty) the first one; null when there is none.
[[nodiscard]] const platform::Backend* linkedBackend(std::string_view name = {});

/// This program's features' parts for its backends: generated with linkedFeatures().
[[nodiscard]] std::span<const FeatureBackendPart> linkedBackendParts();
/// The part of the feature `feature` for the backend `backend`, or null when this program has none.
[[nodiscard]] const FeatureBackendPart* linkedBackendPart(std::string_view feature, std::string_view backend);
/// The app is shown in the backend `name` from now on (the Engine), or in none (empty): tells every part
/// (FeatureBackendPart::use). Without the call (a test harness, which has no window) no part is used.
void useBackendParts(std::string_view name);
/// The run is there to save a picture of the window (`--screenshot`): nobody uses the app, so a part leaves alone what
/// listens to the user (the microphone). Set by the Engine before useBackendParts().
void setScreenshotRun(bool on);
[[nodiscard]] bool isScreenshotRun();

/// The looks of this program's features for its skins and their bases, and the bases of its skins (imlui_skin's BASE):
/// generated with linkedFeatures(). imlui.features.looks registers them before any lookup.
[[nodiscard]] std::span<const LinkedLook> linkedLooks();
[[nodiscard]] std::span<const LinkedSkinBase> linkedSkinBases();

/// Registers every linked feature's element types (LinkedFeature::registerTypes) with `types`: where a program's
/// registry gets the built-in ones (the engine, the test harnesses), after them. Then reserves the linked features'
/// Lua names (TypeRegistry::reserveName): an app's registerType of one throws, naming the feature (an app's singleton of
/// one is allowed: scripts' bare name is the app's, `ui.<name>` the feature's). A name of a feature the program doesn't
/// link stays the app's to take.
void registerLinkedFeatureTypes(TypeRegistry& types);

/// The Lua names and permissions of every feature the build declared (imlui_feature's NAMES, imlui_feature_permission),
/// linked in this program or not: what the "isn't linked" errors are made from. Defined by a unit the build generates
/// at the end of its configure, the same for every program of the build (cmake/ImluiFeatures.cmake).
[[nodiscard]] std::span<const FeatureName> declaredFeatureNames();
/// Every feature the build declared, linked or not, in the order it declared them (a feature after those it depends on),
/// with its description: what the editor definitions of a program tell of the features it could add. Generated with
/// declaredFeatureNames().
[[nodiscard]] std::span<const DeclaredFeature> declaredFeatures();
/// The feature that declared `name` of `kind` (declaredFeatureNames()), or empty.
[[nodiscard]] std::string_view declaredFeatureOf(FeatureName::Kind kind, std::string_view name);

/// The linked feature `name`, or null.
[[nodiscard]] const LinkedFeature* linkedFeature(std::string_view name);
/// The permission `name` of a linked feature, or null.
[[nodiscard]] const FeaturePermission* linkedFeaturePermission(std::string_view name);

/// The resource packages of every linked feature, in order: what defaultConfig() adds to the library's own.
[[nodiscard]] std::vector<ResourcePackage> linkedFeaturePackages();
/// Mounts the files of every linked feature (LinkedFeature::mount), after the library's own.
void mountLinkedFeatures(Resources& resources);

/// The hooks, called for every linked feature that has one (LinkedFeature).
void featuresNewState();
void featuresShutdown();
void featuresForeground(bool on);
void featuresAppIcon(std::span<const std::byte> png);
[[nodiscard]] bool featuresBlockPermission(std::string_view name);

/// Where a feature's editor definitions are in its files: imlui:/definitions/features/<name>.lua, written next to
/// imlui.lua as feature_<name>.lua by the Lua definitions step (--lua-defs).
[[nodiscard]] std::string featureDefinitionsResource(std::string_view name);

} // namespace imlui
