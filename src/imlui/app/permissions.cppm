// The app's runtime permissions, behind the Lua functions permission(), requestPermission() and openAppSettings():
//
//  * status(name): the name's status, checked first (a name imlui.runtime.permissions doesn't know, a name the app
//    didn't declare: an error message), then an injected status (UI tests), then the cache, then the OS (the backend).
//    Cached per name, so a binding may read it every frame; the cache goes when the app returns to the foreground (the
//    user may have changed a setting meanwhile), when a dialog closes and when a status is injected.
//  * request(name): a future that settles with the status after the system's dialog. One dialog at a time: requests
//    queue, and wait while the app is in the background. A name granted or blocked already settles at once without a
//    dialog, and so does every name where the OS shows none (a desktop): with its status. A dialog whose result never
//    comes (the OS lost it: the activity that asked is gone) doesn't hold the queue: when the app comes back to the
//    foreground, or the next request comes, and the OS says no dialog is up any more, the request settles with the
//    status as it is then. A result that comes after that is told from the next request's by a count of results.
//  * openSettings(name): the system settings page where the user grants what is blocked. UI tests replace it
//    (injectSettings: native.injectOpenAppSettings) with a record of what was asked for (openedSettings), which a new
//    Lua state turns off again, so nothing in a test opens the OS's settings.
//
// The backend is the OS (imlui.platform.permissions, with the rules of imlui.runtime.permissions): ImluiActivity on
// Android, the privacy settings on Windows (for `notifications`, the app's switch in the notification settings, from
// imlui.platform.notifications), everything granted elsewhere. Tests replace it (setBackend) to play a
// device's dialogs. Every status change (a dialog closed, an injection, the foreground) requests a frame, so bindings
// that read a status follow it.
//
// Main thread only, but postDialogClosed(): the dialog's result comes on another thread and is posted here
// (imlui::post).
export module imlui.app.permissions;

import std;

import imlui.diag.cache_registry;
import imlui.log;
import imlui.platform.notifications;
import imlui.platform.permissions;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.runtime.permissions;
import imlui.types.future;

export namespace imlui::permissions {

/// What the OS side does. Every function is given a name isKnown() and isDeclared() accept.
struct Backend {
    /// The name's status now, or why there is none (an Android manifest without the permission).
    std::function<std::expected<Status, std::string>(std::string_view name)> query;
    /// Shows the system's dialog for the name. False when there is none to show (or it can't now): the request
    /// settles with the status at once. True: dialogClosed() must follow once the dialog closes.
    std::function<bool(std::string_view name)> request;
    /// Opens the settings page for the name (nullopt: the app's, or the privacy overview). False when it can't.
    std::function<bool(std::optional<std::string_view> name)> openSettings;
    /// Whether the dialog request() showed is still up, or its result still to come. False: it is gone without a
    /// result, and the request in flight settles with the status (see the module comment). Unset: always true.
    std::function<bool()> dialogPending;
};

/// The OS's backend (see the module comment).
[[nodiscard]] Backend platformBackend();
/// Replaces the backend (nullopt: the OS's again). Drops the cache. For tests.
void setBackend(std::optional<Backend> backend);

/// The status of `name`, or the error a script gets: an unknown name, an undeclared one, or the OS's.
[[nodiscard]] std::expected<Status, std::string> status(std::string_view name);
/// Asks the user for `name` (see the module comment); the error as status()'s. The future's value is statusName()'s.
[[nodiscard]] std::expected<Future<std::string>, std::string> request(std::string_view name);
/// Opens the settings page for `name` (nullopt: no name). The error for an unknown name.
std::expected<bool, std::string> openSettings(std::optional<std::string_view> name);

/// Makes status(name) `status` until cleared (nullopt clears it): a request on it settles at once with `answer`
/// (nullopt: the status unchanged), which becomes the injected status, but for a status granted or blocked, which a
/// request leaves as it is (as on a device). The error for an unknown name.
std::expected<void, std::string> inject(std::string_view name, std::optional<Status> status,
                                        std::optional<Status> answer = std::nullopt);
/// openSettings() only records the name it is asked for (openedSettings()) and returns true, opening nothing, while
/// `on` (UI tests); false: the OS's settings again. Either way the record starts empty.
void injectSettings(bool on);
/// What openSettings() was asked for while injectSettings(true), oldest first (nullopt: no name), up to the last
/// maxOpenedSettings.
[[nodiscard]] std::vector<std::optional<std::string>> openedSettings();
/// The most calls openedSettings() keeps.
inline constexpr std::size_t maxOpenedSettings = 64;
/// Clears every injected status and the injected settings (a new Lua state).
void clearInjected();

/// Drops the cached statuses and requests a frame: the next status() asks the OS again.
void invalidate();
/// The app went to the background (false) or came back (true): the cache goes, and a queued request waits for the
/// foreground.
void setForeground(bool foreground);
/// The system's dialog closed: the request it was for settles with its new status, and the next one starts.
void dialogClosed();
/// The same from any thread (the OS's callback): the result is counted at once and handled on the main thread
/// (imlui::post). A result counted before the request in flight started is an older request's: it settles nothing.
void postDialogClosed();
/// The requests waiting for a dialog, and the one whose dialog is up.
[[nodiscard]] std::size_t pendingRequests();
/// Back to the start: the OS's backend, nothing injected, cached or queued (queued requests are cancelled), in the
/// foreground. For tests.
void reset();

} // namespace imlui::permissions

module :private;

namespace imlui::permissions {

namespace {

using StatePtr = std::shared_ptr<future_detail::State<std::string>>;

struct Request {
    std::string name;
    StatePtr state;
    std::uint64_t resultsBefore = 0; ///< the results counted when its dialog was asked for
};

struct Injected {
    Status status = Status::Granted;
    std::optional<Status> answer;
};

/// The most names cached or injected: the known names, and full android.permission.X names a script asks for.
constexpr std::size_t maxEntries = 64;

struct Service {
    std::optional<Backend> backend; ///< nullopt: the platform's
    std::map<std::string, Status, std::less<>> cache;
    std::map<std::string, Injected, std::less<>> injected;
    std::deque<Request> queue;
    std::optional<Request> inFlight;
    bool settingsInjected = false;
    std::deque<std::optional<std::string>> settingsOpened; ///< while settingsInjected, at most maxOpenedSettings
    bool foreground = true;
    bool pumping = false;
};

Service& service() {
    static Service s;
    return s;
}

const Backend& backend() {
    static const Backend os = platformBackend();
    const Service& s = service();
    return s.backend ? *s.backend : os;
}

/// The dialogs' results so far (dialogClosed, postDialogClosed): counted on the thread the result comes on, so a
/// result is counted before the OS says its dialog is gone (ImluiActivity reports it, then clears its flag).
std::atomic<std::uint64_t> resultsCounted{0};

const bool cacheRegistered =
    diag::registerCache("permissions.statuses", diag::Bound::cap(2 * maxEntries), [](const diag::CacheContext&) {
        const Service& s = service();
        return diag::CacheSize{.entries = s.cache.size() + s.injected.size()};
    });
const bool openedRegistered = diag::registerCache(
    "permissions.openedSettings", diag::Bound::cap(maxOpenedSettings),
    [](const diag::CacheContext&) { return diag::CacheSize{.entries = service().settingsOpened.size()}; });
const bool queueRegistered =
    diag::registerCache("permissions.requests", diag::Bound::drained(), [](const diag::CacheContext&) {
        const Service& s = service();
        return diag::CacheSize{.entries = s.queue.size() + (s.inFlight ? 1u : 0u)};
    });

/// A future settled with `status` already.
Future<std::string> settled(Status status) {
    auto state = std::make_shared<future_detail::State<std::string>>();
    state->resolve(std::string{statusName(status)});
    return future_detail::Access<std::string>::wrap(std::move(state));
}

/// The name's checks: known, then declared.
std::optional<std::string> problem(std::string_view name) {
    if (!isKnown(name)) return unknownMessage(name);
    if (!isDeclared(name)) return undeclaredMessage(name);
    return std::nullopt;
}

/// The backend's status now (not cached, but cached from now on).
std::expected<Status, std::string> queryNow(std::string_view name) {
    Service& s = service();
    auto r = backend().query(name);
    if (r) {
        if (s.cache.size() >= maxEntries) s.cache.clear();
        s.cache.insert_or_assign(std::string{name}, *r);
    }
    return r;
}

void settle(const Request& r, const std::expected<Status, std::string>& status) {
    if (status)
        r.state->resolve(std::string{statusName(*status)});
    else
        r.state->fail(status.error());
}

/// Starts the next queued request's dialog, settling those that need none, unless one is up or the app is in the
/// background. Settling runs Lua, which may request again: that request only queues (the loop here takes it).
void pump() {
    Service& s = service();
    if (s.pumping) return;
    s.pumping = true;
    while (!s.inFlight && s.foreground && !s.queue.empty()) {
        Request r = std::move(s.queue.front());
        s.queue.pop_front();
        if (r.state->status() != FutureStatus::Pending) continue; // cancelled by the script meanwhile
        s.cache.erase(r.name);
        const auto now = queryNow(r.name);
        r.resultsBefore = resultsCounted.load();
        if (!now || *now == Status::Granted || *now == Status::Blocked || !backend().request(r.name)) {
            settle(r, now);
            continue;
        }
        s.inFlight = std::move(r);
    }
    s.pumping = false;
}

/// The dialog's result number `result` (resultsCounted): the request in flight settles with its status, unless the
/// result is older than its dialog (that request settled already, see recoverLostDialog). The cache goes either way.
void resultCounted(std::uint64_t result) {
    Service& s = service();
    s.cache.clear();
    requestFrame();
    if (!s.inFlight || result <= s.inFlight->resultsBefore) return;
    const Request r = std::move(*s.inFlight);
    s.inFlight.reset();
    settle(r, queryNow(r.name));
    pump();
}

/// The request in flight, when the OS says its dialog is gone without a result (dialogPending()): settled with the
/// status as it is, and the next one starts. A result that still comes is then an older one (resultCounted).
void recoverLostDialog() {
    Service& s = service();
    if (!s.inFlight || !backend().dialogPending || backend().dialogPending()) return;
    // Its result may be counted and posted, not handled yet (the foreground came first): no warning for that.
    if (resultsCounted.load() <= s.inFlight->resultsBefore)
        log::warn("permissions: the dialog for '{}' closed without a result: settled with its status",
                  s.inFlight->name);
    const Request r = std::move(*s.inFlight);
    s.inFlight.reset();
    s.cache.erase(r.name);
    settle(r, queryNow(r.name));
    pump();
}

const bool resultHandlerSet = (platform::setPermissionsResultHandler(&postDialogClosed), true);

} // namespace

Backend platformBackend() {
    Backend b;
    b.query = [](std::string_view name) -> std::expected<Status, std::string> {
#if defined(__ANDROID__)
        const AndroidMapping m = androidMapping(name, platform::androidSdkVersion());
        if (m.permissions.empty()) return Status::Granted;
        const std::vector<int> numbers = platform::androidPermissionStates(m.permissions);
        std::vector<AndroidState> states;
        states.reserve(numbers.size());
        for (const int n : numbers)
            states.push_back(androidState(n));
        if (const auto s = combineAndroid(m.rule, states)) return *s;
        return std::unexpected{undeclaredMessage(name)};
#else
#if defined(_WIN32)
        // The app's switch in the notification settings (and the system's): the platform reads it once initialized
        // (imlui.app.notifications' first notify(), which drops this cache); before that it says Unavailable.
        if (name == "notifications")
            return platform::notifications::availability() == platform::notifications::Availability::Blocked
                       ? Status::Blocked
                       : Status::Granted;
#endif
        const std::string_view store = windowsConsentStore(name);
        if (!store.empty() && platform::windowsConsentDenied(store)) return Status::Blocked;
        return Status::Granted;
#endif
    };
    b.request = []([[maybe_unused]] std::string_view name) {
#if defined(__ANDROID__)
        const AndroidMapping m = androidMapping(name, platform::androidSdkVersion());
        return !m.permissions.empty() && platform::androidRequestPermissions(m.permissions);
#else
        return false; // a desktop asks nothing: the privacy settings decide
#endif
    };
    b.dialogPending = [] {
        // Unknown (an activity that isn't ImluiActivity, no activity): pending, the result decides.
        return platform::androidPermissionRequestInFlight().value_or(true);
    };
    b.openSettings = []([[maybe_unused]] std::optional<std::string_view> name) {
#if defined(__ANDROID__)
        return platform::androidOpenAppSettings();
#elif defined(_WIN32)
        return platform::openSettingsUri(windowsSettingsUri(name));
#else
        return false;
#endif
    };
    return b;
}

void setBackend(std::optional<Backend> b) {
    service().backend = std::move(b);
    service().cache.clear();
}

std::expected<Status, std::string> status(std::string_view name) {
    if (auto p = problem(name)) return std::unexpected{std::move(*p)};
    const Service& s = service();
    if (const auto it = s.injected.find(name); it != s.injected.end()) return it->second.status;
    if (const auto it = s.cache.find(name); it != s.cache.end()) return it->second;
    return queryNow(name);
}

std::expected<Future<std::string>, std::string> request(std::string_view name) {
    if (auto p = problem(name)) return std::unexpected{std::move(*p)};
    Service& s = service();
    if (const auto it = s.injected.find(name); it != s.injected.end()) {
        Injected& in = it->second;
        if (in.status != Status::Granted && in.status != Status::Blocked) {
            in.status = in.answer.value_or(in.status);
            requestFrame();
        }
        return settled(in.status);
    }
    const auto now = status(name);
    if (!now) return std::unexpected{now.error()};
    if (*now == Status::Granted || *now == Status::Blocked) return settled(*now);
    recoverLostDialog(); // a lost dialog mustn't keep this one waiting
    auto state = std::make_shared<future_detail::State<std::string>>();
    s.queue.push_back({std::string{name}, state, 0});
    pump();
    return future_detail::Access<std::string>::wrap(std::move(state));
}

std::expected<bool, std::string> openSettings(std::optional<std::string_view> name) {
    if (name && !isKnown(*name)) return std::unexpected{unknownMessage(*name)};
    Service& s = service();
    if (s.settingsInjected) {
        if (s.settingsOpened.size() >= maxOpenedSettings) s.settingsOpened.pop_front();
        s.settingsOpened.emplace_back(name ? std::optional<std::string>{std::string{*name}} : std::nullopt);
        return true;
    }
    return backend().openSettings(name);
}

void injectSettings(bool on) {
    Service& s = service();
    s.settingsInjected = on;
    s.settingsOpened.clear();
}

std::vector<std::optional<std::string>> openedSettings() {
    const Service& s = service();
    return {s.settingsOpened.begin(), s.settingsOpened.end()};
}

std::expected<void, std::string> inject(std::string_view name, std::optional<Status> st, std::optional<Status> answer) {
    if (!isKnown(name)) return std::unexpected{unknownMessage(name)};
    Service& s = service();
    if (st) {
        if (s.injected.size() >= maxEntries && !s.injected.contains(name)) s.injected.clear();
        s.injected.insert_or_assign(std::string{name}, Injected{*st, answer});
    } else if (const auto it = s.injected.find(name); it != s.injected.end()) {
        s.injected.erase(it);
    }
    requestFrame();
    return {};
}

void clearInjected() {
    service().injected.clear();
    injectSettings(false);
    requestFrame();
}

void invalidate() {
    service().cache.clear();
    requestFrame();
}

void setForeground(bool foreground) {
    service().foreground = foreground;
    invalidate();
    // A dialog's result comes before the foreground: a request still in flight then may have lost its dialog.
    if (foreground) recoverLostDialog();
    pump();
}

void dialogClosed() { resultCounted(++resultsCounted); }

void postDialogClosed() {
    const std::uint64_t result = ++resultsCounted;
    post([result] { resultCounted(result); });
}

std::size_t pendingRequests() {
    const Service& s = service();
    return s.queue.size() + (s.inFlight ? 1u : 0u);
}

void reset() {
    Service& s = service();
    std::deque<Request> queue = std::move(s.queue);
    std::optional<Request> inFlight = std::move(s.inFlight);
    s = Service{};
    for (const Request& r : queue)
        r.state->cancel();
    if (inFlight) inFlight->state->cancel();
}

} // namespace imlui::permissions
