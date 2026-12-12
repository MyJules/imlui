// The runtime permissions' vocabulary and rules, without any OS call: the names a script asks for (`camera`,
// `photos`, ... or a full `android.permission.X`), the statuses it gets back, the Android permissions each name stands
// for at each SDK level and how their states combine into one status, the Windows privacy settings that can block one,
// and the list the app declared at build time (imlui_add_app's PERMISSIONS: declarePermissions, called before main by
// a source file CMake generates). A linked optional feature adds its own names (LinkedFeature::permissions:
// `notifications`, the notifications feature's), consulted after the core's: a program without the feature doesn't
// know the name, and its error says which feature brings it. imlui.app.permissions asks the OS (imlui.platform.permissions) and keeps the cache,
// the request queue and the injected statuses; the Lua functions are permission(), requestPermission() and
// openAppSettings().
//
// Main thread only, but declarePermissions (static initialization, before main).
export module imlui.runtime.permissions;

import std;

import imlui.features.linked;
import imlui.platform.leak_report;

export namespace imlui {

/// Registers the permissions the app declared at build time (imlui_add_app's PERMISSIONS, as written: short names or
/// full `android.permission.X` names). From then on, permission() and requestPermission() raise for a name not in
/// it. Copies the names; a second call adds to the first. Called before main by a source file CMake generates.
void declarePermissions(std::initializer_list<std::string_view> names);

} // namespace imlui

export namespace imlui::permissions {

/// Where a permission is, as a script sees it.
enum class Status {
    Granted, ///< the app may use it
    Prompt,  ///< not granted; requestPermission() shows the system's dialog
    Denied,  ///< refused, but the app may ask again
    Blocked, ///< refused for good (or by a system setting): only the system settings can grant it
    Limited, ///< partly granted: approximate location only, or only the photos the user picked
};

/// The status's name in Lua: "granted", "prompt", "denied", "blocked", "limited".
[[nodiscard]] std::string_view statusName(Status status);
/// The status named `name` (statusName's), nullopt for any other name.
[[nodiscard]] std::optional<Status> statusNamed(std::string_view name);

/// The core's short names, in the order the docs and the messages list them. A linked feature adds its own
/// (LinkedFeature::permissions), which isKnown() and the functions below take too.
inline constexpr std::array<std::string_view, 7> knownNames = {
    "camera", "microphone", "location", "photos", "contacts", "bluetooth", "internet",
};
/// The prefix of a full Android permission name, which passes through as it is.
inline constexpr std::string_view androidPrefix = "android.permission.";

/// Whether `name` is a short name (the core's or a linked feature's) or a full `android.permission.X` name.
[[nodiscard]] bool isKnown(std::string_view name);
/// The error for a name isKnown() rejects: "unknown permission 'camra' (camera, microphone, ...)", or for a feature's
/// name when that feature isn't linked: "permission 'notifications' is the notifications feature's, which isn't
/// linked in this program: add it to the program's FEATURES (...)".
[[nodiscard]] std::string unknownMessage(std::string_view name);
/// The error for a name the app didn't declare: "permission 'camera' isn't declared: add it to imlui_add_app's
/// PERMISSIONS".
[[nodiscard]] std::string undeclaredMessage(std::string_view name);

/// The names declarePermissions() registered, or nullopt when it wasn't called (an app not built with
/// imlui_add_app, a test).
[[nodiscard]] std::optional<std::vector<std::string>> declared();
/// Whether `name` may be used: no list was declared, or it is in it (as written).
[[nodiscard]] bool isDeclared(std::string_view name);
/// Replaces the declared list (nullopt: none, as before any declarePermissions()). For tests.
void setDeclared(std::optional<std::vector<std::string>> names);

/// A permission's state as ImluiActivity.permissionStates() reports it, in its numbers.
enum class AndroidState { Granted = 0, Prompt = 1, Denied = 2, Blocked = 3, Undeclared = 4 };

/// How the states of an AndroidMapping's permissions make one status.
enum class AndroidRule {
    All,          ///< all granted: granted; else any blocked: blocked; any denied: denied; else prompt
    FullOrLimited ///< the first granted: granted; else the second granted: limited; else as All
};

/// What a name stands for on Android at one SDK level.
struct AndroidMapping {
    /// The manifest permissions (android.permission.X) to check and request together. Empty: nothing to ask, always
    /// granted (internet, an install-time permission; notifications before Android 13; bluetooth before Android 12).
    std::vector<std::string> permissions;
    AndroidRule rule = AndroidRule::All;
    friend bool operator==(const AndroidMapping&, const AndroidMapping&) = default;
};

/// The Android permissions `name` (isKnown) stands for on SDK level `sdk` (SDL_GetAndroidSDKVersion()).
[[nodiscard]] AndroidMapping androidMapping(std::string_view name, int sdk);
/// The status the states of a mapping's permissions (in its order) make, by `rule`; nullopt when one is undeclared.
[[nodiscard]] std::optional<Status> combineAndroid(AndroidRule rule, std::span<const AndroidState> states);
/// The state for one of ImluiActivity's numbers; an unknown number is Prompt.
[[nodiscard]] AndroidState androidState(int number);

/// The key under Windows' CapabilityAccessManager\ConsentStore whose `Value` "Deny" blocks `name` (the privacy
/// settings: "webcam", "microphone", "location"); empty for a name no such setting blocks.
[[nodiscard]] std::string_view windowsConsentStore(std::string_view name);
/// The Windows settings page for `name`: its privacy page (`ms-settings:privacy-webcam`, ...), a linked feature's page,
/// or the privacy overview (also for nullopt).
[[nodiscard]] std::string_view windowsSettingsUri(std::optional<std::string_view> name);

} // namespace imlui::permissions

module :private;

namespace imlui::permissions {

namespace {

/// The declared list, from static initialization on (declarePermissions runs before main, from another file: a
/// function-local static is there whatever the order). Kept for the whole process.
std::optional<std::vector<std::string>>& declaredList() {
    static auto* const list = platform::newUntilExit<std::optional<std::vector<std::string>>>();
    return *list;
}

std::string android(std::string_view name) { return std::string{androidPrefix} + std::string{name}; }

} // namespace

std::string_view statusName(Status status) {
    switch (status) {
    case Status::Granted: return "granted";
    case Status::Prompt: return "prompt";
    case Status::Denied: return "denied";
    case Status::Blocked: return "blocked";
    case Status::Limited: return "limited";
    }
    return "prompt";
}

std::optional<Status> statusNamed(std::string_view name) {
    for (const Status s : {Status::Granted, Status::Prompt, Status::Denied, Status::Blocked, Status::Limited})
        if (statusName(s) == name) return s;
    return std::nullopt;
}

bool isKnown(std::string_view name) {
    if (name.starts_with(androidPrefix)) return name.size() > androidPrefix.size();
    return std::ranges::contains(knownNames, name) || linkedFeaturePermission(name) != nullptr;
}

std::string unknownMessage(std::string_view name) {
    if (const std::string_view feature = declaredFeatureOf(FeatureName::Kind::Permission, name); !feature.empty())
        return std::format("permission '{}' is the {} feature's, which isn't linked in this program: add it to the "
                           "program's FEATURES (imlui_add_app(<target> ... FEATURES {}))",
                           name, feature, feature);
    std::string known;
    for (const std::string_view n : knownNames)
        known += std::string{n} + ", ";
    for (const LinkedFeature& f : linkedFeatures())
        for (const FeaturePermission& p : f.permissions)
            known += std::string{p.name} + ", ";
    return std::format("unknown permission '{}' ({}or a full android.permission.X name)", name, known);
}

std::string undeclaredMessage(std::string_view name) {
    return std::format("permission '{}' isn't declared: add it to imlui_add_app's PERMISSIONS", name);
}

std::optional<std::vector<std::string>> declared() { return declaredList(); }

bool isDeclared(std::string_view name) {
    const auto& list = declaredList();
    return !list || std::ranges::contains(*list, name);
}

void setDeclared(std::optional<std::vector<std::string>> names) { declaredList() = std::move(names); }

AndroidMapping androidMapping(std::string_view name, int sdk) {
    if (name.starts_with(androidPrefix)) return {{std::string{name}}};
    if (const FeaturePermission* p = linkedFeaturePermission(name)) {
        if (sdk < p->androidSince) return {};
        return {{p->android.begin(), p->android.end()}};
    }
    if (name == "camera") return {{android("CAMERA")}};
    if (name == "microphone") return {{android("RECORD_AUDIO")}};
    if (name == "contacts") return {{android("READ_CONTACTS")}};
    if (name == "location")
        return {{android("ACCESS_FINE_LOCATION"), android("ACCESS_COARSE_LOCATION")}, AndroidRule::FullOrLimited};
    if (name == "photos") {
        if (sdk >= 34)
            return {{android("READ_MEDIA_IMAGES"), android("READ_MEDIA_VISUAL_USER_SELECTED")},
                    AndroidRule::FullOrLimited};
        if (sdk == 33) return {{android("READ_MEDIA_IMAGES")}};
        return {{android("READ_EXTERNAL_STORAGE")}};
    }
    if (name == "bluetooth")
        return sdk >= 31 ? AndroidMapping{{android("BLUETOOTH_CONNECT"), android("BLUETOOTH_SCAN")}} : AndroidMapping{};
    return {}; // internet: install-time, always granted
}

std::optional<Status> combineAndroid(AndroidRule rule, std::span<const AndroidState> states) {
    if (std::ranges::contains(states, AndroidState::Undeclared)) return std::nullopt;
    if (states.empty() || std::ranges::all_of(states, [](AndroidState s) { return s == AndroidState::Granted; }))
        return Status::Granted;
    if (rule == AndroidRule::FullOrLimited) {
        if (states[0] == AndroidState::Granted) return Status::Granted;
        if (states.size() > 1 && states[1] == AndroidState::Granted) return Status::Limited;
    }
    if (std::ranges::contains(states, AndroidState::Blocked)) return Status::Blocked;
    if (std::ranges::contains(states, AndroidState::Denied)) return Status::Denied;
    return Status::Prompt;
}

AndroidState androidState(int number) {
    return number >= 0 && number <= 4 ? static_cast<AndroidState>(number) : AndroidState::Prompt;
}

std::string_view windowsConsentStore(std::string_view name) {
    if (const FeaturePermission* p = linkedFeaturePermission(name)) return p->windowsConsentStore;
    if (name == "camera") return "webcam";
    if (name == "microphone") return "microphone";
    if (name == "location") return "location";
    return {};
}

std::string_view windowsSettingsUri(std::optional<std::string_view> name) {
    if (!name) return "ms-settings:privacy";
    if (const FeaturePermission* p = linkedFeaturePermission(*name))
        return p->windowsSettingsUri.empty() ? "ms-settings:privacy" : p->windowsSettingsUri;
    if (*name == "camera") return "ms-settings:privacy-webcam";
    if (*name == "microphone") return "ms-settings:privacy-microphone";
    if (*name == "location") return "ms-settings:privacy-location";
    if (*name == "contacts") return "ms-settings:privacy-contacts";
    return "ms-settings:privacy";
}

} // namespace imlui::permissions

namespace imlui {

void declarePermissions(std::initializer_list<std::string_view> names) {
    auto& list = permissions::declaredList();
    if (!list) list.emplace();
    for (const std::string_view n : names)
        if (!std::ranges::contains(*list, n)) list->emplace_back(n);
}

} // namespace imlui
