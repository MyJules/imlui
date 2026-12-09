// imlui.platform.notifications on Linux: org.freedesktop.Notifications over the session D-Bus (the Desktop
// Notifications Specification), through libdbus-1 loaded at run time (SDL_LoadObject, as SDL's own D-Bus code does):
// no build dependency, and a system without libdbus-1.so.3, a session bus or a notification server is Unavailable.
//
//  * One private connection to the session bus. A server may send its signals to the connection that showed the
//    notification alone (KDE's does), so the same connection shows them and listens. Two threads use it, never at
//    once: every libdbus call on it holds `mutex`. The main thread calls (Notify, CloseNotification); a small thread
//    waits on the connection's socket (poll(), with a pipe that wakes it: a call of the main thread may have read
//    signals into the connection's queue) and takes the signals: ActionInvoked with the "default" action is a tap
//    (the TapHandler, called on that thread, outside the lock); NotificationClosed forgets the id.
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

module imlui.platform.notifications;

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

constexpr const char* service = "org.freedesktop.Notifications";
constexpr const char* objectPath = "/org/freedesktop/Notifications";
constexpr const char* interfaceName = "org.freedesktop.Notifications";
constexpr int callTimeoutMs = 5000;
/// The most server ids remembered (see the file comment).
constexpr std::size_t maxIds = 256;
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
    DBusMessage* (*connectionSendWithReplyAndBlock)(DBusConnection*, DBusMessage*, int, DBusErrorData*) = nullptr;
    void (*connectionClose)(DBusConnection*) = nullptr;
    void (*connectionUnref)(DBusConnection*) = nullptr;
    DBusMessage* (*messageNewMethodCall)(const char*, const char*, const char*, const char*) = nullptr;
    void (*messageUnref)(DBusMessage*) = nullptr;
    DBusBool (*messageIsSignal)(DBusMessage*, const char*, const char*) = nullptr;
    DBusBool (*messageGetArgs)(DBusMessage*, DBusErrorData*, int, ...) = nullptr;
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
                        loadFunction(lib, a.connectionSendWithReplyAndBlock,
                                     "dbus_connection_send_with_reply_and_block") &&
                        loadFunction(lib, a.connectionClose, "dbus_connection_close") &&
                        loadFunction(lib, a.connectionUnref, "dbus_connection_unref") &&
                        loadFunction(lib, a.messageNewMethodCall, "dbus_message_new_method_call") &&
                        loadFunction(lib, a.messageUnref, "dbus_message_unref") &&
                        loadFunction(lib, a.messageIsSignal, "dbus_message_is_signal") &&
                        loadFunction(lib, a.messageGetArgs, "dbus_message_get_args") &&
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
        a.threadsInitDefault(); // two threads use the connection (never at once); libdbus 1.7+ does it itself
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

/// The connection and what goes with it, while initialized.
struct LinuxNotifications {
    std::mutex mutex; ///< every libdbus call on `connection`, and `ids` and `onTap`
    DBusConnection* connection = nullptr;
    std::map<std::uint32_t, std::string> ids; ///< the server's id -> the tag
    TapHandler onTap;
    std::string appName;
    bool bodyMarkup = false;          ///< the server reads markup in the body (hasBodyMarkup())
    std::vector<unsigned char> image; ///< the icon, RGBA
    int imageWidth = 0, imageHeight = 0;
    std::thread listener;
    std::atomic<bool> stopping{false};
    std::atomic<bool> connected{false};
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
    if (listener.joinable()) {
        stopping = true;
        wake();
        listener.join();
    }
    stopping = false;
    connected = false;
    const std::scoped_lock lock{mutex};
    if (connection) {
        const DBusApi& api = *dbusApi(); // loaded: it made the connection
        api.connectionClose(connection); // a private connection: closed by its owner before the last unref
        api.connectionUnref(connection);
    }
    connection = nullptr;
    ids.clear();
    onTap = {};
    if (wakeRead >= 0) ::close(wakeRead);
    if (wakeWrite >= 0) ::close(wakeWrite);
    wakeRead = wakeWrite = -1;
}

/// The tag of the server's notification `id`, "" when this process didn't show it. Under the lock.
std::string tagOf(const LinuxNotifications& s, std::uint32_t id) {
    const auto it = s.ids.find(id);
    return it == s.ids.end() ? std::string{} : it->second;
}

/// The listening thread (see the file comment).
void listen(LinuxNotifications& s, int connectionFd) {
    const DBusApi& api = *dbusApi();
    std::vector<std::string> taps;
    while (!s.stopping) {
        std::array<pollfd, 2> fds{{{connectionFd, POLLIN, 0}, {s.wakeRead, POLLIN, 0}}};
        if (::poll(fds.data(), fds.size(), -1) < 0 && errno != EINTR) break;
        if (fds[1].revents & POLLIN) {
            std::array<char, 64> drain{};
            while (::read(s.wakeRead, drain.data(), drain.size()) > 0) {
            }
        }
        if (s.stopping) break;
        TapHandler onTap;
        {
            const std::scoped_lock lock{s.mutex};
            if (!api.connectionReadWrite(s.connection, 0)) {
                s.connected = false;
                log::warn("notifications: the session bus connection closed");
                break;
            }
            while (DBusMessage* m = api.connectionPopMessage(s.connection)) {
                if (api.messageIsSignal(m, interfaceName, "ActionInvoked")) {
                    std::uint32_t id = 0;
                    const char* action = nullptr;
                    DBusErrorHolder error{api};
                    if (api.messageGetArgs(m, error.get(), typeUint32, &id, typeString, &action, typeInvalid) &&
                        action && std::string_view{action} == "default")
                        if (std::string tag = tagOf(s, id); !tag.empty()) taps.push_back(std::move(tag));
                } else if (api.messageIsSignal(m, interfaceName, "NotificationClosed")) {
                    std::uint32_t id = 0, reason = 0;
                    DBusErrorHolder error{api};
                    if (api.messageGetArgs(m, error.get(), typeUint32, &id, typeUint32, &reason, typeInvalid))
                        s.ids.erase(id);
                }
                api.messageUnref(m);
            }
            if (!taps.empty()) onTap = s.onTap;
            if (!api.connectionGetIsConnected(s.connection)) { // a hang-up: the socket would stay readable
                s.connected = false;
                log::warn("notifications: the session bus connection closed");
                break;
            }
        }
        for (std::string& tag : taps)
            if (onTap) onTap(std::move(tag));
        taps.clear();
    }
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
            m_ok = m_api.messageIterAppendFixedArray(&m_iters.back(), typeByte, &p, static_cast<int>(value.size())) != 0;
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
                        sum += static_cast<unsigned>(pixels[(static_cast<std::size_t>(y * factor + dy) * static_cast<std::size_t>(w) +
                                       static_cast<std::size_t>(x * factor + dx)) *
                                          4 +
                                      static_cast<std::size_t>(c)]);
                s.image[(static_cast<std::size_t>(y) * static_cast<std::size_t>(ow) + static_cast<std::size_t>(x)) *
                            4 +
                        static_cast<std::size_t>(c)] = static_cast<unsigned char>(sum / std::max(1u, count));
            }
    stbi::stbi_image_free(pixels);
    s.imageWidth = ow;
    s.imageHeight = oh;
    return true;
}

/// Calls GetServerInformation: it starts a server that D-Bus activates, and fails without one. Under the lock.
bool serverPresent(const DBusApi& api, DBusConnection* connection) {
    DBusMessage* call = api.messageNewMethodCall(service, objectPath, interfaceName, "GetServerInformation");
    if (!call) return false;
    DBusErrorHolder error{api};
    DBusMessage* reply = api.connectionSendWithReplyAndBlock(connection, call, callTimeoutMs, error.get());
    api.messageUnref(call);
    if (!reply) {
        log::info("notifications: no notification server on the session bus ({})", error.message());
        return false;
    }
    const char *name = nullptr, *vendor = nullptr, *version = nullptr, *specVersion = nullptr;
    if (api.messageGetArgs(reply, error.get(), typeString, &name, typeString, &vendor, typeString, &version,
                           typeString, &specVersion, typeInvalid))
        log::info("notifications: server {} {} ({}), spec {}", name ? name : "?", version ? version : "?",
                  vendor ? vendor : "?", specVersion ? specVersion : "?");
    api.messageUnref(reply);
    return true;
}

/// Whether the server reads the body as markup (its capability `body-markup`), so that plain text must be escaped. One
/// without it shows the body as it is, escapes too. Under the lock.
bool hasBodyMarkup(const DBusApi& api, DBusConnection* connection) {
    DBusMessage* call = api.messageNewMethodCall(service, objectPath, interfaceName, "GetCapabilities");
    if (!call) return false;
    DBusErrorHolder error{api};
    DBusMessage* reply = api.connectionSendWithReplyAndBlock(connection, call, callTimeoutMs, error.get());
    api.messageUnref(call);
    char** names = nullptr;
    int count = 0;
    bool markup = false;
    if (reply && api.messageGetArgs(reply, error.get(), typeArray, typeString, &names, &count, typeInvalid)) {
        markup =
            std::ranges::contains(std::span{names, static_cast<std::size_t>(count)}, std::string_view{"body-markup"},
                                  [](const char* name) { return std::string_view{name}; });
        api.freeStringArray(names);
    } else {
        log::warn("notifications: the server doesn't say what it can do ({})", error.message());
    }
    if (reply) api.messageUnref(reply);
    return markup;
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

} // namespace

bool initialize(const AppIdentity& app, TapHandler onTap) {
    LinuxNotifications& s = state();
    s.close();
    const DBusApi* api = dbusApi();
    if (!api) return false;
    DBusErrorHolder error{*api};
    DBusConnection* connection = api->busGetPrivate(busSession, error.get());
    if (!connection) {
        log::info("notifications: no session bus ({})", error.message());
        return false;
    }
    api->connectionSetExitOnDisconnect(connection, 0);
    int fd = -1;
    std::array<int, 2> pipeFds{-1, -1};
    const auto fail = [&] {
        api->connectionClose(connection);
        api->connectionUnref(connection);
        if (pipeFds[0] >= 0) ::close(pipeFds[0]);
        if (pipeFds[1] >= 0) ::close(pipeFds[1]);
        return false;
    };
    if (!serverPresent(*api, connection)) return fail();
    api->busAddMatch(connection, "type='signal',interface='org.freedesktop.Notifications'", error.get());
    if (api->errorIsSet(error.get())) {
        log::warn("notifications: can't listen for the server's signals ({})", error.message());
        return fail();
    }
    if (!api->connectionGetUnixFd(connection, &fd) || ::pipe2(pipeFds.data(), O_CLOEXEC | O_NONBLOCK) != 0)
        return fail();

    s.bodyMarkup = hasBodyMarkup(*api, connection);
    s.connection = connection;
    s.onTap = std::move(onTap);
    s.appName = app.displayName.empty() ? app.id : app.displayName;
    decodeIcon(s, app.iconPng);
    s.wakeRead = pipeFds[0];
    s.wakeWrite = pipeFds[1];
    s.connected = true;
    s.listener = std::thread{[&s, fd] { listen(s, fd); }};
    s.wake(); // signals the calls above read into the connection's queue
    return true;
}

void shutdown() { state().close(); }

Availability availability() {
    const LinuxNotifications& s = state();
    return s.connection && s.connected ? Availability::Available : Availability::Unavailable;
}

bool show(const Notification& n) {
    LinuxNotifications& s = state();
    const DBusApi* api = dbusApi();
    if (!api || !s.connection || !s.connected) return false;
    bool shown = false;
    {
        const std::scoped_lock lock{s.mutex};
        std::uint32_t replaces = 0;
        for (const auto& [id, tag] : s.ids)
            if (tag == n.tag) replaces = id;
        DBusMessage* call = api->messageNewMethodCall(service, objectPath, interfaceName, "Notify");
        if (!call) return false;
        ArgumentWriter args{*api, call};
        args.string(s.appName);
        args.basic(typeUint32, replaces);
        args.string("");      // app_icon: the image-data hint carries it
        args.string(n.title); // summary
        args.string(s.bodyMarkup ? escapeMarkup(n.text) : n.text); // body
        args.container(typeArray, "s", [&] {
            args.string("default"); // the tap
            args.string("");
        });
        args.container(typeArray, "{sv}", [&] {
            if (!s.image.empty()) appendImage(args, s);
        });
        args.basic(typeInt32, std::int32_t{-1}); // expires when the server says
        if (!args.ok()) {
            api->messageUnref(call);
            log::warn("notifications: no memory for the notification \"{}\"", n.tag);
            return false;
        }

        DBusErrorHolder error{*api};
        DBusMessage* reply = api->connectionSendWithReplyAndBlock(s.connection, call, callTimeoutMs, error.get());
        api->messageUnref(call);
        if (!reply) {
            log::warn("notifications: Notify failed ({})", error.message());
        } else {
            std::uint32_t id = 0;
            if (api->messageGetArgs(reply, error.get(), typeUint32, &id, typeInvalid)) {
                std::erase_if(s.ids, [&](const auto& e) { return e.second == n.tag; });
                s.ids.insert_or_assign(id, n.tag);
                while (s.ids.size() > maxIds)
                    s.ids.erase(s.ids.begin()); // the server counts up: the smallest is the oldest
                shown = true;
            }
            api->messageUnref(reply);
        }
    }
    s.wake(); // the call may have read signals into the queue: the listener takes them
    return shown;
}

void cancel(std::string_view tag) {
    LinuxNotifications& s = state();
    const DBusApi* api = dbusApi();
    if (!api || !s.connection || !s.connected) return;
    {
        const std::scoped_lock lock{s.mutex};
        const auto it = std::ranges::find_if(s.ids, [&](const auto& e) { return e.second == tag; });
        if (it == s.ids.end()) return;
        const std::uint32_t id = it->first;
        s.ids.erase(it);
        DBusMessage* call = api->messageNewMethodCall(service, objectPath, interfaceName, "CloseNotification");
        if (!call) return;
        ArgumentWriter args{*api, call};
        args.basic(typeUint32, id);
        if (args.ok()) {
            api->connectionSend(s.connection, call, nullptr); // no reply needed
            api->connectionFlush(s.connection);
        }
        api->messageUnref(call);
    }
    s.wake();
}

} // namespace imlui::platform::notifications
