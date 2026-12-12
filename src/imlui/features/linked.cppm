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
import imlui.resources;
import imlui.resources.package;

export namespace imlui {

/// A function a feature adds to `imlui.native` (`native.<name>`): run with C++ exceptions turned into Lua errors that
/// name it, as the core's own are.
struct FeatureFunction {
    const char* name = nullptr;
    lua::CFunction fn = nullptr;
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
};

/// The features this program links, in the order its build listed them (a feature after those it depends on). Defined
/// by the unit the build generates for the program (see above), not by imlui_core.
[[nodiscard]] std::span<const LinkedFeature> linkedFeatures();

/// The Lua names and permissions of every feature the build declared (imlui_feature's NAMES, imlui_feature_permission),
/// linked in this program or not: what the "isn't linked" errors are made from. Defined by a unit the build generates
/// at the end of its configure, the same for every program of the build (cmake/ImluiFeatures.cmake).
[[nodiscard]] std::span<const FeatureName> declaredFeatureNames();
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
void featuresAppIcon(std::span<const std::byte> png);
[[nodiscard]] bool featuresBlockPermission(std::string_view name);

/// Where a feature's editor definitions are in its files: imlui:/definitions/features/<name>.lua, written next to
/// imlui.lua as feature_<name>.lua by the Lua definitions step (--lua-defs).
[[nodiscard]] std::string featureDefinitionsResource(std::string_view name);

} // namespace imlui
