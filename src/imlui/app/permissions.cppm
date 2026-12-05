// The app's runtime permissions, behind the Lua functions permission(), requestPermission() and openAppSettings():
//
//  * status(name): the name's status, checked first (a name imlui.runtime.permissions doesn't know, a name the app
//    didn't declare: an error message), then an injected status (UI tests), then the cache, then the OS (the backend).
//    Cached per name, so a binding may read it every frame; the cache goes when the app returns to the foreground (the
//    user may have changed a setting meanwhile), when a dialog closes and when a status is injected.
//  * request(name): a future that settles with the status after the system's dialog. One dialog at a time: requests
//    queue, and wait while the app is in the background. A name granted or blocked already settles at once without a
//    dialog, and so does every name where the OS shows none (a desktop): with its status.
//  * openSettings(name): the system settings page where the user grants what is blocked.
//
// The backend is the OS (imlui.platform.permissions, with the rules of imlui.runtime.permissions): ImluiActivity on
// Android, the privacy settings on Windows, everything granted elsewhere. Tests replace it (setBackend) to play a
// device's dialogs. Every status change (a dialog closed, an injection, the foreground) requests a frame, so bindings
// that read a status follow it.
//
// Main thread only. The dialog's result comes on another thread and is posted here (imlui::post).
export module imlui.app.permissions;

import std;

import imlui.diag.cache_registry;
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
/// Clears every injected status (a new Lua state).
void clearInjected();

/// Drops the cached statuses and requests a frame: the next status() asks the OS again.
void invalidate();
/// The app went to the background (false) or came back (true): the cache goes, and a queued request waits for the
/// foreground.
void setForeground(bool foreground);
/// The system's dialog closed: the request it was for settles with its new status, and the next one starts.
void dialogClosed();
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

const bool cacheRegistered =
    diag::registerCache("permissions.statuses", diag::Bound::cap(2 * maxEntries), [](const diag::CacheContext&) {
        const Service& s = service();
        return diag::CacheSize{.entries = s.cache.size() + s.injected.size()};
    });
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
        if (!now || *now == Status::Granted || *now == Status::Blocked || !backend().request(r.name)) {
            settle(r, now);
            continue;
        }
        s.inFlight = std::move(r);
    }
    s.pumping = false;
}

/// Android's (or SDL's) report that the dialog closed, on another thread.
void resultArrived() {
    post([] { dialogClosed(); });
}

const bool resultHandlerSet = (platform::setPermissionsResultHandler(&resultArrived), true);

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
    auto state = std::make_shared<future_detail::State<std::string>>();
    s.queue.push_back({std::string{name}, state});
    pump();
    return future_detail::Access<std::string>::wrap(std::move(state));
}

std::expected<bool, std::string> openSettings(std::optional<std::string_view> name) {
    if (name && !isKnown(*name)) return std::unexpected{unknownMessage(*name)};
    return backend().openSettings(name);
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
    requestFrame();
}

void invalidate() {
    service().cache.clear();
    requestFrame();
}

void setForeground(bool foreground) {
    service().foreground = foreground;
    invalidate();
    pump();
}

void dialogClosed() {
    Service& s = service();
    s.cache.clear();
    requestFrame();
    if (!s.inFlight) return;
    const Request r = std::move(*s.inFlight);
    s.inFlight.reset();
    settle(r, queryNow(r.name));
    pump();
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
