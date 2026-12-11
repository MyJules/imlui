// The notifications feature, alone (imlui_add_feature_tests: the core and this feature, no other): the service
// (imlui.features.notifications: the ids, replacing by id, cancelling, the payloads kept for this run and bounded, the
// taps posted from the platform's thread, the permission and the platform's availability, the identity the platform is
// initialized with) with a backend that records what it is asked, and the Lua functions
// (notify(), cancelNotification(), onNotification(), native.injectNotificationTap and native.shownNotifications) in the
// headless harness.
#include <gtest/gtest.h>

import std;

import imlui.features.notifications;
import imlui.app.permissions;
import imlui.lua.errors;
import imlui.features.notifications.platform;
import imlui.runtime.main_thread;
import imlui.runtime.permissions;
import imlui.test.headless_frame;
import imlui.test.temp_dir;

using namespace imlui;
using namespace imlui::notifications;
namespace pn = imlui::platform::notifications;

namespace {

/// A platform that records what it is asked, and taps as the OS would (from another thread).
struct FakePlatform {
    std::vector<AppIdentity> initialized;
    std::vector<pn::Notification> shownList;
    std::vector<std::string> cancelled;
    pn::TapHandler onTap;
    Availability available = Availability::Available;
    bool initializes = true;
    bool shows = true;
    int shutdowns = 0;

    Backend backend() {
        return Backend{
            .initialize =
                [this](const AppIdentity& app, pn::TapHandler tap) {
                    initialized.push_back(app);
                    onTap = std::move(tap);
                    return initializes;
                },
            .shutdown = [this] { ++shutdowns; },
            .availability = [this] { return available; },
            .show =
                [this](const pn::Notification& n) {
                    if (!shows) return false;
                    shownList.push_back(n);
                    return true;
                },
            .cancel = [this](std::string_view tag) { cancelled.emplace_back(tag); },
        };
    }
    /// The user taps `tag`: the platform calls the handler on a thread of its own; the main thread runs the post.
    void tap(const std::string& tag) {
        ASSERT_TRUE(onTap);
        std::thread{[this, tag] { onTap(tag); }}.join();
        runPosted();
    }
};

/// Every permission granted, without asking the OS.
permissions::Backend grantAll() {
    return permissions::Backend{
        .query = [](std::string_view) -> std::expected<permissions::Status, std::string> {
            return permissions::Status::Granted;
        },
        .request = [](std::string_view) { return false; },
        .openSettings = [](std::optional<std::string_view>) { return false; },
        .dialogPending = {},
    };
}

class NotificationsTest : public ::testing::Test {
protected:
    void SetUp() override {
        reset();
        permissions::reset();
        permissions::setDeclared(std::nullopt);
        permissions::setBackend(grantAll());
        setBackend(m_platform.backend());
    }
    void TearDown() override {
        reset();
        setIconPng({});
        permissions::reset();
        permissions::setDeclared(std::nullopt);
    }

    Options options(std::string title, std::optional<std::string> payload = std::nullopt,
                    std::optional<std::string> id = std::nullopt) {
        return Options{.title = std::move(title), .text = "text", .payload = std::move(payload), .id = std::move(id)};
    }
    std::optional<std::string> show(Options o) {
        auto r = notify(m_app, std::move(o));
        EXPECT_TRUE(r.has_value()) << r.error();
        return r ? *r : std::nullopt;
    }

    FakePlatform m_platform;
    AppIdentity m_app = identity("Example Org", "My App", "data");
};

/// The id notify() makes for the n-th notification without one: "imlui:<run>-<n>".
std::string newId(int n) { return newIdPrefix() + std::to_string(n); }

std::vector<std::string> ids(const std::vector<Shown>& list) {
    std::vector<std::string> out;
    for (const Shown& s : list)
        out.push_back(s.id);
    return out;
}

} // namespace

TEST(NotificationIdentity, AppIds) {
    EXPECT_EQ(appId("org", "app"), "org.app");
    EXPECT_EQ(appId("", "MyApp"), "MyApp");
    EXPECT_EQ(appId("Example Org", "My App!"), "Example_Org.My_App");
    EXPECT_EQ(appId("org", "Grüße"), "org.Gr_e");
    EXPECT_EQ(appId("", ""), "imlui.app");
    EXPECT_EQ(appId("...", "x-y_z"), "x-y_z");
    const AppIdentity app = identity("org", "My App", "dir");
    EXPECT_EQ(app.id, "org.My_App");
    EXPECT_EQ(app.displayName, "My App");
    EXPECT_EQ(app.dataDir, std::filesystem::path{"dir"});
}

// The ids notify() makes carry a token of this run: a new run's ids don't replace the notifications an earlier one left
// in the notification center, which the OS still knows by their tags.
TEST(NotificationIdentity, NewIdsCarryTheRunsToken) {
    const std::string& prefix = newIdPrefix();
    ASSERT_EQ(prefix.size(), std::string_view{"imlui:12345678-"}.size());
    EXPECT_TRUE(prefix.starts_with("imlui:"));
    EXPECT_TRUE(prefix.ends_with('-'));
    EXPECT_TRUE(std::ranges::all_of(prefix.substr(6, 8),
                                    [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }));
    EXPECT_EQ(&newIdPrefix(), &prefix); // the same for the whole run
}

TEST_F(NotificationsTest, ShowsUnderTheAppsIdentityOnce) {
    const auto first = show(options("Export finished", "export:42"));
    ASSERT_EQ(first, newId(1));
    ASSERT_EQ(m_platform.shownList.size(), 1u);
    EXPECT_EQ(m_platform.shownList[0].tag, newId(1));
    EXPECT_EQ(m_platform.shownList[0].title, "Export finished");
    EXPECT_EQ(m_platform.shownList[0].text, "text");
    EXPECT_EQ(show(options("Second")), newId(2));
    ASSERT_EQ(m_platform.initialized.size(), 1u); // initialized on the first notify, once
    EXPECT_EQ(m_platform.initialized[0].id, "Example_Org.My_App");
    EXPECT_EQ(m_platform.initialized[0].displayName, "My App");
    const std::vector<Shown> list = shown();
    ASSERT_EQ(ids(list), (std::vector<std::string>{newId(1), newId(2)}));
    EXPECT_EQ(list[0].payload, "export:42");
    EXPECT_EQ(list[1].payload, std::nullopt);
}

TEST_F(NotificationsTest, AnotherIdentityInitializesAgain) {
    show(options("a"));
    show(options("b"));
    m_app = identity("Example Org", "Other", "data");
    show(options("c"));
    setIconPng({std::byte{1}}); // the identity made before it is unchanged
    show(options("d"));
    ASSERT_EQ(m_platform.initialized.size(), 2u);
    EXPECT_EQ(m_platform.initialized[1].id, "Example_Org.Other");
    EXPECT_TRUE(m_platform.initialized[1].iconPng.empty());
    m_app = identity("Example Org", "Other", "data"); // with the icon now
    show(options("e"));
    ASSERT_EQ(m_platform.initialized.size(), 3u);
    EXPECT_EQ(m_platform.initialized[2].iconPng, std::vector<std::byte>{std::byte{1}});
    EXPECT_EQ(m_platform.shutdowns, 2);
    setIconPng({});
}

TEST_F(NotificationsTest, TheSameIdReplaces) {
    EXPECT_EQ(show(options("Exporting", "old", "export")), "export");
    EXPECT_EQ(show(options("Export finished", "new", "export")), "export");
    ASSERT_EQ(m_platform.shownList.size(), 2u);
    EXPECT_EQ(m_platform.shownList[1].tag, "export");
    const std::vector<Shown> list = shown();
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].title, "Export finished");
    EXPECT_EQ(list[0].payload, "new");
}

TEST_F(NotificationsTest, CancelRemovesItAndItsPayload) {
    const auto id = show(options("a", "p"));
    ASSERT_TRUE(id);
    cancel(*id);
    EXPECT_EQ(m_platform.cancelled, std::vector<std::string>{*id});
    EXPECT_TRUE(shown().empty());
    EXPECT_FALSE(tapped(*id)); // a tap on it now is ignored
    EXPECT_FALSE(hasTaps());
}

TEST_F(NotificationsTest, ATapFromThePlatformsThreadQueuesThePayload) {
    show(options("a", "export:42", "export"));
    show(options("b"));
    m_platform.tap("export");
    m_platform.tap(newId(1));
    m_platform.tap("nobody's"); // this run didn't show it
    ASSERT_TRUE(hasTaps());
    const auto taps = takeTaps();
    EXPECT_EQ(taps, (std::vector<std::optional<std::string>>{"export:42", std::nullopt}));
    EXPECT_FALSE(hasTaps());
    EXPECT_TRUE(shown().empty()); // a tapped notification is gone
    m_platform.tap("export");     // and a second tap on it is ignored
    EXPECT_FALSE(hasTaps());
}

TEST_F(NotificationsTest, NothingShowsWithoutThePermission) {
    for (const permissions::Status s :
         {permissions::Status::Denied, permissions::Status::Prompt, permissions::Status::Blocked}) {
        ASSERT_TRUE(permissions::inject("notifications", s).has_value());
        const auto r = notify(m_app, options("a"));
        ASSERT_TRUE(r.has_value());
        EXPECT_EQ(*r, std::nullopt);
    }
    EXPECT_TRUE(m_platform.shownList.empty());
    permissions::clearInjected();
    EXPECT_TRUE(show(options("a")));
}

TEST_F(NotificationsTest, AnUndeclaredPermissionIsAnError) {
    permissions::setDeclared(std::vector<std::string>{"camera"});
    const auto r = notify(m_app, options("a"));
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error(), "permission 'notifications' isn't declared: add it to imlui_add_app's PERMISSIONS");
    permissions::setDeclared(std::vector<std::string>{"camera", "notifications"});
    EXPECT_TRUE(show(options("a")));
}

TEST_F(NotificationsTest, NothingShowsWhereThePlatformCant) {
    m_platform.available = Availability::Blocked;
    EXPECT_EQ(show(options("a")), std::nullopt);
    m_platform.available = Availability::Unavailable;
    EXPECT_EQ(show(options("a")), std::nullopt);
    m_platform.available = Availability::Available;
    m_platform.shows = false; // the OS refuses it
    EXPECT_EQ(show(options("a")), std::nullopt);
    EXPECT_TRUE(shown().empty());
    m_platform.shows = true;
    EXPECT_TRUE(show(options("a")));
}

TEST_F(NotificationsTest, APlatformThatDoesntInitializeShowsNothing) {
    m_platform.initializes = false;
    EXPECT_EQ(show(options("a")), std::nullopt);
    EXPECT_EQ(show(options("b")), std::nullopt);
    EXPECT_EQ(m_platform.initialized.size(), 1u); // not tried again for the same identity
    EXPECT_TRUE(m_platform.shownList.empty());
}

TEST_F(NotificationsTest, ThePayloadsAndTapsAreBounded) {
    for (std::size_t i = 0; i < maxShown + 10; ++i)
        show(options("n", std::format("p{}", i)));
    const std::vector<Shown> list = shown();
    ASSERT_EQ(list.size(), maxShown);
    EXPECT_EQ(list.front().id, newId(11)); // the oldest ten forgotten
    EXPECT_FALSE(tapped(newId(1)));
    for (std::size_t i = 11; i <= maxShown + 10; ++i)
        EXPECT_TRUE(tapped(newId(static_cast<int>(i))));
    const auto taps = takeTaps();
    ASSERT_EQ(taps.size(), maxTaps);
    EXPECT_EQ(taps.back(), std::format("p{}", maxShown + 9));
    EXPECT_TRUE(shown().empty());
}

TEST_F(NotificationsTest, TheInjectedPlatformStandsInFront) {
    setInjected(true);
    EXPECT_EQ(show(options("a", "p")), newId(1));
    EXPECT_TRUE(m_platform.shownList.empty());
    EXPECT_EQ(ids(shown()), std::vector<std::string>{newId(1)});
    clearInjected(); // what the injected one showed is forgotten
    EXPECT_TRUE(shown().empty());
    EXPECT_TRUE(show(options("b")));
    EXPECT_EQ(m_platform.shownList.size(), 1u);
}

// The Lua functions, in the harness.
namespace {

class LuaNotificationsTest : public NotificationsTest {
protected:
    void SetUp() override {
        luaui::clearErrors();
        NotificationsTest::SetUp();
    }
    void TearDown() override {
        NotificationsTest::TearDown();
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "") << condition;
    }

    test::TempDir m_dir;
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true, .storageDir = m_dir.path()}};
};

} // namespace

TEST_F(LuaNotificationsTest, HandlersGetThePayloadOfATap) {
    run(R"(ui.app { org = "Example", app = "Notify Test" }
           seen = {}
           stopA = onNotification(function(p) seen[#seen + 1] = "a:" .. tostring(p) end)
           ui.onNotification(function(p) seen[#seen + 1] = "b:" .. tostring(p) end)
           onNotification(function() error("handler exploded") end)
           root = Column {})");
    m_h.renderFrame("root");
    run(R"(id = notify { title = "Export finished", text = "report.pdf is ready", payload = "export:42", id = "export" })");
    check("id == 'export'");
    ASSERT_EQ(m_platform.initialized.size(), 1u);
    EXPECT_EQ(m_platform.initialized[0].id, "Example.Notify_Test");
    EXPECT_EQ(m_platform.initialized[0].displayName, "Notify Test");
    EXPECT_EQ(m_platform.initialized[0].dataDir, m_dir.path());
    check("#native.shownNotifications() == 1 and native.shownNotifications()[1].payload == 'export:42'");
    check("native.shownNotifications()[1].text == 'report.pdf is ready'");
    m_platform.tap("export");
    check("#seen == 0"); // at the next frame
    m_h.renderFrame("root");
    check("table.concat(seen, ',') == 'a:export:42,b:export:42'");
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_TRUE(luaui::errors().front().contains("handler exploded"));
    luaui::clearErrors();

    run("stopA(); id2 = ui.notify { title = 'No payload' }");
    check(std::format("id2 == '{}'", newId(1)));
    check("native.injectNotificationTap(id2) == true");
    check("native.injectNotificationTap('unknown') == false");
    m_h.renderFrame("root");
    check("table.concat(seen, ',') == 'a:export:42,b:export:42,b:nil'");
    luaui::clearErrors();

    run("id3 = notify { title = 'x' }; cancelNotification(id3)");
    EXPECT_EQ(m_platform.cancelled, std::vector<std::string>{newId(2)});
    check("#native.shownNotifications() == 0");
}

TEST_F(LuaNotificationsTest, AScopedHandlerGoesWithItsScope) {
    run(R"(ui.app { app = "NotifyTest" }
           seen = {}
           Listener = component(function()
               onNotification(function(p) seen[#seen + 1] = p end)
               return Column {}
           end)
           inst = Listener {}
           root = Column {})");
    m_h.renderFrame("root");
    run("id = notify { title = 'a', payload = 'one' }");
    run("native.injectNotificationTap(id)");
    m_h.renderFrame("root");
    check("table.concat(seen, ',') == 'one'");
    run("inst = nil; collectgarbage(); collectgarbage()");
    m_h.renderFrame("root"); // the ids no longer pin the instance's elements
    run("collectgarbage(); collectgarbage()");
    run("id = notify { title = 'b', payload = 'two' }; native.injectNotificationTap(id)");
    m_h.renderFrame("root");
    check("table.concat(seen, ',') == 'one'");
}

TEST_F(LuaNotificationsTest, NilWhenItCantShow) {
    run("ui.app { app = 'NotifyTest' }; root = Column {}");
    run("native.injectPermission('notifications', 'denied')");
    check("notify { title = 'a' } == nil");
    run("native.injectPermission('notifications', nil)");
    m_platform.available = Availability::Blocked;
    check("notify { title = 'a' } == nil");
    EXPECT_TRUE(m_platform.shownList.empty());
}

TEST_F(LuaNotificationsTest, TheInjectedPlatformShowsNothingAndGoesWithTheState) {
    run("ui.app { app = 'NotifyTest' }; root = Column {}");
    run("native.injectNotifications(true); id = notify { title = 'a', payload = 'p' }");
    check(std::format("id == '{}' and native.shownNotifications()[1].title == 'a'", newId(1)));
    EXPECT_TRUE(m_platform.shownList.empty());
    EXPECT_EQ(m_h.reload("ui.app { app = 'NotifyTest' }; root = Column {}"), "");
    check("#native.shownNotifications() == 0");
    run("notify { title = 'b' }");
    EXPECT_EQ(m_platform.shownList.size(), 1u);
}

TEST_F(LuaNotificationsTest, ErrorsAreRaisedAtTheCallersLine) {
    run("root = Column {}");
    const auto expectError = [&](std::string_view code, std::string_view message) {
        const std::string e = m_h.run(code);
        EXPECT_TRUE(e.contains(message)) << code << "\n" << e;
    };
    expectError("local id = notify { title = 'a' }",
                ":1: notify: the app has no name yet: name it first, with ui.app { app = \"MyApp\" }");
    run("ui.app { app = 'NotifyTest' }");
    expectError("local a = 1\nnotify()", ":2: notify: a table expected ({ title = ..., text = ... }), got nil");
    expectError("notify { text = 'x' }", ":1: notify: `title` must be a string, got nil");
    expectError("notify { title = 42 }", ":1: notify: `title` must be a string, got number");
    expectError("notify { title = '' }", ":1: notify: `title` must not be empty");
    expectError("notify { title = 'a', payload = {} }", ":1: notify: `payload` must be a string, got table");
    expectError("notify { title = 'a', id = 7 }", ":1: notify: `id` must be a string, got number");
    expectError("notify { title = 'a', body = 'b' }", ":1: notify: unknown field 'body' (title, text, payload, id)");
    expectError("cancelNotification(3)", ":1: cancelNotification: an id (a string) expected, got number");
    expectError("onNotification('x')", ":1: onNotification: a function expected, got string");
    permissions::setDeclared(std::vector<std::string>{"camera"});
    expectError("\nnotify { title = 'a' }",
                ":2: notify: permission 'notifications' isn't declared: add it to imlui_add_app's PERMISSIONS");
    EXPECT_TRUE(m_platform.shownList.empty());
}

#if defined(_WIN32)
// The platform's own side on Windows. The icon can't be written (the folder's path leads through a file) and the path's
// characters are in no one ANSI code page: the warning about it must not throw out of initialize() (path::string()
// does). Registers a test AppUserModelID for the moment, and shows nothing.
TEST(WindowsNotifications, AFolderNameOutsideTheAnsiCodePageIsOnlyAWarning) {
    test::TempDir dir;
    const std::filesystem::path file = dir.path() / u8"\u65E5\u672C \u0416 \u00E9 \u03B1";
    std::ofstream{file} << "a file, no folder";
    const pn::AppIdentity app{.id = "imlui.test.notifications",
                              .displayName = "imlui test",
                              .iconPng = {std::byte{1}},
                              .dataDir = file / "app"};
    EXPECT_NO_THROW(pn::initialize(app, {})); // true, or false on a system without toasts
    EXPECT_NO_THROW(pn::shutdown());
    std::system(R"(reg delete "HKCU\Software\Classes\AppUserModelId\imlui.test.notifications" /f >nul 2>nul)");
}
#endif

#if defined(__linux__) && !defined(__ANDROID__)
// The platform's own side on Linux, with the notification server of linux_notifications_run.py on a session bus of its
// own, which checks what arrives (the ctest linux_notifications). libdbus ends the process over a string that isn't
// UTF-8.
TEST(LinuxNotifications, TextThatIsntUtf8IsRepaired) {
    if (!std::getenv("IMLUI_TEST_NOTIFICATION_SERVER")) GTEST_SKIP() << "run by linux_notifications_run.py";
    const pn::AppIdentity app{
        .id = "imlui.test.notifications", .displayName = "imlui \xFF test", .iconPng = {}, .dataDir = {}};
    ASSERT_TRUE(pn::initialize(app, {}));
    EXPECT_TRUE(pn::show({.tag = "a", .title = "caf\xE9", .text = "\xC3\xA9 and \xF0\x9F"}));
    pn::shutdown();
}

// The text is plain: a server that reads markup gets it escaped, one that doesn't as it is.
TEST(LinuxNotifications, MarkupInTheTextIsShownAsItIs) {
    if (!std::getenv("IMLUI_TEST_NOTIFICATION_SERVER")) GTEST_SKIP() << "run by linux_notifications_run.py";
    ASSERT_TRUE(
        pn::initialize({.id = "imlui.test.notifications", .displayName = "", .iconPng = {}, .dataDir = {}}, {}));
    EXPECT_TRUE(pn::show({.tag = "a", .title = "<b>", .text = "a < b && <b>c</b>"}));
    pn::shutdown();
}

// The D-Bus calls run on a thread of their own: the server answers a notification titled "slow" after 2 s, and neither
// initialize() nor show() waits for it, nor shutdown() for the answer.
TEST(LinuxNotifications, ShowDoesntWaitForTheServer) {
    if (!std::getenv("IMLUI_TEST_NOTIFICATION_SERVER")) GTEST_SKIP() << "run by linux_notifications_run.py";
    const auto start = std::chrono::steady_clock::now();
    ASSERT_TRUE(
        pn::initialize({.id = "imlui.test.notifications", .displayName = "", .iconPng = {}, .dataDir = {}}, {}));
    EXPECT_TRUE(pn::show({.tag = "s", .title = "slow", .text = ""}));
    pn::shutdown();
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::milliseconds{1500});
}

// A connection that drops (the bus daemon restarts, the server goes) is Unavailable, then connected again.
TEST(LinuxNotifications, ConnectsAgainAfterTheConnectionDrops) {
    if (!std::getenv("IMLUI_TEST_NOTIFICATION_SERVER")) GTEST_SKIP() << "run by linux_notifications_run.py";
    const auto waitFor = [](pn::Availability wanted) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while (pn::availability() != wanted && std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for(std::chrono::milliseconds{10});
        return pn::availability() == wanted;
    };
    ASSERT_TRUE(
        pn::initialize({.id = "imlui.test.notifications", .displayName = "", .iconPng = {}, .dataDir = {}}, {}));
    EXPECT_TRUE(pn::show({.tag = "b", .title = "before", .text = ""}));
    pn::dropConnection();
    EXPECT_TRUE(waitFor(pn::Availability::Unavailable));
    EXPECT_FALSE(pn::show({.tag = "x", .title = "while down", .text = ""}));
    EXPECT_TRUE(waitFor(pn::Availability::Available)); // the first retry comes after 1 s
    EXPECT_TRUE(pn::show({.tag = "a", .title = "after", .text = ""}));
    pn::shutdown();
}
#endif
