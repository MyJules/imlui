// The notifications feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_notifications, named by imlui_add_app's FEATURES or imlui_set_features: `notifications`) lists in its
// generated linkedFeatures(), so `imlui.native` gets its functions, the DSL runs its part (notify, cancelNotification,
// onNotification) and the core calls its hooks. Declarations only: linked.cpp defines them in the target that holds the
// feature's files (imlui.embedded.imlui_feature_notifications), as a skin's linked.cpp does.
export module imlui.features.notifications.linked;

import std;

import imlui.features.linked;
import imlui.features.notifications.lua_functions;
import imlui.resources;
import imlui.resources.package;

export namespace imlui::notifications {

/// A new Lua state: its injected platform (native.injectNotifications) goes.
void newState();
/// Engine::run ends: the platform's connection (and Linux's listening thread) closes; shown ones stay.
void shutdownFeature();
/// The app's icon, for the platforms that show it (setIconPng).
void appIcon(std::span<const std::byte> png);
/// `notifications` is blocked when the platform says so (Windows: the app's switch in the notification settings).
[[nodiscard]] bool permissionBlocked(std::string_view name);
/// The feature's files: its Lua part (imlui:/imlui/_features/notifications.lua) and its editor definitions
/// (imlui:/definitions/features/notifications.lua), from resources.lua.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// The permission `notifications`: POST_NOTIFICATIONS from Android 13 on (granted before), the notification settings
/// on Windows; its manifest line is the build's (src/imlui/features/notifications/CMakeLists.txt).
inline constexpr std::array<std::string_view, 1> androidPermissions{"android.permission.POST_NOTIFICATIONS"};
inline constexpr std::array<FeaturePermission, 1> permissions{{{
    .name = "notifications",
    .android = androidPermissions,
    .androidSince = 33,
    .windowsConsentStore = {}, // no privacy setting: Windows' notification settings, which permissionBlocked() reads
    .windowsSettingsUri = "ms-settings:notifications",
}}};

/// The notifications in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "notifications",
    .permissions = permissions,
    .functions = &luaFunctions,
    .newState = &newState,
    .shutdown = &shutdownFeature,
    .appIcon = &appIcon,
    .permissionBlocked = &permissionBlocked,
    .packages = &packages,
    .mount = &mount,
};

} // namespace imlui::notifications
