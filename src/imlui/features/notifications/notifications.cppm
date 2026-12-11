// The app's notifications, behind the Lua functions notify(), cancelNotification() and onNotification():
//
//  * notify(app, options): shows a notification (title, text) under the app's identity, and keeps its payload here,
//    by its id: the platform knows a notification by its tag (the id) alone. The id is the options' own (showing
//    another with it replaces the one shown) or a new one (newIdPrefix() and 1, 2, ...: "imlui:<run>-1", the run a
//    token random per process, so a new run's ids don't replace what an earlier run left in the notification center,
//    which the OS still knows by its tag). Nothing shown, nullopt, when the `notifications` permission
//    (imlui.app.permissions) isn't granted, the platform has none or blocks them, or the OS refuses it; the
//    permission's error (unknown, undeclared) as the error. The platform is initialized on the first notify(), and
//    again when the app's identity changes (another `org`/`app`, another icon).
//  * cancel(id): removes it, and forgets its payload.
//  * A tap on a notification this run showed comes from the platform on any thread (postTapped), is posted to the
//    main thread (tapped) and queued with its payload, and a frame is requested: the DSL's ui.__tick takes the queue
//    (takeTaps) and runs the onNotification handlers. A tap on an id this run didn't show (or forgot) is ignored.
//
// The subset every platform has: no scheduling, no actions, no launching a closed app with a payload (a payload only
// reaches the run that showed it).
//
// The backend is the OS (imlui.features.notifications.platform); tests replace it (setBackend) to record what is shown
// and play taps, and UI tests inject an in-memory one (setInjected: native.injectNotifications), which a new Lua state
// drops. Main thread only, but postTapped().
export module imlui.features.notifications;

import std;

import imlui.app.permissions;
import imlui.diag.cache_registry;
import imlui.log;
import imlui.features.notifications.platform;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.runtime.permissions;

export namespace imlui::notifications {

using AppIdentity = platform::notifications::AppIdentity;
using Availability = platform::notifications::Availability;

/// What the OS side does: imlui.features.notifications.platform' functions.
struct Backend {
    std::function<bool(const AppIdentity& app, platform::notifications::TapHandler onTap)> initialize;
    std::function<void()> shutdown;
    std::function<Availability()> availability;
    std::function<bool(const platform::notifications::Notification& n)> show;
    std::function<void(std::string_view tag)> cancel;
};

/// The OS's backend.
[[nodiscard]] Backend platformBackend();
/// An in-memory backend: always available, shows nothing anywhere (UI tests, setInjected).
[[nodiscard]] Backend memoryBackend();
/// Replaces the backend (nullopt: the OS's again). The current one is shut down, and what it showed forgotten.
/// For tests.
void setBackend(std::optional<Backend> backend);
/// Puts memoryBackend() in front of the backend (true) or takes it away (false), as setBackend does. Cleared by a new
/// Lua state (clearInjected).
void setInjected(bool injected);
/// setInjected(false).
void clearInjected();

/// What notify() is given.
struct Options {
    std::string title;                  ///< plain text, not empty
    std::string text;                   ///< plain text, may be empty
    std::optional<std::string> payload; ///< what onNotification's handlers get when the user taps it
    std::optional<std::string> id;      ///< replaces the one shown with this id; nullopt: a new id
};

/// A notification this run shows (shown()).
struct Shown {
    std::string id, title, text;
    std::optional<std::string> payload;
};

/// The most notifications whose payloads are kept: past it, the oldest is forgotten (a tap on it is ignored).
inline constexpr std::size_t maxShown = 256;
/// The most taps kept until the DSL takes them: past it, the oldest is dropped.
inline constexpr std::size_t maxTaps = 64;

/// What the ids notify() makes start with: "imlui:", a token random per process (8 hex digits) and '-'; then 1, 2, ...
[[nodiscard]] const std::string& newIdPrefix();

/// The platform's id of the app named `app` of `org` ("" for none): "org.app", every character but ASCII letters,
/// digits, '-' and '_' a '_' (a run of them one '_'), the parts joined by '.'; "imlui.app" when nothing is left.
[[nodiscard]] std::string appId(std::string_view org, std::string_view app);
/// The identity for the app named `app` of `org`, with its storage folder `dataDir` and the window's icon (setIconPng).
[[nodiscard]] AppIdentity identity(std::string_view org, std::string_view app, std::filesystem::path dataDir);
/// The window's icon as a PNG, empty when it has none or it isn't a PNG (the Engine sets it with the window's icon).
void setIconPng(std::vector<std::byte> png);
/// The bytes setIconPng() was given last.
[[nodiscard]] const std::vector<std::byte>& iconPng();

/// Shows a notification (see the module comment): its id, nullopt when nothing is shown, or the permission's error.
[[nodiscard]] std::expected<std::optional<std::string>, std::string> notify(const AppIdentity& app, Options options);
/// Removes the notification `id` this run showed (an id it didn't show: nothing, but the platform is asked too, when
/// it is initialized: a notification of an earlier run with this tag goes where the platform can).
void cancel(std::string_view id);

/// The user tapped the notification `id`: its payload queued for takeTaps(), a frame requested, the notification
/// forgotten. False (nothing done) for an id this run didn't show or forgot. Main thread.
bool tapped(std::string_view id);
/// The same from any thread (the platform's TapHandler): posted to the main thread (imlui::post).
void postTapped(std::string id);
/// The payloads of the taps since the last call, in order (nullopt: a notification without one), and empties the
/// queue.
[[nodiscard]] std::vector<std::optional<std::string>> takeTaps();
/// Whether a tap waits for takeTaps().
[[nodiscard]] bool hasTaps();

/// The notifications this run shows and remembers, oldest first.
[[nodiscard]] std::vector<Shown> shown();

/// Shuts the platform down (the engine, when its loop ends); the next notify() initializes it again.
void shutdown();
/// Back to the start: shut down, the OS's backend, nothing injected, shown or queued, ids from 1 again. For tests.
void reset();

} // namespace imlui::notifications

module :private;

namespace imlui::notifications {

namespace {

namespace pn = platform::notifications;

/// A notification shown, as the service remembers it (a name of its own: see "The Itanium ABI" in development.md).
struct ShownNotification {
    std::string title, text;
    std::optional<std::string> payload;
    std::uint64_t order = 0; ///< when it was shown: the smallest is forgotten first
};

struct Service {
    std::optional<Backend> backend; ///< nullopt: the platform's
    bool injected = false;
    std::optional<AppIdentity> initializedFor; ///< the identity the backend was initialized with
    bool initializedOk = false;                ///< and whether that worked
    std::map<std::string, ShownNotification, std::less<>> shown;
    std::deque<std::optional<std::string>> taps;
    std::uint64_t nextOrder = 1;
    std::uint64_t nextId = 1;
    std::vector<std::byte> icon;
};

Service& service() {
    static Service s;
    return s;
}

const Backend& backend() {
    static const Backend os = platformBackend();
    static const Backend memory = memoryBackend();
    const Service& s = service();
    return s.injected ? memory : s.backend ? *s.backend : os;
}

const bool shownRegistered =
    diag::registerCache("notifications.shown", diag::Bound::cap(maxShown),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = service().shown.size()}; });
const bool tapsRegistered =
    diag::registerCache("notifications.taps", diag::Bound::cap(maxTaps),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = service().taps.size()}; });

bool sameIdentity(const AppIdentity& a, const AppIdentity& b) {
    return a.id == b.id && a.displayName == b.displayName && a.dataDir == b.dataDir && a.iconPng == b.iconPng;
}

/// Shuts the backend down when it was initialized, and forgets what it showed: before the backend is replaced.
void dropBackend() {
    Service& s = service();
    if (s.initializedFor && s.initializedOk && backend().shutdown) backend().shutdown();
    s.initializedFor.reset();
    s.initializedOk = false;
    s.shown.clear();
    s.taps.clear();
}

/// The backend initialized for `app`: initialize() again when the identity is another (or the first time). Whether it
/// worked.
bool ensureInitialized(const AppIdentity& app) {
    Service& s = service();
    if (s.initializedFor && sameIdentity(*s.initializedFor, app)) return s.initializedOk;
    if (s.initializedFor && s.initializedOk && backend().shutdown) backend().shutdown();
    s.initializedFor = app;
    s.initializedOk = backend().initialize(app, [](std::string tag) { postTapped(std::move(tag)); });
    if (!s.initializedOk) log::info("notifications: not available here (app id '{}')", app.id);
    // permission("notifications") may follow the platform's switch for the app (Windows), which it knows now.
    permissions::invalidate();
    return s.initializedOk;
}

/// Forgets the oldest shown notification until there is room for one more.
void makeRoom() {
    auto& shown = service().shown;
    while (shown.size() >= maxShown) {
        const auto oldest = std::ranges::min_element(shown, {}, [](const auto& e) { return e.second.order; });
        shown.erase(oldest);
    }
}

/// The process's run token for newIdPrefix(): 32 random bits, as 8 hex digits.
std::string runToken() {
    std::random_device device;
    const std::uint32_t bits = device() ^ static_cast<std::uint32_t>(
        std::chrono::steady_clock::now().time_since_epoch().count()); // in case the device is deterministic
    return std::format("{:08x}", bits);
}

bool allowedIdChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
}

/// `part` with every run of characters appId() doesn't keep made one '_', and no '_' at either end.
std::string sanitized(std::string_view part) {
    std::string out;
    bool replaced = false;
    for (const char c : part) {
        if (allowedIdChar(c)) {
            if (replaced && !out.empty()) out += '_';
            replaced = false;
            out += c;
        } else {
            replaced = true;
        }
    }
    return out;
}

} // namespace

Backend platformBackend() {
    return Backend{
        .initialize = [](const AppIdentity& app, pn::TapHandler onTap) { return pn::initialize(app, std::move(onTap)); },
        .shutdown = [] { pn::shutdown(); },
        .availability = [] { return pn::availability(); },
        .show = [](const pn::Notification& n) { return pn::show(n); },
        .cancel = [](std::string_view tag) { pn::cancel(tag); },
    };
}

Backend memoryBackend() {
    return Backend{
        .initialize = [](const AppIdentity&, const pn::TapHandler&) { return true; },
        .shutdown = [] {},
        .availability = [] { return Availability::Available; },
        .show = [](const pn::Notification&) { return true; },
        .cancel = [](std::string_view) {},
    };
}

void setBackend(std::optional<Backend> b) {
    dropBackend();
    service().backend = std::move(b);
}

void setInjected(bool injected) {
    if (service().injected == injected) return;
    dropBackend();
    service().injected = injected;
}

void clearInjected() { setInjected(false); }

const std::string& newIdPrefix() {
    static const std::string prefix = "imlui:" + runToken() + "-";
    return prefix;
}

std::string appId(std::string_view org, std::string_view app) {
    const std::string o = sanitized(org);
    const std::string a = sanitized(app);
    if (o.empty() && a.empty()) return "imlui.app";
    if (o.empty()) return a;
    if (a.empty()) return o;
    return o + "." + a;
}

AppIdentity identity(std::string_view org, std::string_view app, std::filesystem::path dataDir) {
    return AppIdentity{
        .id = appId(org, app),
        .displayName = std::string{app},
        .iconPng = service().icon,
        .dataDir = std::move(dataDir),
    };
}

void setIconPng(std::vector<std::byte> png) { service().icon = std::move(png); }

const std::vector<std::byte>& iconPng() { return service().icon; }

std::expected<std::optional<std::string>, std::string> notify(const AppIdentity& app, Options options) {
    const auto permission = permissions::status("notifications");
    if (!permission) return std::unexpected{permission.error()};
    if (*permission != permissions::Status::Granted) return std::optional<std::string>{};
    if (!ensureInitialized(app) || backend().availability() != Availability::Available)
        return std::optional<std::string>{};

    Service& s = service();
    std::string id = options.id ? std::move(*options.id) : newIdPrefix() + std::to_string(s.nextId++);
    if (!backend().show(pn::Notification{.tag = id, .title = options.title, .text = options.text})) {
        // The one it would have replaced may still be up, or not: forgotten either way, a tap on it is ignored.
        s.shown.erase(id);
        return std::optional<std::string>{};
    }
    if (const auto it = s.shown.find(id); it != s.shown.end()) s.shown.erase(it);
    makeRoom();
    s.shown.emplace(id, ShownNotification{.title = std::move(options.title),
                                          .text = std::move(options.text),
                                          .payload = std::move(options.payload),
                                          .order = s.nextOrder++});
    return std::optional<std::string>{std::move(id)};
}

void cancel(std::string_view id) {
    Service& s = service();
    if (const auto it = s.shown.find(id); it != s.shown.end()) s.shown.erase(it);
    if (s.initializedFor && s.initializedOk) backend().cancel(id);
}

bool tapped(std::string_view id) {
    Service& s = service();
    const auto it = s.shown.find(id);
    if (it == s.shown.end()) return false;
    // The OS takes a tapped notification away (Android's auto-cancel, Windows' toast, the "default" action on Linux).
    std::optional<std::string> payload = std::move(it->second.payload);
    s.shown.erase(it);
    if (s.taps.size() >= maxTaps) s.taps.pop_front();
    s.taps.push_back(std::move(payload));
    requestFrame();
    return true;
}

void postTapped(std::string id) {
    post([id = std::move(id)] { tapped(id); });
}

std::vector<std::optional<std::string>> takeTaps() {
    std::deque<std::optional<std::string>> taps = std::exchange(service().taps, {});
    return {std::make_move_iterator(taps.begin()), std::make_move_iterator(taps.end())};
}

bool hasTaps() { return !service().taps.empty(); }

std::vector<Shown> shown() {
    std::vector<std::pair<std::uint64_t, Shown>> list;
    for (const auto& [id, n] : service().shown)
        list.emplace_back(n.order, Shown{.id = id, .title = n.title, .text = n.text, .payload = n.payload});
    std::ranges::sort(list, {}, &std::pair<std::uint64_t, Shown>::first);
    std::vector<Shown> out;
    out.reserve(list.size());
    for (auto& [order, n] : list)
        out.push_back(std::move(n));
    return out;
}

void shutdown() {
    Service& s = service();
    if (s.initializedFor && s.initializedOk && backend().shutdown) backend().shutdown();
    s.initializedFor.reset();
    s.initializedOk = false;
}

void reset() {
    dropBackend();
    Service& s = service();
    std::vector<std::byte> icon = std::move(s.icon);
    s = Service{};
    s.icon = std::move(icon); // the window's, which a test doesn't set
}

} // namespace imlui::notifications
