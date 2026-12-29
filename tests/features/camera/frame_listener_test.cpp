// Tests for FrameListener (imlui.features.camera.frame_listener) as an app has it: an object of the app's whose property
// a script gives to a Camera, with made-up cameras (imlui.testing.fake_camera) behind the real threads. What it gets and
// when, how often, what a slow one misses, what it is told, and every way it can go: with the element, the camera, the
// script, from another thread and out of its own call.
#include <gtest/gtest.h>

import std;

import imlui.app.permissions;
import imlui.features.camera.backend;
import imlui.features.camera.cameras;
import imlui.features.camera.driver_backend;
import imlui.features.camera.frame_listener;
import imlui.features.camera.frame_receiver;
import imlui.features.camera.raw_picture;
import imlui.features.video.frame;
import imlui.features.video.picture;
import imlui.features.video.picture_draw;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.runtime.permissions;
import imlui.testing.fake_camera;
import imlui.testing.headless_frame;
import imlui.types.live;
import imlui.types.script_object;
import imlui.types.type_builder;

using namespace imlui;
using namespace imlui::camera;
using imlui::testing::cornerLuma;
using imlui::testing::FakeCamera;
using imlui::testing::FakeCameras;
using imlui::testing::leftLuma;
using imlui::testing::rightLuma;

namespace {

using Millis = std::chrono::milliseconds;

FakeCamera watched(std::string id) {
    return {.device = {.id = std::move(id),
                       .name = "Fake",
                       .formats = {{.width = 16, .height = 12, .frameRate = 30}}}};
}

/// What a listener was given and told. Under the mutex.
struct Notes {
    struct Got {
        int width = 0;
        int height = 0;
        std::array<int, 4> corners{}; ///< the grey at the top left, top right, bottom left and bottom right
        std::array<int, 4> last{};    ///< the last pixel's colors; 0 without
        std::chrono::steady_clock::time_point time{};
        std::chrono::steady_clock::time_point calledAt{};
        bool shownMirrored = false;
        std::thread::id thread{};
    };
    std::vector<Got> got{};
    std::string told{}; ///< "+16x12 " for started, "- " for stopped, "." for the first picture after one
    int inside = 0;     ///< calls that go on
    int most = 0;       ///< the most there were at once
};

/// The app's object: `listener` for a Camera, and a result that reaches Lua.
class Watcher final : public ScriptObject {
public:
    static void declare(TypeBuilder<Watcher>& type) {
        type.property("listener", &Watcher::listener).property("mean", &Watcher::mean);
    }

    explicit Watcher(FrameListener::Options options = {.perSecond = everyFrame},
                     std::function<void(const CameraFrame&)> also = {})
        : m_also{std::move(also)}, m_listener{std::in_place, with(std::move(options))} {}

    [[nodiscard]] const FrameListener& listener() const { return *m_listener; }
    [[nodiscard]] double mean() const { return m_mean.get(); }
    void stop() { m_listener.reset(); }

    template <class F>
    auto notes(F&& f) {
        const std::scoped_lock lock{m_mutex};
        return f(m_notes);
    }
    [[nodiscard]] std::size_t count() {
        return notes([](const Notes& n) { return n.got.size(); });
    }
    [[nodiscard]] std::string told() {
        return notes([](const Notes& n) { return n.told; });
    }
    [[nodiscard]] Notes::Got last() {
        return notes([](const Notes& n) { return n.got.empty() ? Notes::Got{} : n.got.back(); });
    }

private:
    FrameListener::Options with(FrameListener::Options options) {
        options.frame = [this](const CameraFrame& frame) { note(frame); };
        options.started = [this](int width, int height) {
            notes([&](Notes& n) { n.told += std::format("+{}x{} ", width, height); });
        };
        options.stopped = [this] { notes([](Notes& n) { n.told += "- "; }); };
        return options;
    }
    void note(const CameraFrame& frame) {
        const auto width = static_cast<std::size_t>(frame.width);
        Notes::Got got{.width = frame.width,
                       .height = frame.height,
                       .corners = {frame.grey.front(), frame.grey[width - 1], frame.grey[frame.grey.size() - width],
                                   frame.grey.back()},
                       .time = frame.time,
                       .calledAt = std::chrono::steady_clock::now(),
                       .shownMirrored = frame.shownMirrored,
                       .thread = std::this_thread::get_id()};
        EXPECT_EQ(frame.grey.size(), width * static_cast<std::size_t>(frame.height));
        if (!frame.rgba.empty()) {
            EXPECT_EQ(frame.rgba.size(), frame.grey.size() * 4);
            std::ranges::copy(frame.rgba.last(4), got.last.begin());
        }
        notes([&](Notes& n) {
            if (n.told.empty() || n.told.back() == ' ') n.told += '.';
            n.got.push_back(got);
            n.most = std::max(n.most, ++n.inside);
        });
        const double sum = std::accumulate(frame.grey.begin(), frame.grey.end(), 0.0);
        m_mean.set(sum / static_cast<double>(frame.grey.size()));
        if (m_also) m_also(frame);
        notes([](Notes& n) { --n.inside; });
    }

    std::function<void(const CameraFrame&)> m_also;
    std::mutex m_mutex;
    Notes m_notes;
    Live<double> m_mean{*this, "mean"};
    std::optional<FrameListener> m_listener; ///< the last: gone first
};

/// A stream whose pictures aren't in memory, as a browser's: it asks each tap itself.
struct AskingCamera {
    std::vector<std::shared_ptr<PictureTap>> taps{};
};
class AskingBackend final : public Backend {
public:
    explicit AskingBackend(AskingCamera& camera) : m_camera{camera} {}
    void watch(std::function<void(std::vector<Device>)> found) override { found({{.id = "own", .name = "Own"}}); }
    std::unique_ptr<Stream> open(const Device&, const Wish&) override {
        class Asking final : public Stream {
        public:
            explicit Asking(AskingCamera& camera) : m_camera{camera} {}
            ~Asking() override { m_camera.taps.clear(); }
            [[nodiscard]] State state() const override {
                return {.status = Status::Running, .width = 16, .height = 12};
            }
            video::MovingPicture present(int) override { return {}; }
            [[nodiscard]] std::expected<video::ShownPicture, std::string> capture() const override {
                return std::unexpected{std::string{"none"}};
            }
            void listen(std::shared_ptr<PictureTap> tap) override { m_camera.taps.push_back(std::move(tap)); }

        private:
            AskingCamera& m_camera;
        };
        return std::make_unique<Asking>(m_camera);
    }
    void shutdown() override {}

private:
    AskingCamera& m_camera;
};

class FrameListenerTest : public ::testing::Test {
protected:
    void SetUp() override {
        permissions::reset();
        luaui::clearErrors();
        setBackend(FakeCameras::backend(fake));
    }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
        run("root = Column {}; c = nil; d = nil; collectgarbage(); collectgarbage()");
        frames(3);
        setBackend({});
        EXPECT_EQ(cameraThreads(), 0u);
        setForeground(true);
        permissions::reset();
        runPosted();
        clearFrameRequests();
    }
    /// Registers `watcher` as `name` before the first script.
    void add(const std::string& name, const std::shared_ptr<Watcher>& watcher) {
        m_h.types().registerSingleton(name, watcher);
    }
    /// The first script, with a permission that is there.
    void begin(std::string_view code) {
        run("root = Column {}");
        ASSERT_TRUE(permissions::inject("camera", permissions::Status::Granted));
        run(code);
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    bool holds(std::string_view condition) { return m_h.run(std::format("assert({})", condition)).empty(); }
    void frame() {
        std::this_thread::sleep_for(std::chrono::microseconds{300});
        runPosted();
        m_h.renderFrame("root");
    }
    void frames(int n) {
        for (int i = 0; i < n; ++i)
            frame();
    }
    ::testing::AssertionResult until(const std::function<bool()>& condition, std::string_view what) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds{20};
        while (std::chrono::steady_clock::now() < end) {
            if (condition()) return ::testing::AssertionSuccess();
            frame();
        }
        if (condition()) return ::testing::AssertionSuccess(); // a frame may have taken all the time
        return ::testing::AssertionFailure() << "never: " << what;
    }
    ::testing::AssertionResult until(std::string_view condition) {
        return until([&] { return holds(condition); }, condition);
    }
    ::testing::AssertionResult untilCount(Watcher& watcher, std::size_t count) {
        return until([&] { return watcher.count() >= count; }, std::format("{} pictures", count));
    }
    ::testing::AssertionResult untilTold(Watcher& watcher, std::string_view told) {
        ::testing::AssertionResult reached = until([&] { return watcher.told() == told; }, told);
        if (!reached) reached << ", but " << watcher.told();
        return reached;
    }
    int pictures() {
        return fake->with("a", [](const FakeCamera& f) { return f.pictures; });
    }

    std::shared_ptr<FakeCameras> fake = std::make_shared<FakeCameras>();
    imlui::testing::HeadlessFrame m_h{
        imlui::testing::HeadlessFrame::Options{.width = 400, .height = 300, .builtins = true, .checkProps = true}};
};

} // namespace

TEST_F(FrameListenerTest, TheAppsCodeGetsThePicturesAndItsResultReachesLua) {
    fake->plug(watched("a"));
    const auto app = std::make_shared<Watcher>();
    add("app", app);
    begin("c = Camera { frameListener = app.listener }; root = Column { c, Text { text = function() shown = app.mean; "
          "return tostring(app.mean) end } }");
    ASSERT_TRUE(until(std::format("shown == {}", (leftLuma + rightLuma) / 2.0)));
    const Notes::Got got = app->last();
    EXPECT_EQ(std::pair(got.width, got.height), std::pair(16, 12));
    // As the camera saw it, though the picture is shown mirrored.
    EXPECT_EQ(got.corners, (std::array<int, 4>{leftLuma, rightLuma, leftLuma, rightLuma}));
    EXPECT_TRUE(got.shownMirrored);
    EXPECT_EQ(got.last, (std::array<int, 4>{})); // nobody asked for colors
    EXPECT_NE(got.thread, std::this_thread::get_id());
    EXPECT_NE(got.thread, fake->with("a", [](const FakeCamera& f) { return f.openedOn; }));
    EXPECT_LE(got.time, got.calledAt);
    EXPECT_LT(got.calledAt - got.time, std::chrono::seconds{10});
    EXPECT_EQ(app->told(), "+16x12 .");
    run("c.mirrored = false");
    ASSERT_TRUE(until([&] { return !app->last().shownMirrored; }, "not mirrored"));
    app->notes([&](const Notes& n) {
        EXPECT_EQ(n.most, 1); // one call after the other, all on one thread
        EXPECT_TRUE(std::ranges::all_of(n.got, [&](const Notes::Got& g) { return g.thread == got.thread; }));
        EXPECT_TRUE(std::ranges::is_sorted(n.got, {}, &Notes::Got::time));
    });
}

TEST_F(FrameListenerTest, UprightHoweverThePhoneIsHeldInColorAndSmall) {
    FakeCamera camera = watched("a");
    camera.device.formats = {{.width = 32, .height = 24, .frameRate = 30}};
    camera.marked = true; // its top left quarter
    fake->plug(std::move(camera));
    const auto app =
        std::make_shared<Watcher>(FrameListener::Options{.perSecond = everyFrame, .longestSide = 20, .color = true});
    add("app", app);
    begin("c = Camera { frameListener = app.listener }; root = Column { c }");
    const std::array<std::pair<video::Rotation, std::array<int, 4>>, 4> turns{{
        {video::Rotation::None, {cornerLuma, rightLuma, leftLuma, rightLuma}},
        {video::Rotation::Clockwise90, {leftLuma, cornerLuma, rightLuma, rightLuma}},
        {video::Rotation::Clockwise180, {rightLuma, leftLuma, rightLuma, cornerLuma}},
        {video::Rotation::Clockwise270, {rightLuma, rightLuma, cornerLuma, leftLuma}},
    }};
    for (const auto& [rotation, corners] : turns) {
        SCOPED_TRACE(std::to_underlying(rotation));
        fake->with("a", [&](FakeCamera& f) { f.rotation = rotation; });
        ASSERT_TRUE(until([&] { return app->last().corners == corners; }, "that turn"));
        const bool sideways = rotation == video::Rotation::Clockwise90 || rotation == video::Rotation::Clockwise270;
        EXPECT_EQ(std::pair(app->last().width, app->last().height), sideways ? std::pair(12, 16) : std::pair(16, 12));
        const int last = corners[3];
        for (std::size_t c = 0; c < 3; ++c)
            EXPECT_NEAR(app->last().last[c], last, 2);
        EXPECT_EQ(app->last().last[3], 255);
    }
    // Told of each size, not of a turn that keeps it.
    EXPECT_EQ(app->told(), "+16x12 .+12x16 .+16x12 .+12x16 .");
}

TEST_F(FrameListenerTest, NoMoreASecondThanAskedFor) {
    FakeCamera camera = watched("a");
    camera.device.formats = {{.width = 16, .height = 12, .frameRate = 100}};
    camera.paced = true;
    fake->plug(std::move(camera));
    const auto app = std::make_shared<Watcher>(FrameListener::Options{.perSecond = 20});
    add("app", app);
    begin("c = Camera { frameListener = app.listener }; root = Column { c }");
    ASSERT_TRUE(untilCount(*app, 12));
    app->notes([](const Notes& n) {
        const std::chrono::duration<double> took = n.got[11].time - n.got[0].time;
        EXPECT_GE(took.count(), 11 / 20.0 - 0.06); // the first may have come late for its turn
    });
}

TEST_F(FrameListenerTest, ASlowOneMissesPicturesAndHoldsNobodyUp) {
    fake->plug(watched("a")); // a picture a millisecond
    std::atomic<bool> held = true;
    const auto app = std::make_shared<Watcher>(FrameListener::Options{.perSecond = everyFrame},
                                               [&](const CameraFrame& frame) {
                                                   const std::vector before(frame.grey.begin(), frame.grey.end());
                                                   while (held)
                                                       std::this_thread::sleep_for(Millis{1});
                                                   // Its memory is its own for as long as the call takes.
                                                   EXPECT_TRUE(std::ranges::equal(before, frame.grey));
                                               });
    add("app", app);
    begin("c = Camera { frameListener = app.listener }; root = Column { c }");
    ASSERT_TRUE(untilCount(*app, 1));
    const int before = pictures();
    ASSERT_TRUE(until([&] { return pictures() > before + 50; }, "the camera goes on"));
    EXPECT_TRUE(holds("c.status == 'running'"));
    EXPECT_EQ(app->count(), 1u);
    const auto letGo = std::chrono::steady_clock::now();
    held = false;
    ASSERT_TRUE(untilCount(*app, 2));
    app->notes([&](const Notes& n) {
        // The newest of the 50, not the second.
        EXPECT_GT(n.got[1].time - n.got[0].time, Millis{20});
        EXPECT_LT(letGo - n.got[1].time, n.got[1].time - n.got[0].time);
    });
    app->stop(); // the registry keeps it longer than `held` is there
}

TEST_F(FrameListenerTest, ToldAsTheCameraComesAndGoes) {
    FakeCamera camera = watched("a");
    camera.device.formats.push_back({.width = 32, .height = 24, .frameRate = 30});
    fake->plug(std::move(camera));
    const auto app = std::make_shared<Watcher>();
    add("app", app);
    begin("c = Camera { active = false, frameListener = app.listener, "
          "resolution = { width = 16, height = 12 } }; root = Column { c }");
    frames(20);
    EXPECT_EQ(fake->on("a"), 0); // a listener turns no camera on
    EXPECT_EQ(app->told(), "");
    run("c.active = true");
    ASSERT_TRUE(untilTold(*app, "+16x12 ."));
    fake->with("a", [](FakeCamera& f) { f.becomes = Format{.width = 20, .height = 12, .frameRate = 30}; });
    ASSERT_TRUE(untilTold(*app, "+16x12 .+20x12 ."));
    fake->with("a", [](FakeCamera& f) { f.becomes.reset(); });
    ASSERT_TRUE(untilTold(*app, "+16x12 .+20x12 .+16x12 ."));
    run("c.resolution = { width = 32, height = 24 }"); // turned off and on for it
    ASSERT_TRUE(untilTold(*app, "+16x12 .+20x12 .+16x12 .- +32x24 ."));
    run("c.visible = false"); // nor does it keep one on
    ASSERT_TRUE(until([&] { return fake->on("a") == 0; }, "off"));
    ASSERT_TRUE(untilTold(*app, "+16x12 .+20x12 .+16x12 .- +32x24 .- "));
    const std::size_t count = app->count();
    frames(20);
    EXPECT_EQ(app->count(), count);
    run("c.visible = true");
    ASSERT_TRUE(untilTold(*app, "+16x12 .+20x12 .+16x12 .- +32x24 .- +32x24 ."));
    fake->unplug("a");
    ASSERT_TRUE(untilTold(*app, "+16x12 .+20x12 .+16x12 .- +32x24 .- +32x24 .- "));
}

TEST_F(FrameListenerTest, InTheBackgroundItIsToldAtOnce) {
    fake->plug(watched("a"));
    const auto app = std::make_shared<Watcher>();
    add("app", app);
    begin("c = Camera { frameListener = app.listener }; root = Column { c }");
    ASSERT_TRUE(untilCount(*app, 1));
    setForeground(false); // no frame comes to tell the element
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds{10};
    while (app->told() != "+16x12 .- " && std::chrono::steady_clock::now() < end)
        std::this_thread::sleep_for(Millis{1});
    EXPECT_EQ(app->told(), "+16x12 .- ");
    setForeground(true);
    ASSERT_TRUE(untilTold(*app, "+16x12 .- +16x12 ."));
}

TEST_F(FrameListenerTest, TakenAwayGivenToAnotherAndWithTheElementGone) {
    fake->plug(watched("a"));
    const auto app = std::make_shared<Watcher>();
    const auto other = std::make_shared<Watcher>();
    add("app", app);
    add("other", other);
    begin("on = state { listener = false }; "
          "c = Camera { frameListener = function() return on.listener or nil end }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    run("on.listener = app.listener");
    ASSERT_TRUE(untilCount(*app, 3));
    run("on.listener = other.listener");
    ASSERT_TRUE(untilTold(*app, "+16x12 .- "));
    ASSERT_TRUE(untilCount(*other, 3));
    run("on.listener = false");
    ASSERT_TRUE(untilTold(*other, "+16x12 .- "));
    EXPECT_TRUE(holds("c.status == 'running'")); // the camera stays on through all of it
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.opened; }), 1);
    run("on.listener = app.listener");
    ASSERT_TRUE(untilTold(*app, "+16x12 .- +16x12 ."));
    run("root = Column {}; c = nil; collectgarbage(); collectgarbage()");
    ASSERT_TRUE(untilTold(*app, "+16x12 .- +16x12 .- "));
}

TEST_F(FrameListenerTest, OneCameraAtATimeTheNextWhenTheFirstLetsGo) {
    fake->plug(watched("a"));
    FakeCamera second = watched("b");
    second.device.formats = {{.width = 24, .height = 12, .frameRate = 30}};
    fake->plug(std::move(second));
    const auto app = std::make_shared<Watcher>();
    add("app", app);
    begin("c = Camera { 'a', frameListener = app.listener }; root = Column { c }");
    ASSERT_TRUE(untilCount(*app, 1));
    run("d = Camera { 'b', frameListener = app.listener }; root = Column { c, d }");
    ASSERT_TRUE(until("d.status == 'running'"));
    frames(20);
    EXPECT_EQ(app->told(), "+16x12 .");
    run("c.active = false");
    ASSERT_TRUE(untilTold(*app, "+16x12 .- +24x12 ."));
}

TEST_F(FrameListenerTest, TwoListenToOneCameraEachAtItsOwnSizeAndRate) {
    fake->plug(watched("a"));
    const auto app = std::make_shared<Watcher>();
    const auto small = std::make_shared<Watcher>(FrameListener::Options{.perSecond = 4, .longestSide = 8});
    add("app", app);
    add("small", small);
    begin("c = Camera { frameListener = app.listener, height = 60 }; "
          "d = Camera { frameListener = small.listener, height = 60 }; root = Column { c, d }");
    ASSERT_TRUE(untilCount(*small, 3));
    EXPECT_EQ(small->told(), "+8x6 .");
    EXPECT_EQ(app->told(), "+16x12 .");
    EXPECT_GT(app->count(), small->count());
    EXPECT_NE(app->last().thread, small->last().thread);
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.opened; }), 1);
}

TEST_F(FrameListenerTest, SurvivesAReloadOfTheScript) {
    fake->plug(watched("a"));
    const auto app = std::make_shared<Watcher>();
    add("app", app);
    begin("c = Camera { frameListener = app.listener }; root = Column { c }");
    ASSERT_TRUE(untilCount(*app, 1));
    for (int i = 0; i < 3; ++i) {
        ASSERT_EQ(m_h.reload("c = Camera { frameListener = app.listener }; root = Column { c, "
                             "Text { text = function() shown = app.mean; return '' end } }"),
                  "");
        ASSERT_TRUE(permissions::inject("camera", permissions::Status::Granted));
        const std::size_t before = app->count();
        ASSERT_TRUE(untilCount(*app, before + 3));
        ASSERT_TRUE(until("shown == 120"));
    }
    EXPECT_EQ(app->told(), "+16x12 .- +16x12 .- +16x12 .- +16x12 .");
    EXPECT_NE(m_h.reload("error('broken')"), ""); // the old script goes on
    ASSERT_TRUE(permissions::inject("camera", permissions::Status::Granted));
    luaui::clearErrors();
    const std::size_t before = app->count();
    ASSERT_TRUE(untilCount(*app, before + 3));
}

TEST_F(FrameListenerTest, DestroyedFromAnotherThreadItWaitsForTheCallThatGoesOn) {
    fake->plug(watched("a"));
    std::atomic<bool> inside = false;
    std::atomic<bool> left = false;
    const auto app = std::make_shared<Watcher>(FrameListener::Options{.perSecond = everyFrame},
                                               [&](const CameraFrame&) {
                                                   left = false;
                                                   inside = true;
                                                   std::this_thread::sleep_for(Millis{30});
                                                   left = true;
                                               });
    add("app", app);
    begin("c = Camera { frameListener = app.listener }; root = Column { c }");
    ASSERT_TRUE(until([&] { return inside.load(); }, "a call"));
    std::size_t count = 0;
    std::thread{[&] {
        inside = false;
        while (!inside)
            std::this_thread::yield();
        app->stop();
        EXPECT_TRUE(left);
        count = app->count();
    }}.join();
    frames(30); // the element still has it
    EXPECT_EQ(app->count(), count);
    EXPECT_EQ(app->told(), "+16x12 ."); // nothing after the end, not even that
    EXPECT_TRUE(holds("c.status == 'running'"));
}

TEST_F(FrameListenerTest, DestroyedInItsOwnCallThatIsTheLast) {
    fake->plug(watched("a"));
    struct Own {
        std::optional<FrameListener> listener;
        std::atomic<int> calls = 0;
        std::atomic<bool> done = false;
    } own;
    const auto kept = std::make_shared<int>(7);
    own.listener.emplace(FrameListener::Options{.perSecond = everyFrame, .frame = [&own, kept](const CameraFrame&) {
                                                    ++own.calls;
                                                    own.listener.reset();
                                                    std::this_thread::sleep_for(Millis{5});
                                                    EXPECT_EQ(*kept, 7); // the function is there until it returns
                                                    own.done = true;
                                                }});
    const std::shared_ptr<FrameReceiver> receiver = own.listener->receiver();
    std::shared_ptr<PictureTap> tap = receiver->follow(&own, false);
    ASSERT_TRUE(tap);
    const std::vector<std::byte> pixels = imlui::testing::fakePixels(RawLayout::Nv12, 16, 12, 1, 2, 3);
    const auto picture = frameOf({.width = 16, .height = 12, .layout = RawLayout::Nv12, .bytes = pixels});
    ASSERT_TRUE(picture);
    EXPECT_TRUE(tap->frame(*picture, 1));
    ASSERT_TRUE(until([&] { return own.done && kept.use_count() == 1; }, "its last call, and what it held gone"));
    EXPECT_TRUE(tap->over());
    EXPECT_FALSE(tap->frame(*picture, 2));
    EXPECT_FALSE(receiver->follow(&own, false));
    EXPECT_EQ(own.calls, 1);
}

TEST_F(FrameListenerTest, ComingAndGoingFromManyThreadsAtOnce) {
    fake->plug(watched("a"));
    std::atomic<int> alive = 0;
    begin("root = Column {}");
    const std::vector<std::byte> pixels = imlui::testing::fakePixels(RawLayout::Nv12, 16, 12, 1, 2, 3);
    const auto picture = frameOf({.width = 16, .height = 12, .layout = RawLayout::Nv12, .bytes = pixels});
    ASSERT_TRUE(picture);
    for (int round = 0; round < 100; ++round) {
        auto listener = std::make_unique<FrameListener>(FrameListener::Options{
            .perSecond = everyFrame,
            .frame =
                [&](const CameraFrame&) {
                    ++alive;
                    std::this_thread::yield();
                    --alive;
                },
            .started = [&](int, int) { ++alive, --alive; },
            .stopped = [&] { ++alive, --alive; }});
        const std::shared_ptr<FrameReceiver> receiver = listener->receiver();
        std::shared_ptr<PictureTap> tap = receiver->follow(this, false);
        ASSERT_TRUE(tap);
        std::thread camera{[&picture, tap = std::move(tap)]() mutable {
            for (int i = 1; tap->frame(*picture, i); ++i) {}
            tap.reset();
        }};
        std::thread end{[&, round] {
            for (int i = 0; i < round; ++i)
                std::this_thread::yield();
            listener.reset();
            EXPECT_EQ(alive, 0); // none goes on once it is gone
        }};
        for (int i = 0; i < 10; ++i) { // the element's side
            receiver->leave(this);
            (void)receiver->follow(this, i % 2 == 0);
        }
        end.join();
        receiver->leave(this);
        camera.join();
    }
}

TEST_F(FrameListenerTest, WhatItThrowsIsAScriptErrorAndItGoesOn) {
    fake->plug(watched("a"));
    const auto app = std::make_shared<Watcher>(FrameListener::Options{.perSecond = everyFrame},
                                               [first = true](const CameraFrame&) mutable {
                                                   if (std::exchange(first, false))
                                                       throw std::runtime_error{"no code in it"};
                                               });
    add("app", app);
    begin("c = Camera { frameListener = app.listener }; root = Column { c }");
    ASSERT_TRUE(untilCount(*app, 3));
    ASSERT_TRUE(until([] { return !luaui::errors().empty(); }, "the error"));
    EXPECT_EQ(luaui::errors().size(), 1u);
    EXPECT_TRUE(luaui::errors().front().contains("FrameListener"));
    EXPECT_TRUE(luaui::errors().front().contains("no code in it"));
    luaui::clearErrors();
}

TEST_F(FrameListenerTest, WhatIsWrongIsSaid) {
    EXPECT_THROW(FrameListener({.perSecond = 0}), std::invalid_argument);
    EXPECT_THROW(FrameListener({.perSecond = std::numeric_limits<double>::quiet_NaN()}), std::invalid_argument);
    begin("c = Camera { active = false, frameListener = 'scanner' }; root = Column { c }");
    frame();
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_TRUE(luaui::errors().front().contains("Camera.frameListener: FrameListener expected, got string"))
        << luaui::errors().front();
    luaui::clearErrors();
}

TEST_F(FrameListenerTest, AStreamThatHasItsPicturesElsewhereAsksWhenOneIsDue) {
    AskingCamera camera;
    setBackend(std::make_unique<AskingBackend>(camera));
    const auto app = std::make_shared<Watcher>(FrameListener::Options{.perSecond = 10, .longestSide = 640});
    add("app", app);
    begin("c = Camera { frameListener = app.listener }; root = Column { c }");
    ASSERT_TRUE(until([&] { return camera.taps.size() == 1; }, "a tap"));
    const std::shared_ptr<PictureTap> tap = camera.taps.front();
    EXPECT_FALSE(tap->over());
    EXPECT_EQ(tap->due(100), 640);
    const std::vector<std::byte> pixels = imlui::testing::fakePixels(RawLayout::Rgba, 16, 12, 10, 20, 10);
    const auto picture = frameOf({.width = 16, .height = 12, .layout = RawLayout::Rgba, .bytes = pixels});
    ASSERT_TRUE(picture);
    EXPECT_TRUE(tap->frame(*picture, 100));
    EXPECT_EQ(tap->due(100.05), std::nullopt);
    EXPECT_EQ(tap->due(100.11), 640);
    ASSERT_TRUE(untilCount(*app, 1));
    frames(3);
    EXPECT_EQ(camera.taps.size(), 1u); // one for the stream, not one a frame
    run("c.frameListener = nil");
    frames(2);
    EXPECT_TRUE(tap->over());
    run("root = Column {}; c = nil; collectgarbage(); collectgarbage()");
    frames(3);
}
