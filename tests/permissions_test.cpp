// Runtime permissions: the names and their rules (imlui.runtime.permissions: what each name stands for on Android at
// each SDK level, how the states of several Android permissions make one status, the Windows privacy settings and
// pages, the declared list), the service (imlui.app.permissions: the cache, one dialog at a time, requests waiting in
// the background, injected statuses) with a backend that plays a device's dialogs, and the Lua functions
// (permission(), requestPermission(), openAppSettings(), native.injectPermission) in the headless harness.
#include <gtest/gtest.h>

import std;

import imlui.app.permissions;
import imlui.lua.errors;
import imlui.runtime.main_thread;
import imlui.runtime.permissions;
import imlui.types.future;
import imlui.test.headless_frame;

using namespace imlui;
using namespace imlui::permissions;

namespace {

std::string ap(std::string_view name) { return "android.permission." + std::string{name}; }

AndroidMapping mapping(std::vector<std::string> permissions, AndroidRule rule = AndroidRule::All) {
    return {std::move(permissions), rule};
}

std::optional<Status> combine(AndroidRule rule, std::initializer_list<AndroidState> states) {
    return combineAndroid(rule, std::vector<AndroidState>(states));
}

/// A device's permissions: statuses by name, and a dialog that shows until answer() closes it.
struct FakeDevice {
    std::map<std::string, Status, std::less<>> statuses;
    std::vector<std::string> dialogs; ///< the names a dialog was shown for, in order
    std::optional<std::string> open;  ///< the name whose dialog is up
    int queries = 0;
    bool showsDialogs = true;
    std::vector<std::optional<std::string>> settingsOpened;

    Backend backend() {
        return Backend{
            .query = [this](std::string_view name) -> std::expected<Status, std::string> {
                ++queries;
                if (name == "contacts") return std::unexpected{undeclaredMessage(name)};
                const auto it = statuses.find(name);
                return it == statuses.end() ? Status::Prompt : it->second;
            },
            .request =
                [this](std::string_view name) {
                    if (!showsDialogs || open) return false;
                    dialogs.emplace_back(name);
                    open = std::string{name};
                    return true;
                },
            .openSettings =
                [this](std::optional<std::string_view> name) {
                    settingsOpened.emplace_back(name ? std::optional<std::string>{std::string{*name}} : std::nullopt);
                    return true;
                },
            .dialogPending = [this] { return open.has_value(); },
        };
    }
    /// The user answers the dialog that is up with `status`.
    void answer(Status status) {
        ASSERT_TRUE(open.has_value());
        statuses.insert_or_assign(*open, status);
        open.reset();
        dialogClosed();
    }
    /// The dialog that is up goes with `status` and no result (the activity that asked is gone).
    void lose(Status status) {
        ASSERT_TRUE(open.has_value());
        statuses.insert_or_assign(*open, status);
        open.reset();
    }
};

class PermissionsTest : public ::testing::Test {
protected:
    void SetUp() override {
        reset();
        setDeclared(std::nullopt);
        setBackend(m_device.backend());
    }
    void TearDown() override {
        reset();
        setDeclared(std::nullopt);
    }

    FakeDevice m_device;
};

std::string valueOf(const Future<std::string>& f) {
    if (const std::string* v = f.value()) return *v;
    return f.pending() ? "<pending>" : "<" + f.error() + ">";
}

} // namespace

TEST(PermissionRules, StatusNamesRoundTrip) {
    for (const Status s : {Status::Granted, Status::Prompt, Status::Denied, Status::Blocked, Status::Limited})
        EXPECT_EQ(statusNamed(statusName(s)), s);
    EXPECT_EQ(statusName(Status::Limited), "limited");
    EXPECT_EQ(statusNamed("allowed"), std::nullopt);
}

TEST(PermissionRules, KnownNames) {
    for (const std::string_view n : knownNames)
        EXPECT_TRUE(isKnown(n)) << n;
    EXPECT_TRUE(isKnown("android.permission.READ_CALENDAR"));
    EXPECT_FALSE(isKnown("android.permission."));
    EXPECT_FALSE(isKnown("camra"));
    EXPECT_FALSE(isKnown("Camera"));
    EXPECT_EQ(unknownMessage("camra"),
              "unknown permission 'camra' (camera, microphone, location, notifications, photos, contacts, bluetooth, "
              "internet, or a full android.permission.X name)");
    EXPECT_EQ(undeclaredMessage("camera"), "permission 'camera' isn't declared: add it to imlui_add_app's PERMISSIONS");
}

TEST(PermissionRules, AndroidMappingBySdk) {
    EXPECT_EQ(androidMapping("camera", 34), mapping({ap("CAMERA")}));
    EXPECT_EQ(androidMapping("microphone", 26), mapping({ap("RECORD_AUDIO")}));
    EXPECT_EQ(androidMapping("contacts", 30), mapping({ap("READ_CONTACTS")}));
    EXPECT_EQ(androidMapping("location", 29),
              mapping({ap("ACCESS_FINE_LOCATION"), ap("ACCESS_COARSE_LOCATION")}, AndroidRule::FullOrLimited));
    EXPECT_EQ(androidMapping("notifications", 33), mapping({ap("POST_NOTIFICATIONS")}));
    EXPECT_EQ(androidMapping("notifications", 32), mapping({}));
    EXPECT_EQ(androidMapping("photos", 35),
              mapping({ap("READ_MEDIA_IMAGES"), ap("READ_MEDIA_VISUAL_USER_SELECTED")}, AndroidRule::FullOrLimited));
    EXPECT_EQ(androidMapping("photos", 34),
              mapping({ap("READ_MEDIA_IMAGES"), ap("READ_MEDIA_VISUAL_USER_SELECTED")}, AndroidRule::FullOrLimited));
    EXPECT_EQ(androidMapping("photos", 33), mapping({ap("READ_MEDIA_IMAGES")}));
    EXPECT_EQ(androidMapping("photos", 32), mapping({ap("READ_EXTERNAL_STORAGE")}));
    EXPECT_EQ(androidMapping("photos", 26), mapping({ap("READ_EXTERNAL_STORAGE")}));
    EXPECT_EQ(androidMapping("bluetooth", 31), mapping({ap("BLUETOOTH_CONNECT"), ap("BLUETOOTH_SCAN")}));
    EXPECT_EQ(androidMapping("bluetooth", 30), mapping({}));
    EXPECT_EQ(androidMapping("internet", 34), mapping({}));
    EXPECT_EQ(androidMapping("android.permission.READ_CALENDAR", 34), mapping({ap("READ_CALENDAR")}));
}

TEST(PermissionRules, AndroidStatesCombine) {
    using enum AndroidState;
    const auto all = AndroidRule::All, full = AndroidRule::FullOrLimited;
    EXPECT_EQ(combine(all, {}), Status::Granted);
    EXPECT_EQ(combine(all, {Granted}), Status::Granted);
    EXPECT_EQ(combine(all, {Prompt}), Status::Prompt);
    EXPECT_EQ(combine(all, {Denied}), Status::Denied);
    EXPECT_EQ(combine(all, {Blocked}), Status::Blocked);
    EXPECT_EQ(combine(all, {Granted, Granted}), Status::Granted);
    EXPECT_EQ(combine(all, {Granted, Prompt}), Status::Prompt);
    EXPECT_EQ(combine(all, {Denied, Blocked}), Status::Blocked);
    EXPECT_EQ(combine(all, {Prompt, Denied}), Status::Denied);
    EXPECT_EQ(combine(all, {Granted, Undeclared}), std::nullopt);
    // Location: fine granted is granted, coarse alone limited. Photos (Android 14): all images granted, or only the
    // ones the user picked: limited.
    EXPECT_EQ(combine(full, {Granted, Granted}), Status::Granted);
    EXPECT_EQ(combine(full, {Granted, Denied}), Status::Granted);
    EXPECT_EQ(combine(full, {Denied, Granted}), Status::Limited);
    EXPECT_EQ(combine(full, {Blocked, Granted}), Status::Limited);
    EXPECT_EQ(combine(full, {Prompt, Prompt}), Status::Prompt);
    EXPECT_EQ(combine(full, {Denied, Denied}), Status::Denied);
    EXPECT_EQ(combine(full, {Blocked, Denied}), Status::Blocked);
    EXPECT_EQ(combine(full, {Undeclared, Granted}), std::nullopt);
    EXPECT_EQ(androidState(0), Granted);
    EXPECT_EQ(androidState(4), Undeclared);
    EXPECT_EQ(androidState(7), Prompt);
    EXPECT_EQ(androidState(-1), Prompt);
}

TEST(PermissionRules, WindowsSettings) {
    EXPECT_EQ(windowsConsentStore("camera"), "webcam");
    EXPECT_EQ(windowsConsentStore("microphone"), "microphone");
    EXPECT_EQ(windowsConsentStore("location"), "location");
    EXPECT_EQ(windowsConsentStore("photos"), "");
    EXPECT_EQ(windowsSettingsUri("camera"), "ms-settings:privacy-webcam");
    EXPECT_EQ(windowsSettingsUri("microphone"), "ms-settings:privacy-microphone");
    EXPECT_EQ(windowsSettingsUri("location"), "ms-settings:privacy-location");
    EXPECT_EQ(windowsSettingsUri("notifications"), "ms-settings:notifications");
    EXPECT_EQ(windowsSettingsUri("contacts"), "ms-settings:privacy-contacts");
    EXPECT_EQ(windowsSettingsUri("bluetooth"), "ms-settings:privacy");
    EXPECT_EQ(windowsSettingsUri(std::nullopt), "ms-settings:privacy");
}

TEST(PermissionRules, DeclaredList) {
    const auto before = declared();
    setDeclared(std::nullopt);
    EXPECT_TRUE(isDeclared("camera")); // nothing declared: no check
    declarePermissions({"camera", "photos"});
    declarePermissions({"photos", "android.permission.READ_CALENDAR"}); // adds, once each
    EXPECT_EQ(declared(), (std::vector<std::string>{"camera", "photos", "android.permission.READ_CALENDAR"}));
    EXPECT_TRUE(isDeclared("camera"));
    EXPECT_TRUE(isDeclared("android.permission.READ_CALENDAR"));
    EXPECT_FALSE(isDeclared("microphone"));
    EXPECT_FALSE(isDeclared("internet"));
    setDeclared(before);
}

TEST_F(PermissionsTest, StatusIsCachedUntilInvalidated) {
    m_device.statuses["camera"] = Status::Denied;
    EXPECT_EQ(status("camera"), Status::Denied);
    EXPECT_EQ(status("camera"), Status::Denied);
    EXPECT_EQ(m_device.queries, 1);
    m_device.statuses["camera"] = Status::Granted; // the user changed it in the settings
    EXPECT_EQ(status("camera"), Status::Denied);
    setForeground(false);
    setForeground(true); // back from the settings
    EXPECT_EQ(status("camera"), Status::Granted);
    EXPECT_EQ(m_device.queries, 2);
}

TEST_F(PermissionsTest, NamesAreCheckedFirst) {
    EXPECT_EQ(status("camra").error(), unknownMessage("camra"));
    EXPECT_EQ(request("camra").error(), unknownMessage("camra"));
    EXPECT_EQ(openSettings("camra").error(), unknownMessage("camra"));
    EXPECT_EQ(status("contacts").error(), undeclaredMessage("contacts")); // the device's manifest lacks it
    declarePermissions({"camera"});
    EXPECT_EQ(status("microphone").error(), undeclaredMessage("microphone"));
    EXPECT_EQ(request("microphone").error(), undeclaredMessage("microphone"));
    EXPECT_EQ(status("camera"), Status::Prompt);
    EXPECT_EQ(m_device.queries, 2); // contacts, camera: an undeclared name never reaches the OS
}

TEST_F(PermissionsTest, GrantedOrBlockedSettlesAtOnceWithoutADialog) {
    m_device.statuses["camera"] = Status::Granted;
    m_device.statuses["microphone"] = Status::Blocked;
    const auto camera = request("camera");
    const auto microphone = request("microphone");
    ASSERT_TRUE(camera && microphone);
    EXPECT_EQ(valueOf(*camera), "granted");
    EXPECT_EQ(valueOf(*microphone), "blocked");
    EXPECT_TRUE(m_device.dialogs.empty());
    EXPECT_EQ(pendingRequests(), 0u);
}

TEST_F(PermissionsTest, WithoutADialogARequestSettlesWithTheStatus) {
    m_device.showsDialogs = false; // a desktop
    m_device.statuses["location"] = Status::Denied;
    const auto f = request("location");
    ASSERT_TRUE(f);
    EXPECT_EQ(valueOf(*f), "denied");
    EXPECT_EQ(pendingRequests(), 0u);
}

TEST_F(PermissionsTest, OneDialogAtATime) {
    m_device.statuses["camera"] = Status::Prompt;
    m_device.statuses["microphone"] = Status::Denied;
    m_device.statuses["location"] = Status::Prompt;
    const auto camera = request("camera");
    const auto microphone = request("microphone");
    const auto again = request("camera"); // asked twice before the first dialog closed
    ASSERT_TRUE(camera && microphone && again);
    EXPECT_EQ(m_device.dialogs, std::vector<std::string>{"camera"});
    EXPECT_EQ(pendingRequests(), 3u);
    EXPECT_EQ(valueOf(*camera), "<pending>");

    m_device.answer(Status::Granted);
    EXPECT_EQ(valueOf(*camera), "granted");
    EXPECT_EQ(status("camera"), Status::Granted); // the cache went with the dialog
    EXPECT_EQ(m_device.dialogs, (std::vector<std::string>{"camera", "microphone"}));
    EXPECT_EQ(valueOf(*microphone), "<pending>");

    m_device.answer(Status::Blocked);
    EXPECT_EQ(valueOf(*microphone), "blocked");
    EXPECT_EQ(valueOf(*again), "granted"); // granted meanwhile: no second dialog
    EXPECT_EQ(m_device.dialogs.size(), 2u);
    EXPECT_EQ(pendingRequests(), 0u);
}

TEST_F(PermissionsTest, ACancelledRequestIsSkipped) {
    const auto camera = request("camera");
    const auto microphone = request("microphone");
    const auto location = request("location");
    ASSERT_TRUE(camera && microphone && location);
    EXPECT_TRUE(microphone->cancel());
    m_device.answer(Status::Denied);
    EXPECT_EQ(valueOf(*camera), "denied");
    EXPECT_EQ(m_device.dialogs, (std::vector<std::string>{"camera", "location"}));
    m_device.answer(Status::Limited);
    EXPECT_EQ(valueOf(*location), "limited");
}

TEST_F(PermissionsTest, RequestsWaitForTheForeground) {
    setForeground(false);
    const auto f = request("camera");
    ASSERT_TRUE(f);
    EXPECT_TRUE(m_device.dialogs.empty());
    EXPECT_EQ(pendingRequests(), 1u);
    setForeground(true);
    EXPECT_EQ(m_device.dialogs, std::vector<std::string>{"camera"});
    // The dialog itself sends the app to the background on Android; its result comes before the foreground.
    setForeground(false);
    const auto next = request("microphone");
    ASSERT_TRUE(next);
    m_device.answer(Status::Granted);
    EXPECT_EQ(valueOf(*f), "granted");
    EXPECT_EQ(m_device.dialogs.size(), 1u); // the next waits
    setForeground(true);
    EXPECT_EQ(m_device.dialogs, (std::vector<std::string>{"camera", "microphone"}));
}

TEST_F(PermissionsTest, ALostDialogSettlesInTheForeground) {
    const auto camera = request("camera");
    const auto microphone = request("microphone");
    ASSERT_TRUE(camera && microphone);
    setForeground(false);
    setForeground(true); // the dialog is still up: nothing settles
    EXPECT_EQ(valueOf(*camera), "<pending>");
    setForeground(false);
    m_device.lose(Status::Denied);
    EXPECT_EQ(valueOf(*camera), "<pending>");
    setForeground(true);
    EXPECT_EQ(valueOf(*camera), "denied");
    EXPECT_EQ(m_device.dialogs, (std::vector<std::string>{"camera", "microphone"})); // the queue moves on
    m_device.answer(Status::Granted);
    EXPECT_EQ(valueOf(*microphone), "granted");
    EXPECT_EQ(pendingRequests(), 0u);
}

TEST_F(PermissionsTest, ALostDialogDoesntHoldTheNextRequest) {
    const auto camera = request("camera");
    ASSERT_TRUE(camera);
    m_device.lose(Status::Prompt);
    const auto location = request("location");
    ASSERT_TRUE(location);
    EXPECT_EQ(valueOf(*camera), "prompt");
    EXPECT_EQ(m_device.dialogs, (std::vector<std::string>{"camera", "location"}));
    m_device.answer(Status::Limited);
    EXPECT_EQ(valueOf(*location), "limited");
}

TEST_F(PermissionsTest, ALateResultDoesntSettleTheNextRequest) {
    clearPosted();
    const auto camera = request("camera");
    const auto microphone = request("microphone");
    ASSERT_TRUE(camera && microphone);
    // The camera's dialog closes; its result is counted (the OS's thread) but not handled yet when the foreground
    // finds no dialog up: the camera settles from there, and the microphone's dialog shows.
    m_device.lose(Status::Granted);
    postDialogClosed();
    setForeground(true);
    EXPECT_EQ(valueOf(*camera), "granted");
    EXPECT_EQ(m_device.dialogs, (std::vector<std::string>{"camera", "microphone"}));
    EXPECT_EQ(runPosted(), 1u); // the camera's result, late: not the microphone's
    EXPECT_EQ(valueOf(*microphone), "<pending>");
    m_device.open.reset();
    m_device.statuses["microphone"] = Status::Denied;
    postDialogClosed();
    EXPECT_EQ(runPosted(), 1u);
    EXPECT_EQ(valueOf(*microphone), "denied");
    EXPECT_EQ(pendingRequests(), 0u);
}

TEST_F(PermissionsTest, InjectedStatusesOverrideTheDevice) {
    m_device.statuses["camera"] = Status::Granted;
    ASSERT_TRUE(inject("camera", Status::Prompt, Status::Denied));
    EXPECT_EQ(status("camera"), Status::Prompt);
    const auto f = request("camera");
    ASSERT_TRUE(f);
    EXPECT_EQ(valueOf(*f), "denied");
    EXPECT_EQ(status("camera"), Status::Denied);
    const auto g = request("camera"); // no answer for a request after the first: the status as it is
    ASSERT_TRUE(g);
    EXPECT_EQ(valueOf(*g), "denied");
    ASSERT_TRUE(inject("photos", Status::Blocked, Status::Granted));
    const auto h = request("photos");
    ASSERT_TRUE(h);
    EXPECT_EQ(valueOf(*h), "blocked"); // blocked stays blocked, as on a device
    EXPECT_TRUE(m_device.dialogs.empty());
    ASSERT_TRUE(inject("camera", std::nullopt));
    EXPECT_EQ(status("camera"), Status::Granted);
    EXPECT_EQ(inject("camra", Status::Granted).error(), unknownMessage("camra"));
    clearInjected();
    EXPECT_EQ(status("photos"), Status::Prompt);
}

TEST_F(PermissionsTest, OpenSettings) {
    EXPECT_EQ(openSettings("camera"), true);
    EXPECT_EQ(openSettings(std::nullopt), true);
    EXPECT_EQ(m_device.settingsOpened, (std::vector<std::optional<std::string>>{"camera", std::nullopt}));
}

TEST(PermissionsPlatform, ADesktopGrantsWhatNoSettingBlocks) {
    reset();
    for (const std::string_view n : {"photos", "contacts", "bluetooth", "internet", "notifications"})
        EXPECT_EQ(status(n), Status::Granted) << n;
    EXPECT_EQ(status("android.permission.READ_CALENDAR"), Status::Granted);
    // camera, microphone and location follow the machine's privacy settings: granted or blocked, never asked.
    for (const std::string_view n : {"camera", "microphone", "location"}) {
        const auto s = status(n);
        ASSERT_TRUE(s) << n;
        EXPECT_TRUE(*s == Status::Granted || *s == Status::Blocked) << n;
        const auto f = request(n);
        ASSERT_TRUE(f);
        EXPECT_EQ(valueOf(*f), statusName(*s)) << n;
    }
    EXPECT_EQ(pendingRequests(), 0u);
    reset();
}

// The Lua functions, in the harness.
namespace {

class LuaPermissionsTest : public ::testing::Test {
protected:
    void SetUp() override {
        luaui::clearErrors();
        reset();
        setDeclared(std::nullopt);
    }
    void TearDown() override {
        reset();
        setDeclared(std::nullopt);
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "") << condition;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(LuaPermissionsTest, StatusesAndInjection) {
    run("root = Column {}");
    check("permission('internet') == 'granted'");
    check("ui.permission('contacts') == 'granted'");
    run("native.injectPermission('camera', 'prompt', 'granted')");
    check("permission('camera') == 'prompt'");
    run("f = requestPermission('camera')");
    check("f.state == 'done' and f.value == 'granted'");
    check("permission('camera') == 'granted'");
    run("native.injectPermission('camera', 'limited')");
    check("permission('camera') == 'limited'");
    run("native.injectPermission('camera', nil)");
    check("permission('camera') ~= 'limited'");
    check("type(openAppSettings) == 'function'");
}

// native.injectOpenAppSettings: openAppSettings() records what it is asked for and opens nothing (the UI test runner
// turns it on for every test), until it is turned off or a new Lua state starts.
TEST_F(LuaPermissionsTest, OpenAppSettingsCanBeRecordedInstead) {
    FakeDevice device;
    setBackend(device.backend());
    run("root = Column {}");
    check("#native.openedAppSettings() == 0");
    run("native.injectOpenAppSettings(true)");
    check("openAppSettings('location') == true and openAppSettings() == true");
    check("(function() local o = native.openedAppSettings(); return #o == 2 and o[1] == 'location' and o[2] == false "
          "end)()");
    EXPECT_TRUE(device.settingsOpened.empty()); // nothing reached the backend
    EXPECT_NE(m_h.run("openAppSettings('camra')").find("unknown permission 'camra'"), std::string::npos);
    check("#native.openedAppSettings() == 2"); // a bad name records nothing
    // Bounded: the last maxOpenedSettings calls.
    run("for i = 1, 100 do openAppSettings('camera') end");
    check(std::format("#native.openedAppSettings() == {}", maxOpenedSettings));
    // Off: the backend again, and the record is empty.
    run("native.injectOpenAppSettings(false)");
    check("#native.openedAppSettings() == 0");
    run("openAppSettings('camera')");
    ASSERT_EQ(device.settingsOpened.size(), 1u);
    EXPECT_EQ(device.settingsOpened[0], "camera");
    // A new Lua state starts without it.
    run("native.injectOpenAppSettings(true)");
    ASSERT_EQ(m_h.reload("root = Column {}"), "");
    m_h.run("openAppSettings('microphone')");
    EXPECT_EQ(device.settingsOpened.size(), 2u);
    check("#native.openedAppSettings() == 0");
}

TEST_F(LuaPermissionsTest, ErrorsAreRaisedAtTheCallersLine) {
    run("root = Column {}");
    const std::string unknown = m_h.run("local a = 1\nlocal s = permission('camra')");
    EXPECT_NE(unknown.find(":2: unknown permission 'camra' (camera, microphone"), std::string::npos) << unknown;
    const std::string request = m_h.run("\n\nrequestPermission('microfone')");
    EXPECT_NE(request.find(":3: unknown permission 'microfone'"), std::string::npos) << request;
    const std::string settings = m_h.run("openAppSettings('x')");
    EXPECT_NE(settings.find(":1: unknown permission 'x'"), std::string::npos) << settings;
    const std::string type = m_h.run("permission(42)");
    EXPECT_NE(type.find(":1: permission: a permission name expected, got number"), std::string::npos) << type;
    declarePermissions({"camera"});
    const std::string undeclared = m_h.run("local s = permission('microphone')");
    EXPECT_NE(undeclared.find(":1: permission 'microphone' isn't declared: add it to imlui_add_app's PERMISSIONS"),
              std::string::npos)
        << undeclared;
    EXPECT_NE(m_h.run("native.injectPermission('camera', 'maybe')")
                  .find("injectPermission: a status expected (granted, prompt, denied, blocked or limited), got maybe"),
              std::string::npos);
    EXPECT_NE(m_h.run("native.injectPermission('camra', 'granted')").find("injectPermission: unknown permission"),
              std::string::npos);
}

TEST_F(LuaPermissionsTest, ARequestSettlesAfterTheDialogAndWaitsForTheForeground) {
    FakeDevice device;
    setBackend(device.backend());
    run(R"(seen = {}
           root = Column { Text { text = function() seen[#seen + 1] = permission('camera'); return '' end } })");
    m_h.renderFrame("root");
    check("seen[#seen] == 'prompt'");
    run("native.injectLifecycle('background')");
    m_h.advanceTime(0.0);
    run("f = requestPermission('camera'); g = requestPermission('microphone')");
    EXPECT_TRUE(device.dialogs.empty());
    run("native.injectLifecycle('foreground')");
    m_h.advanceTime(0.0);
    EXPECT_EQ(device.dialogs, std::vector<std::string>{"camera"});
    check("f.state == 'pending'");
    device.answer(Status::Granted);
    check("f.state == 'done' and f.value == 'granted'");
    m_h.renderFrame("root");
    check("seen[#seen] == 'granted'"); // the binding follows
    EXPECT_EQ(device.dialogs, (std::vector<std::string>{"camera", "microphone"}));
    device.answer(Status::Denied);
    check("g.value == 'denied'");
}

TEST_F(LuaPermissionsTest, ANewStateStartsWithoutInjections) {
    run("native.injectPermission('photos', 'blocked')");
    check("permission('photos') == 'blocked'");
    EXPECT_EQ(m_h.reload("root = Column {}"), "");
    check("permission('photos') == 'granted'");
}
