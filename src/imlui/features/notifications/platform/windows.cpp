// imlui.features.notifications.platform on Windows: WinRT toasts through the raw ABI (the SDK's
// windows.ui.notifications.h, no C++/WinRT), shown by a ToastNotifier made for the app's AppUserModelID.
//
// The app isn't packaged, so it has no AUMID of its own: initialize() registers one under
// HKCU\Software\Classes\AppUserModelId\<id> (DisplayName, and IconUri: the app's icon written as a PNG into its data
// folder), the way unpackaged apps make Windows show their name and icon on a toast. Only what changed is written.
// The process's own AUMID (SetCurrentProcessExplicitAppUserModelID) is left alone: CreateToastNotifierWithId() shows
// under the registered id without it, and setting it would regroup the app's taskbar button under that id, apart from
// a pinned shortcut that doesn't carry the same id.
//
// COM: SDL has made the main thread a single-threaded apartment by the time the window is open (WIN_CoInitialize).
// RoInitialize(single-threaded) then returns S_FALSE: a reference of ours, given back by shutdown() with
// RoUninitialize. RPC_E_CHANGED_MODE (the thread is already multithreaded) works as well, but the reference isn't ours,
// so shutdown() doesn't give one back.
//
// A tap: each toast shown has an Activated handler (and a Dismissed one), agile (IAgileObject), so Windows calls them
// on a thread of its pool, without marshalling to the main thread; the TapHandler may be called on any thread. A
// fresh process has no handler on the toasts of an earlier run, so their taps are never reported. Clicking such a
// toast in the notification center does nothing at all: there is no COM activator registered to start the app (the
// cross-platform subset launches nothing). The handlers of the last maxToasts toasts are kept; a toast that was
// tapped, cancelled or replaced gives its own up.
module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>  // the registry (advapi32), MultiByteToWideChar
#include <roapi.h>    // RoInitialize, RoGetActivationFactory, RoActivateInstance (runtimeobject)
#include <winstring.h> // HSTRING (runtimeobject)
#include <wrl/client.h> // Microsoft::WRL::ComPtr only (no WRL runtime classes)
#include <windows.data.xml.dom.h>
#include <windows.ui.notifications.h>

module imlui.features.notifications.platform;

import std;

import imlui.diag.cache_registry;
import imlui.log;
import imlui.platform.leak_report;

namespace imlui::platform::notifications {

namespace {

namespace toasts = ABI::Windows::UI::Notifications;
namespace xml = ABI::Windows::Data::Xml::Dom;
using Microsoft::WRL::ComPtr;

/// The Group of every toast this module shows: RemoveGroupedTagWithId() finds a toast by its tag and group.
constexpr std::wstring_view toastGroup = L"imlui";
/// A toast's Tag holds at most 64 UTF-16 code units: a longer tag is replaced by its hash.
constexpr std::size_t maxTagLength = 64;
/// The toasts whose handlers are kept (the oldest's are dropped beyond: a toast that old was long seen).
constexpr std::size_t maxToasts = 32;

// The interfaces a handler answers to (hand-written rather than __uuidof, a language extension): the two
// ITypedEventHandler specializations (windows.ui.notifications.h), IAgileObject and IUnknown.
constexpr GUID activatedHandlerIid{0xab54de2d, 0x97d9, 0x5528, {0xb6, 0xad, 0x10, 0x5a, 0xfe, 0x15, 0x65, 0x30}};
constexpr GUID dismissedHandlerIid{0x61c2402f, 0x0ed0, 0x5a18, {0xab, 0x69, 0x59, 0xf4, 0xaa, 0x99, 0xa3, 0x68}};
constexpr GUID agileObjectIid{0x94ea2b94, 0xe9cc, 0x49e0, {0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90}};
constexpr GUID unknownIid{0x00000000, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

using ActivatedHandler = ABI::Windows::Foundation::ITypedEventHandler<toasts::ToastNotification*, IInspectable*>;
using DismissedHandler =
    ABI::Windows::Foundation::ITypedEventHandler<toasts::ToastNotification*, toasts::ToastDismissedEventArgs*>;

std::string hex(HRESULT hr) { return std::format("{:#010x}", static_cast<std::uint32_t>(hr)); }

std::wstring wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

/// An HSTRING that owns its copy of the text.
class HString {
public:
    explicit HString(std::wstring_view s) {
        if (FAILED(WindowsCreateString(s.data(), static_cast<UINT32>(s.size()), &m_string))) m_string = nullptr;
    }
    ~HString() { WindowsDeleteString(m_string); }
    HString(const HString&) = delete;
    HString& operator=(const HString&) = delete;
    HString(HString&&) = delete;
    HString& operator=(HString&&) = delete;

    [[nodiscard]] HSTRING get() const { return m_string; }

private:
    HSTRING m_string = nullptr;
};

/// The tag as the toast's Tag: itself, or "#" and a hash (FNV-1a, the same in every run) when it's too long.
std::wstring toastTag(std::string_view tag) {
    std::wstring w = wide(tag);
    if (w.size() <= maxTagLength) return w;
    std::uint64_t h = 14695981039346656037ull;
    for (const char c : tag) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return std::format(L"#{:016x}", h);
}

/// `s` as XML text: the markup characters escaped, the characters XML 1.0 can't hold (controls) dropped.
void appendXmlText(std::wstring& out, std::wstring_view s) {
    for (const wchar_t c : s) {
        switch (c) {
        case L'&': out += L"&amp;"; break;
        case L'<': out += L"&lt;"; break;
        case L'>': out += L"&gt;"; break;
        case L'"': out += L"&quot;"; break;
        case L'\'': out += L"&apos;"; break;
        default:
            if (c >= 0x20 || c == L'\t' || c == L'\n' || c == L'\r') out += c;
        }
    }
}

std::wstring toastXml(const Notification& n) {
    std::wstring x = L"<toast><visual><binding template=\"ToastGeneric\"><text>";
    appendXmlText(x, wide(n.title));
    x += L"</text>";
    if (!n.text.empty()) {
        x += L"<text>";
        appendXmlText(x, wide(n.text));
        x += L"</text>";
    }
    x += L"</binding></visual></toast>";
    return x;
}

/// What the handlers share with the main thread: the TapHandler, set by initialize() and dropped by shutdown().
struct Shared {
    std::mutex mutex;
    TapHandler onTap;
};
Shared& shared() {
    static Shared* const instance = newUntilExit<Shared>([](Shared& s) { s.onTap = nullptr; });
    return *instance;
}

/// A shown toast's side its handlers hold: its tag, and whether it is gone (tapped, or hidden by the app: cancelled,
/// replaced), so the main thread drops its handlers.
struct Registration {
    explicit Registration(std::string t) : tag{std::move(t)} {}
    std::string tag;
    std::atomic<bool> finished{false};
};

/// An event handler for a toast: a COM object, agile, reference counted; calls `onEvent` with the event's arguments.
template <class Interface, class Args>
class EventHandler final : public Interface {
public:
    using Callback = void (*)(Registration& registration, Args* args);

    EventHandler(const GUID& iid, std::shared_ptr<Registration> registration, Callback onEvent)
        : m_iid{iid}, m_registration{std::move(registration)}, m_onEvent{onEvent} {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override {
        if (!object) return E_POINTER;
        if (riid == m_iid || riid == unknownIid || riid == agileObjectIid) {
            *object = static_cast<Interface*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG refs = --m_refs;
        if (refs == 0) delete this;
        return refs;
    }
    HRESULT STDMETHODCALLTYPE Invoke(toasts::IToastNotification*, Args* args) override {
        m_onEvent(*m_registration, args);
        return S_OK;
    }

private:
    ~EventHandler() = default;

    GUID m_iid;
    std::shared_ptr<Registration> m_registration;
    Callback m_onEvent;
    std::atomic<ULONG> m_refs{1};
};

void onActivated(Registration& registration, IInspectable*) {
    registration.finished = true;
    const std::scoped_lock lock{shared().mutex};
    if (shared().onTap) shared().onTap(registration.tag);
}

void onDismissed(Registration& registration, toasts::IToastDismissedEventArgs* args) {
    // Hidden by the app (cancelled, replaced): gone. The user's dismissal may leave it in the notification center,
    // and a timeout does, where it can still be tapped: its handlers stay (within maxToasts).
    toasts::ToastDismissalReason reason{};
    if (args && SUCCEEDED(args->get_Reason(&reason)) && reason == toasts::ToastDismissalReason_ApplicationHidden)
        registration.finished = true;
}

/// A toast shown and its handlers.
struct Shown {
    std::shared_ptr<Registration> registration;
    ComPtr<toasts::IToastNotification> toast;
    EventRegistrationToken activated{};
    EventRegistrationToken dismissed{};
};

/// The main thread's state between initialize() and shutdown().
struct State {
    bool initialized = false;
    bool ownsRoInitialize = false; ///< RoInitialize returned S_OK or S_FALSE: shutdown() gives the reference back
    std::wstring aumid;
    ComPtr<toasts::IToastNotifier> notifier;
    ComPtr<toasts::IToastNotificationFactory> factory;
    ComPtr<toasts::IToastNotificationHistory> history;
    std::deque<Shown> shown; ///< oldest first, at most maxToasts
};
/// Kept until the process ends: if shutdown() never ran, its COM references aren't released after COM is gone.
State& state() {
    static State* const instance = newUntilExit<State>([](State& s) {
        for (Shown& t : s.shown) t.toast.Detach();
        s.notifier.Detach();
        s.factory.Detach();
        s.history.Detach();
        s = State{};
    });
    return *instance;
}

const bool registered =
    diag::registerCache("notifications.toasts", diag::Bound::cap(maxToasts), [](const diag::CacheContext&) {
        return diag::CacheSize{.entries = state().shown.size()};
    });

void unhook(Shown& t) {
    if (!t.toast) return;
    t.toast->remove_Activated(t.activated);
    t.toast->remove_Dismissed(t.dismissed);
    t.toast.Reset();
}

/// Drops the handlers of the toasts that are gone, and of the one with `tag` if given.
void prune(std::optional<std::string_view> tag = std::nullopt) {
    auto& shown = state().shown;
    std::erase_if(shown, [&](Shown& t) {
        if (!t.registration->finished && (!tag || t.registration->tag != *tag)) return false;
        unhook(t);
        return true;
    });
}

/// Sets `name` of `key` to `value`, unless it holds that already.
bool setString(HKEY key, const wchar_t* name, const std::wstring& value) {
    DWORD size = 0;
    if (RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, nullptr, &size) == ERROR_SUCCESS &&
        size == (value.size() + 1) * sizeof(wchar_t)) {
        std::wstring current(value.size() + 1, L'\0');
        if (RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, current.data(), &size) == ERROR_SUCCESS &&
            std::wstring_view{current.c_str()} == value)
            return true;
    }
    const auto bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), bytes) == ERROR_SUCCESS;
}

/// Writes `png` to `path` unless the file holds it already. False when it can't.
bool writeIcon(const std::filesystem::path& path, std::span<const std::byte> png) {
    std::error_code ec;
    if (std::filesystem::file_size(path, ec) == png.size() && !ec) {
        std::ifstream in{path, std::ios::binary};
        std::vector<std::byte> current(png.size());
        if (in.read(reinterpret_cast<char*>(current.data()), static_cast<std::streamsize>(current.size())) &&
            std::ranges::equal(current, png))
            return true;
    }
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out{path, std::ios::binary | std::ios::trunc};
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    return static_cast<bool>(out);
}

/// `p` in UTF-8 for a message: never throws, where path::string() does for a name outside the ANSI code page.
std::string shown(const std::filesystem::path& p) {
    try {
        const std::u8string s = p.u8string();
        return std::string{s.begin(), s.end()};
    } catch (const std::exception&) { // an unpaired surrogate
        return "?";
    }
}

/// Registers the AUMID for an unpackaged app: HKCU\Software\Classes\AppUserModelId\<id>, DisplayName and IconUri.
bool registerAumid(const AppIdentity& app, const std::wstring& aumid) {
    std::optional<std::wstring> iconUri;
    if (!app.iconPng.empty() && !app.dataDir.empty()) {
        std::error_code ec;
        const std::filesystem::path icon = std::filesystem::absolute(app.dataDir / "notification-icon.png", ec);
        if (!ec && writeIcon(icon, app.iconPng))
            iconUri = icon.wstring();
        else
            log::warn("notifications: couldn't write the icon into {}", shown(app.dataDir));
    }

    const std::wstring path = L"Software\\Classes\\AppUserModelId\\" + aumid;
    HKEY key = nullptr;
    if (const LSTATUS s = RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0, KEY_QUERY_VALUE | KEY_SET_VALUE,
                                          nullptr, &key, nullptr);
        s != ERROR_SUCCESS) {
        log::warn("notifications: couldn't register the AppUserModelID {} (error {})", app.id, s);
        return false;
    }
    const std::wstring name = wide(app.displayName.empty() ? app.id : app.displayName);
    bool ok = setString(key, L"DisplayName", name);
    if (iconUri)
        ok = setString(key, L"IconUri", *iconUri) && ok;
    else
        RegDeleteValueW(key, L"IconUri"); // none now: Windows shows a generic icon rather than an old one
    RegCloseKey(key);
    if (!ok) log::warn("notifications: couldn't write the AppUserModelID {}'s values", app.id);
    return ok;
}

template <class T>
HRESULT activationFactory(std::wstring_view runtimeClass, ComPtr<T>& factory) {
    const HString name{runtimeClass};
    // roapi.h's helper: its IID_PPV_ARGS (__uuidof, a language extension) stays inside the SDK's header.
    return ABI::Windows::Foundation::GetActivationFactory(name.get(), factory.ReleaseAndGetAddressOf());
}

/// Sets up the notifier, the factory and the history for `aumid`. False, with the reason logged, when one fails.
bool connect(State& s) {
    ComPtr<toasts::IToastNotificationManagerStatics> manager;
    HRESULT hr = activationFactory(L"Windows.UI.Notifications.ToastNotificationManager", manager);
    if (SUCCEEDED(hr)) {
        const HString aumid{s.aumid};
        hr = manager->CreateToastNotifierWithId(aumid.get(), s.notifier.ReleaseAndGetAddressOf());
    }
    if (FAILED(hr)) {
        log::warn("notifications: no toast notifier ({}): WinRT toasts unavailable", hex(hr));
        return false;
    }
    ComPtr<toasts::IToastNotificationManagerStatics2> manager2;
    hr = manager.As(&manager2);
    if (SUCCEEDED(hr)) hr = manager2->get_History(s.history.ReleaseAndGetAddressOf());
    if (SUCCEEDED(hr)) hr = activationFactory(L"Windows.UI.Notifications.ToastNotification", s.factory);
    if (FAILED(hr)) {
        log::warn("notifications: toast history or factory unavailable ({})", hex(hr));
        return false;
    }
    return true;
}

/// The notifier's setting; nullopt when Windows can't tell: for an AUMID that has never shown a toast it answers
/// ERROR_NOT_FOUND (0x80070490), and the app has no entry in Settings to turn off yet, so that counts as enabled.
std::optional<toasts::NotificationSetting> setting(const State& s) {
    toasts::NotificationSetting value{};
    if (const HRESULT hr = s.notifier->get_Setting(&value); FAILED(hr)) {
        log::debug("notifications: the notifier's setting unknown ({})", hex(hr));
        return std::nullopt;
    }
    return value;
}

} // namespace

bool initialize(const AppIdentity& app, TapHandler onTap) {
    shutdown();
    State& s = state();
    // An AUMID is at most 128 characters, a registry key's name has no backslash.
    if (app.id.empty() || app.id.size() > 128 || app.id.find('\\') != std::string::npos) {
        log::warn("notifications: \"{}\" can't be an AppUserModelID", app.id);
        return false;
    }

    const HRESULT hr = RoInitialize(RO_INIT_SINGLETHREADED);
    if (hr == S_OK || hr == S_FALSE) {
        s.ownsRoInitialize = true;
    } else if (hr != RPC_E_CHANGED_MODE) {
        log::warn("notifications: RoInitialize failed ({})", hex(hr));
        return false;
    }
    s.initialized = true;
    // What fails or throws from here on gives back what was taken: the RoInitialize reference, the COM objects.
    struct Undo {
        bool done = false;
        ~Undo() {
            if (!done) shutdown();
        }
    } undo;
    // Copied, not moved: a moved string brings its debug block into what is kept until the exit, a leak in the report.
    const std::wstring aumid = wide(app.id);
    s.aumid = aumid;
    if (!registerAumid(app, s.aumid) || !connect(s)) return false;
    undo.done = true;
    {
        const std::scoped_lock lock{shared().mutex};
        shared().onTap = std::move(onTap);
    }
    log::debug("notifications: toasts as {}", app.id);
    return true;
}

void shutdown() {
    {
        const std::scoped_lock lock{shared().mutex};
        shared().onTap = nullptr;
    }
    State& s = state();
    if (!s.initialized) return;
    for (Shown& t : s.shown) unhook(t);
    s.shown.clear();
    s.notifier.Reset();
    s.factory.Reset();
    s.history.Reset();
    if (s.ownsRoInitialize) RoUninitialize();
    s = State{};
}

Availability availability() {
    const State& s = state();
    if (!s.notifier) return Availability::Unavailable;
    const auto value = setting(s);
    if (!value || *value == toasts::NotificationSetting_Enabled) return Availability::Available;
    return Availability::Blocked;
}

bool show(const Notification& n) {
    State& s = state();
    if (!s.notifier) return false;
    if (const auto value = setting(s); value && *value != toasts::NotificationSetting_Enabled) {
        log::debug("notifications: toasts are off for the app (setting {})", static_cast<int>(*value));
        return false;
    }
    prune(n.tag);

    ComPtr<IInspectable> inspectable;
    ComPtr<xml::IXmlDocument> document;
    ComPtr<xml::IXmlDocumentIO> documentIo;
    const HString xmlClass{L"Windows.Data.Xml.Dom.XmlDocument"};
    HRESULT hr = RoActivateInstance(xmlClass.get(), inspectable.GetAddressOf());
    if (SUCCEEDED(hr)) hr = inspectable.As(&document);
    if (SUCCEEDED(hr)) hr = inspectable.As(&documentIo);
    if (SUCCEEDED(hr)) {
        const HString content{toastXml(n)};
        hr = documentIo->LoadXml(content.get());
    }
    Shown t;
    t.registration = std::make_shared<Registration>(n.tag);
    if (SUCCEEDED(hr)) hr = s.factory->CreateToastNotification(document.Get(), t.toast.GetAddressOf());
    ComPtr<toasts::IToastNotification2> toast2;
    if (SUCCEEDED(hr)) hr = t.toast.As(&toast2);
    if (SUCCEEDED(hr)) {
        const HString tag{toastTag(n.tag)};
        hr = toast2->put_Tag(tag.get());
    }
    if (SUCCEEDED(hr)) {
        const HString group{toastGroup};
        hr = toast2->put_Group(group.get());
    }
    if (FAILED(hr)) {
        log::warn("notifications: couldn't make the toast \"{}\" ({})", n.tag, hex(hr));
        return false;
    }

    // The handlers start with one reference each, which add_* takes its own beside; ComPtr's Attach gives ours back.
    ComPtr<ActivatedHandler> activated;
    activated.Attach(new EventHandler<ActivatedHandler, IInspectable>{activatedHandlerIid, t.registration, onActivated});
    ComPtr<DismissedHandler> dismissed;
    dismissed.Attach(new EventHandler<DismissedHandler, toasts::IToastDismissedEventArgs>{
        dismissedHandlerIid, t.registration, onDismissed});
    hr = t.toast->add_Activated(activated.Get(), &t.activated);
    if (SUCCEEDED(hr)) hr = t.toast->add_Dismissed(dismissed.Get(), &t.dismissed);
    if (SUCCEEDED(hr)) hr = s.notifier->Show(t.toast.Get());
    if (FAILED(hr)) {
        log::warn("notifications: couldn't show the toast \"{}\" ({})", n.tag, hex(hr));
        unhook(t);
        return false;
    }
    s.shown.push_back(std::move(t));
    if (s.shown.size() > maxToasts) {
        unhook(s.shown.front());
        s.shown.pop_front();
    }
    return true;
}

void cancel(std::string_view tag) {
    State& s = state();
    if (!s.history) return;
    prune(tag);
    const HString winTag{toastTag(tag)};
    const HString group{toastGroup};
    const HString aumid{s.aumid};
    // Fails when no such toast is shown (any more): nothing to remove.
    if (const HRESULT hr = s.history->RemoveGroupedTagWithId(winTag.get(), group.get(), aumid.get()); FAILED(hr))
        log::debug("notifications: no toast \"{}\" to remove ({})", tag, hex(hr));
}

void dropConnection() {}

} // namespace imlui::platform::notifications
