// Module wrapper around the OS's notifications: show one (title, text; the app's icon, the default sound), replace it
// (same tag), cancel it, and hear when the user taps one this process showed. The cross-platform subset only: no
// scheduling, no actions, no launching a closed app with a payload.
//
// One implementation unit per platform, chosen in src/CMakeLists.txt:
//   notifications_android.cpp   NotificationManager through ImluiActivity (JNI), one channel named after the app
//   notifications_windows.cpp   WinRT toasts through raw COM, under an AppUserModelID registered in HKCU
//   notifications_linux.cpp     org.freedesktop.Notifications over D-Bus, the tap is the "default" action
//   notifications_other.cpp     none (macOS, iOS until they're ported): unavailable
//
// The payloads stay on the C++ side (imlui.app.notifications): a platform knows a notification by its tag alone.
// Main thread only, except the TapHandler, which may be called on any thread (the caller posts it to the main thread).
export module imlui.platform.notifications;

import std;

export namespace imlui::platform::notifications {

/// Who shows the notifications: from the ApplicationWindow's `org` and `app` (the storage's identity).
struct AppIdentity {
    /// A stable id for the app, e.g. "org.example.MyApp" (Windows: the AppUserModelID; Linux: the app_name hint).
    std::string id;
    /// The app's name as the user sees it (Windows: the AUMID's DisplayName; Android: the channel's name).
    std::string displayName;
    /// The app's icon as a PNG, or empty (Windows writes it next to the app's storage for the AUMID's IconUri;
    /// Android uses the launcher icon; Linux passes it as image data).
    std::vector<std::byte> iconPng;
    /// A writable folder of the app's (its storage folder), for files a platform needs (the icon on Windows).
    std::filesystem::path dataDir;
};

/// One notification. `tag` is the app's id for it: showing another with the same tag replaces it.
struct Notification {
    std::string tag;
    std::string title; ///< plain text
    std::string text;  ///< plain text, may be empty
};

/// Called when the user taps a notification that this process showed (never for one from an earlier run), with its
/// tag. May be called on any thread.
using TapHandler = std::function<void(std::string tag)>;

/// Whether notifications can be shown now.
enum class Availability {
    Available,  ///< show() works
    Blocked,    ///< the user switched them off for the app (Windows' settings); Android's permission is
                ///< imlui.app.permissions'
    Unavailable ///< this platform has none, or no service (Linux without a notification server)
};

/// Sets the platform up for `app` (Windows: registers the AUMID; Android: the channel; Linux: the D-Bus connection)
/// and installs `onTap`. Main thread, once the window is open; again with another identity re-initializes. False when
/// notifications are unavailable here.
bool initialize(const AppIdentity& app, TapHandler onTap);
/// Drops the connection and the handler; shown notifications stay. Safe without initialize().
void shutdown();
/// What show() would meet now. Before initialize(): Unavailable.
[[nodiscard]] Availability availability();
/// Shows `n`, replacing the one with the same tag (this run's or an earlier one's where the platform can). False when
/// it couldn't (unavailable, blocked, the OS refused). Linux: true once queued for the D-Bus thread, which never makes
/// the caller wait; a server that refuses it later is logged.
bool show(const Notification& n);
/// Removes the notification with `tag`, if it is still shown.
void cancel(std::string_view tag);
/// For tests: the connection to the OS's service drops, as when it goes away (Linux: the session bus connection
/// closes; the platform connects again). Elsewhere nothing.
void dropConnection();

} // namespace imlui::platform::notifications
