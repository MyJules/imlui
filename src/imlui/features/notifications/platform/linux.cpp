// imlui.features.notifications.platform on Linux: org.freedesktop.Notifications over the session D-Bus (the Desktop
// Notifications Specification), through libdbus-1 loaded at run time (SDL_LoadObject, as SDL's own D-Bus code does):
// no build dependency, and a system without libdbus-1.so.3, a session bus or a notification server is Unavailable.
//
//  * One thread of its own, the worker, owns the connection: the main thread never waits on the bus. show() and
//    cancel() queue a request and wake it (a pipe); it connects, sends the calls without waiting for their replies
//    (dbus_connection_send) and takes the replies, by their serials, and the server's signals as they come, in a
//    poll() on the connection's socket and the pipe. A call's reply has callTimeout to come. The worker blocks only in
//    poll() and while it connects (libdbus's Hello to the bus daemon).
//  * A private connection: a server may send its signals to the connection that showed the notification alone (KDE's
//    does), so the same connection shows them and listens. ActionInvoked with the "default" action is a tap (the
//    TapHandler, called on the worker); NotificationClosed forgets the id.
//  * Connecting: the bus, then GetServerInformation (which starts a server that D-Bus activates, and fails without
//    one) and GetCapabilities (`body-markup`), both answered before a notification is sent; requests wait in the
//    queue meanwhile (show() is true for them: Available until the first attempt says otherwise). No bus or no server,
//    or a connection that drops (the bus daemon restarts, the server goes): Unavailable, and the worker tries again
//    after retryFirst, then twice as long each time up to retryMost, Available again once a server answers. Requests
//    queued before a connection dropped are sent on the next one. shutdown() lets the worker send what is queued if
//    the connection is (or gets) ready within drainTime.
//  * Two requests for one tag are sent in order: one waits while a Notify for its tag waits for its reply (its id is
//    what the next one replaces or cancels).
//  * The server's ids map to the tags for this process only (an id of an earlier run is unknown here): an entry goes
//    when the notification closes, is cancelled or replaced, and past maxIds the oldest goes.
//  * The app's icon goes as the `image-data` hint (decoded with stb_image, scaled down to at most iconMaxSide by an
//    integer factor); app_name is the app's display name.
module;

#include <SDL3/SDL.h>
// poll() and pipe2() on the connection's socket: POSIX, no std equivalent; errno is a macro.
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

module imlui.features.notifications.platform;

import std;

import imlui.diag.cache_registry;
import imlui.log;
import imlui.platform.leak_report;
import imlui.platform.utf8;
import stb_image;

namespace imlui::platform::notifications {

namespace {

// libdbus's types, without its headers (not a build dependency): its objects by pointer only, and the two structs a
// caller allocates. DBusError is two strings, five one-bit fields in an unsigned int and a pointer; DBusMessageIter is
// 72 bytes on a 64-bit system (128 here, to spare).
struct DBusConnection;
struct DBusMessage;
using DBusBool = std::uint32_t;
struct DBusErrorData {
    const char* name = nullptr;
    const char* message = nullptr;
    unsigned int dummy = 0;
    void* padding = nullptr;
};
struct DBusIter {
    alignas(std::max_align_t) std::array<std::byte, 128> storage{};
};

constexpr int busSession = 0; // DBUS_BUS_SESSION
constexpr int typeInvalid = 0;
constexpr int typeByte = 'y';
constexpr int typeBoolean = 'b';
constexpr int typeInt32 = 'i';
constexpr int typeUint32 = 'u';
constexpr int typeString = 's';
constexpr int typeArray = 'a';
constexpr int typeVariant = 'v';
constexpr int typeStruct = 'r';
constexpr int typeDictEntry = 'e';
constexpr int messageMethodReturn = 2; // DBUS_MESSAGE_TYPE_METHOD_RETURN
constexpr int messageError = 3;        // DBUS_MESSAGE_TYPE_ERROR

constexpr const char* service = "org.freedesktop.Notifications";
constexpr const char* objectPath = "/org/freedesktop/Notifications";
constexpr const char* interfaceName = "org.freedesktop.Notifications";

using Clock = std::chrono::steady_clock;
/// How long a call's reply has to come.
constexpr Clock::duration callTimeout = std::chrono::seconds{5};
/// The wait before connecting again after a failed attempt or a dropped connection, doubled each time up to retryMost.
constexpr Clock::duration retryFirst = std::chrono::seconds{1};
constexpr Clock::duration retryMost = std::chrono::seconds{60};
/// How long shutdown() lets the worker send what is queued (see the file comment).
constexpr Clock::duration drainTime = std::chrono::seconds{1};
/// The most server ids remembered (see the file comment).
constexpr std::size_t maxIds = 256;
/// The most requests waiting to be sent: past it, the oldest is dropped.
constexpr std::size_t maxQueued = 64;
/// The icon's largest side in the image-data hint.
constexpr int iconMaxSide = 128;

/// The libdbus functions used, loaded once (SDL_LoadFunction); the library stays loaded until the process ends.
struct DBusApi {
    DBusConnection* (*busGetPrivate)(int, DBusErrorData*) = nullptr;
    void (*busAddMatch)(DBusConnection*, const char*, DBusErrorData*) = nullptr;
    void (*connectionSetExitOnDisconnect)(DBusConnection*, DBusBool) = nullptr;
    DBusBool (*connectionGetIsConnected)(DBusConnection*) = nullptr;
    DBusBool (*connectionGetUnixFd)(DBusConnection*, int*) = nullptr;
    DBusBool (*connectionReadWrite)(DBusConnection*, int) = nullptr;
    DBusMessage* (*connectionPopMessage)(DBusConnection*) = nullptr;
    DBusBool (*connectionSend)(DBusConnection*, DBusMessage*, std::uint32_t*) = nullptr;
    void (*connectionFlush)(DBusConnection*) = nullptr;
    void (*connectionClose)(DBusConnection*) = nullptr;
    void (*connectionUnref)(DBusConnection*) = nullptr;
    DBusMessage* (*messageNewMethodCall)(const char*, const char*, const char*, const char*) = nullptr;
    void (*messageUnref)(DBusMessage*) = nullptr;
    int (*messageGetType)(DBusMessage*) = nullptr;
    std::uint32_t (*messageGetReplySerial)(DBusMessage*) = nullptr;
    DBusBool (*messageIsSignal)(DBusMessage*, const char*, const char*) = nullptr;
    DBusBool (*messageGetArgs)(DBusMessage*, DBusErrorData*, int, ...) = nullptr;
    DBusBool (*setErrorFromMessage)(DBusErrorData*, DBusMessage*) = nullptr;
    void (*freeStringArray)(char**) = nullptr;
    void (*messageIterInitAppend)(DBusMessage*, DBusIter*) = nullptr;
    DBusBool (*messageIterAppendBasic)(DBusIter*, int, const void*) = nullptr;
    DBusBool (*messageIterAppendFixedArray)(DBusIter*, int, const void*, int) = nullptr;
    DBusBool (*messageIterOpenContainer)(DBusIter*, int, const char*, DBusIter*) = nullptr;
    DBusBool (*messageIterCloseContainer)(DBusIter*, DBusIter*) = nullptr;
    void (*messageIterAbandonContainer)(DBusIter*, DBusIter*) = nullptr;
    void (*errorInit)(DBusErrorData*) = nullptr;
    DBusBool (*errorIsSet)(const DBusErrorData*) = nullptr;
    void (*errorFree)(DBusErrorData*) = nullptr;
    DBusBool (*threadsInitDefault)() = nullptr;
};

template <class F>
bool loadFunction(SDL_SharedObject* lib, F& f, const char* name) {
    f = reinterpret_cast<F>(SDL_LoadFunction(lib, name));
    return f != nullptr;
}

/// libdbus, loaded on the first call; nullptr when it can't be (logged once). Kept for the whole process: the state's
/// destructor (static destruction) still closes the connection through it.
const DBusApi* dbusApi() {
    static const DBusApi* const api = []() -> const DBusApi* {
        SDL_SharedObject* lib = SDL_LoadObject("libdbus-1.so.3");
        if (!lib) {
            log::info("notifications: no libdbus-1.so.3 ({})", SDL_GetError());
            return nullptr;
        }
        DBusApi a;
        const bool ok = loadFunction(lib, a.busGetPrivate, "dbus_bus_get_private") &&
                        loadFunction(lib, a.busAddMatch, "dbus_bus_add_match") &&
                        loadFunction(lib, a.connectionSetExitOnDisconnect, "dbus_connection_set_exit_on_disconnect") &&
                        loadFunction(lib, a.connectionGetIsConnected, "dbus_connection_get_is_connected") &&
                        loadFunction(lib, a.connectionGetUnixFd, "dbus_connection_get_unix_fd") &&
                        loadFunction(lib, a.connectionReadWrite, "dbus_connection_read_write") &&
                        loadFunction(lib, a.connectionPopMessage, "dbus_connection_pop_message") &&
                        loadFunction(lib, a.connectionSend, "dbus_connection_send") &&
                        loadFunction(lib, a.connectionFlush, "dbus_connection_flush") &&
                        loadFunction(lib, a.connectionClose, "dbus_connection_close") &&
                        loadFunction(lib, a.connectionUnref, "dbus_connection_unref") &&
                        loadFunction(lib, a.messageNewMethodCall, "dbus_message_new_method_call") &&
                        loadFunction(lib, a.messageUnref, "dbus_message_unref") &&
                        loadFunction(lib, a.messageGetType, "dbus_message_get_type") &&
                        loadFunction(lib, a.messageGetReplySerial, "dbus_message_get_reply_serial") &&
                        loadFunction(lib, a.messageIsSignal, "dbus_message_is_signal") &&
                        loadFunction(lib, a.messageGetArgs, "dbus_message_get_args") &&
                        loadFunction(lib, a.setErrorFromMessage, "dbus_set_error_from_message") &&
                        loadFunction(lib, a.freeStringArray, "dbus_free_string_array") &&
                        loadFunction(lib, a.messageIterInitAppend, "dbus_message_iter_init_append") &&
                        loadFunction(lib, a.messageIterAppendBasic, "dbus_message_iter_append_basic") &&
                        loadFunction(lib, a.messageIterAppendFixedArray, "dbus_message_iter_append_fixed_array") &&
                        loadFunction(lib, a.messageIterOpenContainer, "dbus_message_iter_open_container") &&
                        loadFunction(lib, a.messageIterCloseContainer, "dbus_message_iter_close_container") &&
                        loadFunction(lib, a.messageIterAbandonContainer, "dbus_message_iter_abandon_container") &&
                        loadFunction(lib, a.errorInit, "dbus_error_init") &&
                        loadFunction(lib, a.errorIsSet, "dbus_error_is_set") &&
                        loadFunction(lib, a.errorFree, "dbus_error_free") &&
                        loadFunction(lib, a.threadsInitDefault, "dbus_threads_init_default");
        if (!ok) {
            log::warn("notifications: libdbus-1.so.3 lacks a function ({})", SDL_GetError());
            return nullptr;
        }
        a.threadsInitDefault(); // the connection is the worker's alone, but libdbus has globals; 1.7+ does it itself
        DBusApi* kept = platform::newUntilExit<DBusApi>();
        *kept = a;
        return kept;
    }();
    return api;
}

/// A DBusError that frees itself.
class DBusErrorHolder {
public:
    explicit DBusErrorHolder(const DBusApi& api) : m_api{api} { m_api.errorInit(&m_error); }
    ~DBusErrorHolder() {
        if (m_api.errorIsSet(&m_error)) m_api.errorFree(&m_error);
    }
    DBusErrorHolder(const DBusErrorHolder&) = delete;
    DBusErrorHolder& operator=(const DBusErrorHolder&) = delete;
    DBusErrorData* get() { return &m_error; }
    [[nodiscard]] std::string_view message() const {
        return m_api.errorIsSet(&m_error) && m_error.message ? m_error.message : "unknown error";
    }

private:
    const DBusApi& m_api;
    DBusErrorData m_error;
};

/// Where the connection is (see the file comment).
enum class LinkState : std::uint8_t {
    Connecting,  ///< the first attempt hasn't ended: show() queues (Available)
    Ready,       ///< a server answered: show() queues and the worker sends at once (Available)
    Unavailable, ///< no bus or no server, or the connection dropped: show() is false; the worker tries again
};

/// What the main thread asks the worker for.
struct LinuxRequest {
    bool cancel = false; ///< CloseNotification, else Notify
    Notification n;      ///< the tag alone for a cancel
};

/// The worker and what the main thread shares with it, while initialized.
struct LinuxNotifications {
    std::mutex mutex;                         ///< `queue`, `ids` and `onTap`
    std::deque<LinuxRequest> queue;           ///< what the worker is to send, in order
    std::map<std::uint32_t, std::string> ids; ///< the server's id -> the tag
    TapHandler onTap;
    // Set before the worker starts, then read by it alone.
    std::string appName;
    std::vector<unsigned char> image; ///< the icon, RGBA
    int imageWidth = 0, imageHeight = 0;

    std::thread worker;
    std::atomic<LinkState> link{LinkState::Unavailable};
    std::atomic<bool> stopping{false};
    std::atomic<bool> dropAsked{false}; ///< dropConnection(): the worker closes the connection as if it had dropped
    int wakeRead = -1, wakeWrite = -1;

    ~LinuxNotifications() { close(); }
    void close();
    void wake() const;
};

LinuxNotifications& state() {
    static LinuxNotifications s;
    return s;
}

const bool idsRegistered =
    diag::registerCache("notifications.linuxIds", diag::Bound::cap(maxIds), [](const diag::CacheContext&) {
        LinuxNotifications& s = state();
        const std::scoped_lock lock{s.mutex};
        return diag::CacheSize{.entries = s.ids.size()};
    });

void LinuxNotifications::wake() const {
    if (wakeWrite < 0) return;
    const char byte = 1;
    [[maybe_unused]] const auto n = ::write(wakeWrite, &byte, 1); // full pipe: a wake is pending anyway
}

void LinuxNotifications::close() {
    if (worker.joinable()) {
        stopping = true;
        wake();
        worker.join(); // the worker closes the connection
    }
    stopping = false;
    dropAsked = false;
    link = LinkState::Unavailable;
    {
        const std::scoped_lock lock{mutex};
        queue.clear();
        ids.clear();
        onTap = {};
    }
    if (wakeRead >= 0) ::close(wakeRead);
    if (wakeWrite >= 0) ::close(wakeWrite);
    wakeRead = wakeWrite = -1;
}

/// The tag of the server's notification `id`, "" when this process didn't show it. Under the lock.
std::string tagOf(const LinuxNotifications& s, std::uint32_t id) {
    const auto it = s.ids.find(id);
    return it == s.ids.end() ? std::string{} : it->second;
}

/// Appends a message's arguments. A call that fails (libdbus is out of memory) leaves the message unusable: the rest is
/// skipped, and ok() tells.
class ArgumentWriter {
public:
    ArgumentWriter(const DBusApi& api, DBusMessage* message) : m_api{api} {
        m_api.messageIterInitAppend(message, &m_iters.emplace_back());
    }

    /// Everything so far was appended.
    [[nodiscard]] bool ok() const { return m_ok; }

    template <class T>
    void basic(int type, T value) {
        if (m_ok) m_ok = m_api.messageIterAppendBasic(&m_iters.back(), type, &value) != 0;
    }
    /// A string. libdbus ends the process over one that isn't valid UTF-8, and a script's text may be any bytes.
    void string(std::string_view value) {
        const std::string valid = repairUtf8(value);
        basic(typeString, valid.c_str());
    }
    void bytes(std::span<const unsigned char> value) {
        const unsigned char* p = value.data();
        if (m_ok)
            m_ok =
                m_api.messageIterAppendFixedArray(&m_iters.back(), typeByte, &p, static_cast<int>(value.size())) != 0;
    }
    /// A container of `type` (its contents' `signature`; null for a struct and a dictionary's entry), filled by
    /// `contents`.
    template <class F>
    void container(int type, const char* signature, F contents) {
        if (!m_ok) return;
        DBusIter& outer = m_iters.back();
        DBusIter& inner = m_iters.emplace_back();
        m_ok = m_api.messageIterOpenContainer(&outer, type, signature, &inner) != 0;
        if (m_ok) {
            contents();
            if (m_ok)
                m_ok = m_api.messageIterCloseContainer(&outer, &inner) != 0;
            else
                m_api.messageIterAbandonContainer(&outer, &inner); // frees what opening it took
        }
        m_iters.pop_back();
    }

private:
    const DBusApi& m_api;
    std::list<DBusIter> m_iters; ///< the message's and the open containers', which must keep their addresses
    bool m_ok = true;
};

/// Appends the image-data hint, `{"image-data", <(iiibiiay)>}`, to the hints' dictionary.
void appendImage(ArgumentWriter& args, const LinuxNotifications& s) {
    args.container(typeDictEntry, nullptr, [&] {
        args.string("image-data");
        args.container(typeVariant, "(iiibiiay)", [&] {
            args.container(typeStruct, nullptr, [&] {
                args.basic(typeInt32, std::int32_t{s.imageWidth});
                args.basic(typeInt32, std::int32_t{s.imageHeight});
                args.basic(typeInt32, std::int32_t{s.imageWidth * 4}); // the row stride
                args.basic(typeBoolean, DBusBool{1});                  // alpha
                args.basic(typeInt32, std::int32_t{8});                // bits per sample
                args.basic(typeInt32, std::int32_t{4});                // channels
                args.container(typeArray, "y", [&] { args.bytes(s.image); });
            });
        });
    });
}

/// The icon as RGBA, scaled down by an integer factor (a box filter) to at most iconMaxSide; false when it isn't an
/// image stb_image reads.
bool decodeIcon(LinuxNotifications& s, const std::vector<std::byte>& png) {
    s.image.clear();
    s.imageWidth = s.imageHeight = 0;
    if (png.empty()) return false;
    int w = 0, h = 0, comp = 0;
    stbi::stbi_uc* pixels = stbi::stbi_load_from_memory(reinterpret_cast<const stbi::stbi_uc*>(png.data()),
                                                        static_cast<int>(png.size()), &w, &h, &comp, 4);
    if (!pixels) return false;
    const int factor = std::max(1, (std::max(w, h) + iconMaxSide - 1) / iconMaxSide);
    const int ow = std::max(1, w / factor), oh = std::max(1, h / factor);
    s.image.resize(static_cast<std::size_t>(ow) * static_cast<std::size_t>(oh) * 4);
    for (int y = 0; y < oh; ++y)
        for (int x = 0; x < ow; ++x)
            for (int c = 0; c < 4; ++c) {
                unsigned sum = 0, count = 0;
                for (int dy = 0; dy < factor && y * factor + dy < h; ++dy)
                    for (int dx = 0; dx < factor && x * factor + dx < w; ++dx, ++count)
                        sum += static_cast<unsigned>(
                            pixels[(static_cast<std::size_t>(y * factor + dy) * static_cast<std::size_t>(w) +
                                    static_cast<std::size_t>(x * factor + dx)) *
                                       4 +
                                   static_cast<std::size_t>(c)]);
                s.image[(static_cast<std::size_t>(y) * static_cast<std::size_t>(ow) + static_cast<std::size_t>(x)) * 4 +
                        static_cast<std::size_t>(c)] = static_cast<unsigned char>(sum / std::max(1u, count));
            }
    stbi::stbi_image_free(pixels);
    s.imageWidth = ow;
    s.imageHeight = oh;
    return true;
}

/// `text` for a body read as markup: what it shows is `text`.
std::string escapeMarkup(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        if (c == '&')
            out += "&amp;";
        else if (c == '<')
            out += "&lt;";
        else if (c == '>')
            out += "&gt;";
        else
            out += c;
    }
    return out;
}

/// The worker's side (see the file comment): the connection and the calls waiting for their replies.
class Worker {
public:
    Worker(LinuxNotifications& s, const DBusApi& api) : m_s{s}, m_api{api} {}
    void run();

private:
    enum class Call : std::uint8_t { ServerInformation, Capabilities, Notify };
    struct Waiting {
        Call call;
        std::string tag; ///< a Notify's
        Clock::time_point deadline;
    };

    void connect();
    /// Closes the connection: `why` logged when it was ready (or connecting, `quiet` aside), Unavailable, and the
    /// next attempt scheduled.
    void drop(std::string_view why);
    void scheduleRetry();
    /// Sends `call` (unref'd here); its reply is expected for `kind`. False when libdbus couldn't queue it.
    bool send(DBusMessage* call, Call kind, std::string tag = {});
    bool sendMethod(const char* method, Call kind);
    void takeMessages(std::vector<std::string>& taps);
    void onReply(DBusMessage* m, const Waiting& w);
    void expire();
    void sendQueued();
    bool sendNotify(const Notification& n);
    void sendClose(std::string_view tag);
    [[nodiscard]] bool notifyWaits(std::string_view tag) const;
    [[nodiscard]] int pollTimeoutMs(std::optional<Clock::time_point> stopBy) const;

    LinuxNotifications& m_s;
    const DBusApi& m_api;
    DBusConnection* m_connection = nullptr;
    int m_fd = -1;
    bool m_ready = false;                       ///< both probes answered, GetServerInformation without an error
    bool m_bodyMarkup = false;                  ///< the server reads markup in the body
    int m_probes = 0;                           ///< probes still to answer
    std::map<std::uint32_t, Waiting> m_waiting; ///< by serial
    Clock::time_point m_nextAttempt = Clock::now();
    Clock::duration m_retry = retryFirst;
    bool m_wasReady = false; ///< for the log: a server answered once, so a later one is "again"
    bool m_toldDown = false; ///< "not available" logged since the last ready connection
};

void Worker::scheduleRetry() {
    m_nextAttempt = Clock::now() + m_retry;
    m_retry = std::min(m_retry * 2, retryMost);
}

void Worker::connect() {
    DBusErrorHolder error{m_api};
    m_connection = m_api.busGetPrivate(busSession, error.get()); // the bus daemon's Hello: the one wait here
    if (!m_connection) {
        if (!m_toldDown) log::info("notifications: no session bus ({})", error.message());
        m_toldDown = true;
        m_s.link = LinkState::Unavailable;
        scheduleRetry();
        return;
    }
    m_api.connectionSetExitOnDisconnect(m_connection, 0);
    // Without an error to fill, libdbus doesn't wait for the bus daemon's answer.
    m_api.busAddMatch(m_connection, "type='signal',interface='org.freedesktop.Notifications'", nullptr);
    if (!m_api.connectionGetUnixFd(m_connection, &m_fd)) return drop("no socket");
    if (!sendMethod("GetServerInformation", Call::ServerInformation) ||
        !sendMethod("GetCapabilities", Call::Capabilities))
        return drop("no memory");
    m_probes = 2;
    m_api.connectionFlush(m_connection); // the match and the probes written: poll() then waits for the replies
}

void Worker::drop(std::string_view why) {
    if (m_connection) {
        m_api.connectionClose(m_connection); // a private connection: closed by its owner before the last unref
        m_api.connectionUnref(m_connection);
    }
    m_connection = nullptr;
    m_fd = -1;
    if (m_ready || !m_toldDown) log::warn("notifications: not available ({}); trying again later", why);
    m_toldDown = true;
    m_ready = false;
    m_probes = 0;
    m_waiting.clear();
    m_s.link = LinkState::Unavailable;
    scheduleRetry();
}

bool Worker::send(DBusMessage* call, Call kind, std::string tag) {
    std::uint32_t serial = 0;
    const bool sent = m_api.connectionSend(m_connection, call, &serial) != 0;
    m_api.messageUnref(call);
    if (!sent) return false;
    m_waiting.insert_or_assign(serial,
                               Waiting{.call = kind, .tag = std::move(tag), .deadline = Clock::now() + callTimeout});
    return true;
}

bool Worker::sendMethod(const char* method, Call kind) {
    DBusMessage* call = m_api.messageNewMethodCall(service, objectPath, interfaceName, method);
    return call && send(call, kind);
}

bool Worker::notifyWaits(std::string_view tag) const {
    return std::ranges::any_of(m_waiting,
                               [&](const auto& e) { return e.second.call == Call::Notify && e.second.tag == tag; });
}

bool Worker::sendNotify(const Notification& n) {
    std::uint32_t replaces = 0;
    {
        const std::scoped_lock lock{m_s.mutex};
        for (const auto& [id, tag] : m_s.ids)
            if (tag == n.tag) replaces = id;
    }
    DBusMessage* call = m_api.messageNewMethodCall(service, objectPath, interfaceName, "Notify");
    if (!call) return false;
    ArgumentWriter args{m_api, call};
    args.string(m_s.appName);
    args.basic(typeUint32, replaces);
    args.string("");                                           // app_icon: the image-data hint carries it
    args.string(n.title);                                      // summary
    args.string(m_bodyMarkup ? escapeMarkup(n.text) : n.text); // body
    args.container(typeArray, "s", [&] {
        args.string("default"); // the tap
        args.string("");
    });
    args.container(typeArray, "{sv}", [&] {
        if (!m_s.image.empty()) appendImage(args, m_s);
    });
    args.basic(typeInt32, std::int32_t{-1}); // expires when the server says
    if (!args.ok()) {
        m_api.messageUnref(call);
        return false;
    }
    return send(call, Call::Notify, n.tag);
}

void Worker::sendClose(std::string_view tag) {
    std::uint32_t id = 0;
    {
        const std::scoped_lock lock{m_s.mutex};
        const auto it = std::ranges::find_if(m_s.ids, [&](const auto& e) { return e.second == tag; });
        if (it == m_s.ids.end()) return;
        id = it->first;
        m_s.ids.erase(it);
    }
    DBusMessage* call = m_api.messageNewMethodCall(service, objectPath, interfaceName, "CloseNotification");
    if (!call) return;
    ArgumentWriter args{m_api, call};
    args.basic(typeUint32, id);
    if (args.ok()) m_api.connectionSend(m_connection, call, nullptr); // no reply needed
    m_api.messageUnref(call);
}

void Worker::sendQueued() {
    // Taken out of the queue under the lock, sent without it: a request whose tag's Notify waits for its reply stays.
    std::vector<LinuxRequest> now;
    {
        const std::scoped_lock lock{m_s.mutex};
        std::deque<LinuxRequest> later;
        std::set<std::string, std::less<>> held; // tags with a request kept back: the ones after it wait too
        for (LinuxRequest& r : m_s.queue) {
            if (held.contains(r.n.tag) || notifyWaits(r.n.tag)) {
                held.insert(r.n.tag);
                later.push_back(std::move(r));
            } else {
                held.insert(r.n.tag); // one per tag at a time: a Notify's id is what the next one needs
                now.push_back(std::move(r));
            }
        }
        m_s.queue = std::move(later);
    }
    for (const LinuxRequest& r : now) {
        if (r.cancel)
            sendClose(r.n.tag);
        else if (!sendNotify(r.n))
            log::warn("notifications: no memory for the notification \"{}\"", r.n.tag);
    }
    if (!now.empty()) m_api.connectionFlush(m_connection);
}

void Worker::onReply(DBusMessage* m, const Waiting& w) {
    DBusErrorHolder error{m_api};
    const bool failed = m_api.messageGetType(m) == messageError && m_api.setErrorFromMessage(error.get(), m);
    switch (w.call) {
    case Call::ServerInformation: {
        if (failed) return drop(std::format("no notification server on the session bus: {}", error.message()));
        const char *name = nullptr, *vendor = nullptr, *version = nullptr, *specVersion = nullptr;
        if (m_api.messageGetArgs(m, error.get(), typeString, &name, typeString, &vendor, typeString, &version,
                                 typeString, &specVersion, typeInvalid))
            log::info("notifications: server {} {} ({}), spec {}{}", name ? name : "?", version ? version : "?",
                      vendor ? vendor : "?", specVersion ? specVersion : "?", m_wasReady ? ", connected again" : "");
        --m_probes;
        break;
    }
    case Call::Capabilities: {
        char** names = nullptr;
        int count = 0;
        if (!failed && m_api.messageGetArgs(m, error.get(), typeArray, typeString, &names, &count, typeInvalid)) {
            m_bodyMarkup = std::ranges::contains(std::span{names, static_cast<std::size_t>(count)},
                                                 std::string_view{"body-markup"},
                                                 [](const char* name) { return std::string_view{name}; });
            m_api.freeStringArray(names);
        } else {
            m_bodyMarkup = false;
            log::warn("notifications: the server doesn't say what it can do ({})", error.message());
        }
        --m_probes;
        break;
    }
    case Call::Notify: {
        std::uint32_t id = 0;
        if (failed || !m_api.messageGetArgs(m, error.get(), typeUint32, &id, typeInvalid)) {
            log::warn("notifications: Notify failed ({})", error.message());
            return;
        }
        const std::scoped_lock lock{m_s.mutex};
        std::erase_if(m_s.ids, [&](const auto& e) { return e.second == w.tag; });
        m_s.ids.insert_or_assign(id, w.tag);
        while (m_s.ids.size() > maxIds)
            m_s.ids.erase(m_s.ids.begin()); // the server counts up: the smallest is the oldest
        return;
    }
    }
    if (m_connection && !m_ready && m_probes == 0) {
        m_ready = true;
        m_wasReady = true;
        m_toldDown = false;
        m_retry = retryFirst;
        m_s.link = LinkState::Ready;
    }
}

void Worker::takeMessages(std::vector<std::string>& taps) {
    while (m_connection) {
        DBusMessage* m = m_api.connectionPopMessage(m_connection);
        if (!m) break;
        const int type = m_api.messageGetType(m);
        if (type == messageMethodReturn || type == messageError) {
            const auto it = m_waiting.find(m_api.messageGetReplySerial(m));
            if (it != m_waiting.end()) {
                const Waiting w = std::move(it->second);
                m_waiting.erase(it);
                onReply(m, w); // may drop the connection: the loop ends
            }
        } else if (m_api.messageIsSignal(m, interfaceName, "ActionInvoked")) {
            std::uint32_t id = 0;
            const char* action = nullptr;
            DBusErrorHolder error{m_api};
            if (m_api.messageGetArgs(m, error.get(), typeUint32, &id, typeString, &action, typeInvalid) && action &&
                std::string_view{action} == "default") {
                const std::scoped_lock lock{m_s.mutex};
                if (std::string tag = tagOf(m_s, id); !tag.empty()) taps.push_back(std::move(tag));
            }
        } else if (m_api.messageIsSignal(m, interfaceName, "NotificationClosed")) {
            std::uint32_t id = 0, reason = 0;
            DBusErrorHolder error{m_api};
            if (m_api.messageGetArgs(m, error.get(), typeUint32, &id, typeUint32, &reason, typeInvalid)) {
                const std::scoped_lock lock{m_s.mutex};
                m_s.ids.erase(id);
            }
        }
        m_api.messageUnref(m);
    }
}

void Worker::expire() {
    const Clock::time_point now = Clock::now();
    for (auto it = m_waiting.begin(); it != m_waiting.end();) {
        if (it->second.deadline > now) {
            ++it;
            continue;
        }
        if (it->second.call != Call::Notify) return drop("the notification server doesn't answer");
        log::warn("notifications: no answer to the notification \"{}\"", it->second.tag);
        it = m_waiting.erase(it);
    }
}

int Worker::pollTimeoutMs(std::optional<Clock::time_point> stopBy) const {
    std::optional<Clock::time_point> until = stopBy;
    const auto sooner = [&](Clock::time_point t) { until = until ? std::min(*until, t) : t; };
    if (!m_connection) sooner(m_nextAttempt);
    for (const auto& [serial, w] : m_waiting)
        sooner(w.deadline);
    if (!until) return -1;
    const auto ms = std::chrono::ceil<std::chrono::milliseconds>(*until - Clock::now()).count();
    return static_cast<int>(std::clamp<std::int64_t>(ms, 0, std::numeric_limits<int>::max()));
}

void Worker::run() {
    std::vector<std::string> taps;
    std::optional<Clock::time_point> stopBy;
    for (;;) {
        if (m_connection && m_s.dropAsked.exchange(false)) drop("the connection was closed");
        // Stopping, only the first attempt still goes: what was queued before it waits for it.
        if (!m_connection && Clock::now() >= m_nextAttempt && (!m_s.stopping || m_s.link == LinkState::Connecting))
            connect();
        if (m_ready) sendQueued();
        if (m_s.stopping) {
            // What is queued goes if the connection is (or gets) ready in time; the replies aren't waited for.
            if (!stopBy) stopBy = Clock::now() + drainTime;
            bool queued = false;
            {
                const std::scoped_lock lock{m_s.mutex};
                queued = !m_s.queue.empty();
            }
            if (!queued || Clock::now() >= *stopBy || m_s.link == LinkState::Unavailable) break;
        }

        std::array<pollfd, 2> fds{{{m_s.wakeRead, POLLIN, 0}, {m_fd, POLLIN, 0}}};
        const nfds_t count = m_connection ? 2 : 1;
        if (::poll(fds.data(), count, pollTimeoutMs(stopBy)) < 0 && errno != EINTR) {
            drop("poll failed");
            break;
        }
        if (fds[0].revents & POLLIN) {
            std::array<char, 64> drain{};
            while (::read(m_s.wakeRead, drain.data(), drain.size()) > 0) {}
        }
        if (m_connection) {
            if (!m_api.connectionReadWrite(m_connection, 0))
                drop("the session bus connection closed");
            else
                takeMessages(taps);
            // A hang-up: the socket would stay readable.
            if (m_connection && !m_api.connectionGetIsConnected(m_connection))
                drop("the session bus connection closed");
        }
        expire();
        if (!taps.empty()) {
            TapHandler onTap;
            {
                const std::scoped_lock lock{m_s.mutex};
                onTap = m_s.onTap;
            }
            for (std::string& tag : taps)
                if (onTap) onTap(std::move(tag));
            taps.clear();
        }
    }
    if (m_connection) {
        m_api.connectionClose(m_connection);
        m_api.connectionUnref(m_connection);
        m_connection = nullptr;
    }
}

} // namespace

bool initialize(const AppIdentity& app, TapHandler onTap) {
    LinuxNotifications& s = state();
    s.close();
    const DBusApi* api = dbusApi();
    if (!api) return false;
    std::array<int, 2> pipeFds{-1, -1};
    if (::pipe2(pipeFds.data(), O_CLOEXEC | O_NONBLOCK) != 0) {
        log::warn("notifications: no pipe ({})", std::strerror(errno));
        return false;
    }
    s.wakeRead = pipeFds[0];
    s.wakeWrite = pipeFds[1];
    s.appName = app.displayName.empty() ? app.id : app.displayName;
    decodeIcon(s, app.iconPng);
    {
        const std::scoped_lock lock{s.mutex};
        s.onTap = std::move(onTap);
    }
    s.link = LinkState::Connecting;
    s.worker = std::thread{[&s, api] { Worker{s, *api}.run(); }};
    return true;
}

void shutdown() { state().close(); }

Availability availability() {
    const LinuxNotifications& s = state();
    return s.worker.joinable() && s.link != LinkState::Unavailable ? Availability::Available
                                                                   : Availability::Unavailable;
}

bool show(const Notification& n) {
    LinuxNotifications& s = state();
    if (availability() != Availability::Available) return false;
    {
        const std::scoped_lock lock{s.mutex};
        if (s.queue.size() >= maxQueued) {
            log::warn("notifications: too many waiting to be sent, \"{}\" dropped", s.queue.front().n.tag);
            s.queue.pop_front();
        }
        s.queue.push_back(LinuxRequest{.cancel = false, .n = n});
    }
    s.wake();
    return true;
}

void cancel(std::string_view tag) {
    LinuxNotifications& s = state();
    if (!s.worker.joinable()) return;
    {
        const std::scoped_lock lock{s.mutex};
        if (s.queue.size() >= maxQueued) s.queue.pop_front();
        s.queue.push_back(LinuxRequest{.cancel = true, .n = {.tag = std::string{tag}, .title = {}, .text = {}}});
    }
    s.wake();
}

void dropConnection() {
    LinuxNotifications& s = state();
    if (!s.worker.joinable()) return;
    s.dropAsked = true;
    s.wake();
}

} // namespace imlui::platform::notifications
