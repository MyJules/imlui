// Tests for Camera:record() in scripts, with made-up cameras and microphones (imlui.testing.fake_camera,
// imlui.testing.fake_microphone) behind the real threads and an encoder that notes what it gets
// (imlui.test.recorder_fakes): what an app sees while it records and gets at the end, each way a recording ends, its
// sound and the permission for it, what goes wrong; one with the platform's own encoder; and a browser's shape, whose
// stream records itself. No test here can reach a real camera or microphone: the platform's aren't linked.
#include <gtest/gtest.h>

import std;

import imlui.app.permissions;
import imlui.features.audio.capture;
import imlui.features.audio.capture_clock;
import imlui.features.camera.backend;
import imlui.features.camera.cameras;
import imlui.features.camera.frame_listener;
import imlui.features.camera.recording;
import imlui.features.linked;
import imlui.features.microphone.backend;
import imlui.features.microphone.microphones;
import imlui.features.microphone.sound_sink;
import imlui.features.recording.platform_encoder;
import imlui.features.recording.recorder;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.picture;
import imlui.features.video.picture_draw;
import imlui.features.video.platform;
import imlui.lua.errors;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.runtime.permissions;
import imlui.test.recorder_fakes;
import imlui.test.temp_dir;
import imlui.testing.fake_camera;
import imlui.testing.fake_microphone;
import imlui.testing.headless_frame;
import imlui.types.script_object;
import imlui.types.type_builder;

using namespace imlui;
using namespace imlui::camera;
using namespace imlui::recording;
using imlui::test::FakeEncoders;
using imlui::testing::FakeCamera;
using imlui::testing::FakeCameras;
using imlui::testing::FakeMicrophone;
using imlui::testing::FakeMicrophones;

namespace {

/// Its left and right half as an encoder gets them, in limited range.
constexpr int leftGray = 68;
constexpr int rightGray = 171;

FakeCamera recorded(std::string id, Facing facing = Facing::Back) {
    return {.device = {.id = std::move(id),
                       .name = "Fake",
                       .facing = facing,
                       .formats = {{.width = 16, .height = 12, .frameRate = 30},
                                   {.width = 32, .height = 24, .frameRate = 30}}}};
}

/// A camera whose pictures never are in the app's memory, a browser's: it records itself.
struct SelfRecorded {
    std::vector<std::string> paths{};
    std::vector<int> sound{}; ///< its stream's number, 0: none
    std::function<void(std::expected<RecordedVideo, std::string>)> finished{};
    std::string ended{};
    double zoom = 0; ///< the recording's
    bool going = false;
};

class SelfRecording final : public Recording {
public:
    explicit SelfRecording(SelfRecorded& all) : m_all{all} {}
    void end(EndedBy why, std::string message) override {
        if (!std::exchange(m_all.going, false)) return;
        m_all.ended = std::format("{} {}", std::to_underlying(why), message);
    }
    void setZoom(double zoom) override { m_all.zoom = zoom; }
    [[nodiscard]] bool going() const override { return m_all.going; }
    [[nodiscard]] double time() const override { return 1.5; }

private:
    SelfRecorded& m_all;
};

class SelfRecordingBackend final : public Backend {
public:
    explicit SelfRecordingBackend(SelfRecorded& all) : m_all{all} {}
    void watch(std::function<void(std::vector<Device>)> found) override { found({{.id = "own", .name = "Own"}}); }
    std::unique_ptr<Stream> open(const Device&, const Wish&) override {
        class Own final : public Stream {
        public:
            explicit Own(SelfRecorded& all) : m_all{all} {}
            [[nodiscard]] State state() const override {
                return {.status = Status::Running, .width = 16, .height = 12};
            }
            video::MovingPicture present(int) override { return {}; }
            [[nodiscard]] std::expected<video::ShownPicture, std::string> capture() const override {
                return std::unexpected{std::string{"none"}};
            }
            [[nodiscard]] std::string cannotRecord() const override { return {}; }
            [[nodiscard]] std::expected<std::shared_ptr<Recording>, std::string> record(RecordingPlan plan) override {
                m_all.paths.push_back(plan.path);
                m_all.sound.push_back(plan.sound ? plan.sound->state().stream : 0);
                m_all.finished = std::move(plan.finished);
                m_all.zoom = plan.zoom;
                m_all.going = true;
                return std::make_shared<SelfRecording>(m_all);
            }

        private:
            SelfRecorded& m_all;
        };
        return std::make_unique<Own>(m_all);
    }
    void shutdown() override {}

private:
    SelfRecorded& m_all;
};

class RecordingTest : public ::testing::Test {
protected:
    void SetUp() override {
        permissions::reset();
        luaui::clearErrors();
        setBackend(FakeCameras::backend(cameras));
        microphone::setMicrophoneBackend(FakeMicrophones::backend(microphones));
        FakeEncoders::use(encoders);
        run("root = Column {}");
        allow("camera", permissions::Status::Granted);
        allow("microphone", permissions::Status::Granted);
        cameras->plug(recorded("a"));
        microphones->plug({.device = {.id = "m", .name = "Fake", .isDefault = true}});
        const std::u8string folder = dir.path().generic_u8string();
        run(std::format("folder = [[{}]]", std::string{folder.begin(), folder.end()}));
    }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
        run("root = Column {}; c = nil; other = nil; future = nil; collectgarbage(); collectgarbage()");
        frames(3);
        setBackend({});
        EXPECT_EQ(microphone::microphonesOn(), 0u);
        microphone::setMicrophoneBackend({});
        EXPECT_EQ(recordingThreads(), 0u);
        setEncoderMaker({});
        setForeground(true);
        microphone::setMicrophonesForeground(true);
        permissions::reset();
        runPosted();
        clearFrameRequests();
        for (const auto& got : encoders->got)
            EXPECT_EQ(got.wrong, "");
    }
    static void allow(std::string_view what, permissions::Status status) {
        ASSERT_TRUE(permissions::inject(what, status));
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    bool holds(std::string_view condition) { return m_h.run(std::format("assert({})", condition)).empty(); }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format(
                      "assert({0}, [==[failed: {0}, status ]==] .. tostring(c and c.status) .. ', failed: ' .. "
                      "tostring(failed) .. ', ended: ' .. tostring(r and r.ended) .. ' ' .. "
                      "tostring(r and r.message))",
                      condition)),
                  "");
    }
    void frame() {
        std::this_thread::sleep_for(std::chrono::microseconds{500});
        runPosted();
        m_h.renderFrame("root");
    }
    void frames(int n) {
        for (int i = 0; i < n; ++i)
            frame();
    }
    ::testing::AssertionResult until(const std::function<bool()>& condition, std::string_view what) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while (std::chrono::steady_clock::now() < end) {
            if (condition()) return ::testing::AssertionSuccess();
            frame();
        }
        run("print('status: ' .. tostring(c and c.status) .. ', failed: ' .. tostring(failed) .. ', r: ' .. "
            "tostring(r and r.ended))");
        return ::testing::AssertionFailure() << "never: " << what;
    }
    ::testing::AssertionResult until(std::string_view condition) {
        return until([&] { return holds(condition); }, condition);
    }
    /// `c`, running.
    void show(std::string_view props = "") {
        run(std::format("c = Camera {{ width = 160, {} }}; root = Column {{ c }}", props));
        ASSERT_TRUE(until("c.status == 'running'"));
    }
    /// Starts one of `c`; `r` is what comes of it, or `failed` why nothing did.
    void record(std::string_view options = "nil", std::string_view name = "a.mp4") {
        run(std::format("r, failed = nil, nil; future = c:record(folder .. '/{}', {}); "
                        "future:next(function(v) r = v end, function(e) failed = tostring(e) end)",
                        name, options));
    }
    /// And it has a few pictures.
    void recordSome(std::string_view options = "nil") {
        const std::size_t before = encoders->with([](const FakeEncoders& e) { return e.got.size(); });
        record(options);
        ASSERT_TRUE(until(
            [&] {
                return encoders->with(
                    [&](const FakeEncoders& e) { return e.got.size() > before && e.got.back().times.size() > 3; });
            },
            "pictures"));
        frame();
        check("c.recording and c.recordedTime > 0");
    }
    /// It ended so, with a file.
    void expectEnded(std::string_view how, std::string_view message) {
        ASSERT_TRUE(until("r or failed"));
        check(std::format("failed == nil and r.ended == '{}'", how));
        check(std::format("r.message == [[{}]]", message));
        EXPECT_TRUE(there());
        encoders->with([](const FakeEncoders& e) {
            EXPECT_TRUE(std::ranges::any_of(e.got, [](const auto& got) { return got.duration > 0 || got.rescued; }));
        });
    }
    void expectRefused(std::string_view why, std::string_view options = "nil", std::string_view name = "a.mp4") {
        SCOPED_TRACE(why);
        record(options, name);
        ASSERT_TRUE(until("r or failed"));
        check(std::format("failed == [[Camera:record: {}]]", why));
        EXPECT_FALSE(there());
        check("c == nil or not c.recording");
    }
    [[nodiscard]] bool there(const std::string& name = "a.mp4") const {
        return std::filesystem::exists(dir.path() / name);
    }
    int microphoneOn() { return microphones->on("m"); }

    test::TempDir dir;
    std::shared_ptr<FakeCameras> cameras = std::make_shared<FakeCameras>();
    std::shared_ptr<FakeMicrophones> microphones = std::make_shared<FakeMicrophones>();
    std::shared_ptr<FakeEncoders> encoders = std::make_shared<FakeEncoders>();
    SelfRecorded browser;
    imlui::testing::HeadlessFrame m_h{imlui::testing::HeadlessFrame::Options{
        .width = 400, .height = 300, .builtins = true, .checkProps = true, .textureBackend = true}};
};

} // namespace

TEST_F(RecordingTest, RecordsUntilItIsStopped) {
    show();
    check("c.recording == false and c.recordedTime == 0");
    recordSome();
    EXPECT_FALSE(there()); // not before it is whole
    EXPECT_EQ(microphoneOn(), 0);
    run("c:stopRecording()");
    check("c.recording == false and c.recordedTime == 0"); // at once
    expectEnded("stopped", "");
    check("r.path == folder .. '/a.mp4' and r.format == 'mp4' and r.width == 32 and r.height == 24");
    check("r.duration > 0 and r.size == 17");
    check("c.status == 'running'"); // the preview goes on
    const FakeEncoders::Got got = encoders->last();
    EXPECT_EQ(got.plan.channels, 0);
    EXPECT_EQ(got.plan.frameRate, 30);
    EXPECT_NEAR(got.grays[0], leftGray, 1); // a back camera isn't mirrored
    EXPECT_NEAR(got.graysRight[0], rightGray, 1);
    run("c:stopRecording()"); // nothing to stop
    recordSome();             // and again, over the file
    run("c:stopRecording()");
    expectEnded("stopped", "");
}

TEST_F(RecordingTest, AnAppsListenerAndARecordingHaveTheCameraTogether) {
    /// Slower than the camera, whose pictures come a millisecond apart.
    class Slow final : public ScriptObject {
    public:
        static void declare(TypeBuilder<Slow>& type) { type.property("listener", &Slow::listener); }
        [[nodiscard]] const FrameListener& listener() const { return m_listener; }
        std::atomic<int> seen = 0;
        std::atomic<int> wrong = 0;

    private:
        FrameListener m_listener{{.perSecond = everyFrame, .frame = [this](const CameraFrame& frame) {
                                      ++seen;
                                      if (frame.width != 32 || frame.grey.front() >= frame.grey.back()) ++wrong;
                                      std::this_thread::sleep_for(std::chrono::milliseconds{20});
                                  }}};
    };
    const auto app = std::make_shared<Slow>();
    m_h.types().registerSingleton("app", app);
    ASSERT_EQ(m_h.reload("root = Column {}"), ""); // which knows it
    allow("camera", permissions::Status::Granted);
    const std::u8string folder = dir.path().generic_u8string();
    run(std::format("folder = [[{}]]", std::string{folder.begin(), folder.end()}));
    show("frameListener = app.listener");
    ASSERT_TRUE(until([&] { return app->seen > 1; }, "the listener's"));
    recordSome();
    const int before = app->seen;
    ASSERT_TRUE(until([&] { return app->seen > before + 3 && encoders->last().times.size() > 30; }, "both"));
    EXPECT_GT(encoders->last().times.size(), static_cast<std::size_t>(app->seen - before)); // it doesn't wait for it
    run("c:stopRecording()");
    expectEnded("stopped", "");
    const int after = app->seen;
    ASSERT_TRUE(until([&] { return app->seen > after + 2; }, "the listener goes on"));
    recordSome(); // and the listener taken away in the middle of one
    run("c.frameListener = nil");
    const std::size_t recorded = encoders->last().times.size();
    ASSERT_TRUE(until([&] { return encoders->last().times.size() > recorded + 5; }, "the recording goes on"));
    run("c:stopRecording()");
    expectEnded("stopped", "");
    EXPECT_EQ(app->wrong, 0);
}

TEST_F(RecordingTest, IsMirroredAsItIsShownUnlessItIsSaid) {
    cameras->plug(recorded("front", Facing::Front));
    show("device = 'front'");
    const auto expect = [&](std::string_view options, bool mirrored) {
        SCOPED_TRACE(options);
        recordSome(options);
        run("c:stopRecording()");
        expectEnded("stopped", "");
        EXPECT_NEAR(encoders->last().grays[0], mirrored ? rightGray : leftGray, 1);
    };
    expect("nil", true);
    expect("{ mirrored = false }", false);
    run("c.mirrored = false");
    expect("{}", false);
    expect("{ mirrored = true }", true);
}

TEST_F(RecordingTest, TheMicrophoneIsOnWhileItRecords) {
    show();
    recordSome("{ microphone = 'default' }");
    EXPECT_EQ(microphoneOn(), 1);
    ASSERT_TRUE(until([&] { return encoders->last().sound.size() > 4800; }, "sound"));
    run("c:stopRecording()");
    expectEnded("stopped", "");
    EXPECT_TRUE(until([&] { return microphoneOn() == 0; }, "microphone off"));
    const FakeEncoders::Got got = encoders->last();
    EXPECT_EQ(got.plan.channels, 1);
    EXPECT_EQ(*std::ranges::max_element(got.sound), 16384); // half as loud as can be
    microphones->plug({.device = {.id = "two", .name = "Another"}, .channels = 2});
    frames(3); // it is told
    recordSome("{ microphone = 'two' }");
    EXPECT_EQ(microphones->on("two"), 1);
    EXPECT_EQ(microphoneOn(), 0);
    run("c:stopRecording()");
    expectEnded("stopped", "");
    EXPECT_EQ(encoders->last().plan.channels, 2);
}

TEST_F(RecordingTest, AClickIsHeardAsItIsSeen) {
    cameras->with("a", [](FakeCamera& c) { c.paced = true; });
    show();
    record("{ microphone = 'default' }");
    ASSERT_TRUE(until([&] { return encoders->last().times.size() > 5; }, "pictures"));
    const double click = audio::captureNow() + 0.3;
    microphones->with("m", [&](FakeMicrophone& m) { m.click = click; });
    cameras->with("a", [&](FakeCamera& c) { c.flash = click; });
    ASSERT_TRUE(until([&] { return audio::captureNow() > click + 0.3; }, "the click"));
    run("c:stopRecording()");
    expectEnded("stopped", "");
    const FakeEncoders::Got got = encoders->last();
    const auto seen =
        static_cast<std::size_t>(std::ranges::find_if(got.grays, [](int g) { return g > 200; }) - got.grays.begin());
    ASSERT_LT(seen, got.times.size());
    // It is loud from the start until the click is set, then quiet up to it.
    const auto quiet = std::ranges::search_n(got.sound, 2000, 0);
    ASSERT_FALSE(quiet.empty());
    const auto loud = std::find_if(quiet.begin(), got.sound.end(), [](std::int16_t s) { return s != 0; });
    const double heard = static_cast<double>(loud - got.sound.begin()) / 48000;
    std::println("seen at {:.4f}, heard at {:.4f}", got.times[seen], heard);
    EXPECT_GE(got.times[seen], heard - 0.015); // the first picture after it, of 30 a second
    EXPECT_LE(got.times[seen], heard + 0.055);
}

TEST_F(RecordingTest, AButtonThatStartsAndStopsIt) { // the example in docs/elements.md
    run(R"(c = Camera { width = 160, height = 100 }
           last = state { text = "" }
           local function clock(seconds) return ("%d:%02d"):format(seconds // 60, math.floor(seconds % 60)) end
           local record = async(function()
               local ok, result = pcall(function()
                   return await(c:record(folder .. "/clip.mp4", { microphone = "default" }))
               end)
               if not ok then
                   last.text = tostring(result)
               elseif result.ended == "stopped" then
                   last.text = "Saved " .. result.path
               else
                   last.text = "Saved up to where it ended: " .. result.message
               end
           end)
           button = Button { text = function() return c.recording and "Stop " .. clock(c.recordedTime) or "Record" end,
                             enabled = function() return c.status == "running" end,
                             onClicked = function() if c.recording then c:stopRecording() else record() end end }
           root = Column { c, button, Text { text = function() return last.text end } })");
    ASSERT_TRUE(until("c.status == 'running' and button.enabled() and button.text() == 'Record'"));
    run("button.onClicked()");
    ASSERT_TRUE(until("button.text() == 'Stop 0:00' and c.recordedTime > 0"));
    run("button.onClicked()");
    ASSERT_TRUE(until("last.text ~= ''"));
    check("last.text == 'Saved ' .. folder .. '/clip.mp4' and button.text() == 'Record'");
    run("c = Camera { width = 160, active = false }; root = Column { c }; button.onClicked()");
    ASSERT_TRUE(until("last.text:find('^Camera:record: the camera is off')"));
    run("button = nil; last = nil");
}

// ---- how it ends

TEST_F(RecordingTest, ItEndsWithACameraThatGoesOff) {
    show();
    recordSome("{ microphone = 'default' }");
    run("c.active = false");
    expectEnded("off", "the camera is off (active = false)");
    check("not c.recording");
    EXPECT_TRUE(until([&] { return cameras->on("a") == 0 && microphoneOn() == 0; }, "both off"));

    run("c.active = true");
    ASSERT_TRUE(until("c.status == 'running'"));
    recordSome();
    run("root = Column {}"); // a page that is left
    expectEnded("off", "the camera is off, as it is only on while the element is seen");
    EXPECT_TRUE(until([&] { return cameras->on("a") == 0; }, "off"));
}

TEST_F(RecordingTest, InTheBackgroundTheFileIsWholeBeforeTheAppStops) {
    show();
    recordSome("{ microphone = 'default' }");
    for (const LinkedFeature& f : linkedFeatures()) // as the engine does: a phone may give no more time than this
        if (f.foreground) f.foreground(false);
    EXPECT_TRUE(there());
    expectEnded("off", "the app left the foreground");
}

TEST_F(RecordingTest, ItEndsWithAnotherCameraOrSize) {
    cameras->plug(recorded("b"));
    show();
    recordSome();
    run("c.device = 'b'");
    expectEnded("changed", "another camera was chosen");
    ASSERT_TRUE(until("c.status == 'running' and c.currentDevice == 'b'"));
    recordSome();
    run("c.resolution = { width = 16, height = 12 }");
    expectEnded("changed", "the camera was turned on again for another size or rate");
    ASSERT_TRUE(until("c.status == 'running' and c.videoWidth == 16"));
    recordSome();
    cameras->with("b", [](FakeCamera& c) { c.becomes = {.width = 16, .height = 16, .frameRate = 30}; });
    expectEnded("changed", "the camera's pictures have another size now");
    ASSERT_TRUE(until("not c.recording"));
    check("c.status == 'running'");
}

TEST_F(RecordingTest, ItEndsWithACameraThatIsUnplugged) {
    show();
    recordSome();
    cameras->unplug("a");
    ASSERT_TRUE(until("r or failed"));
    check("r.ended == 'lost' and not c.recording"); // whether the list or the camera itself says so first
    check("r.message == 'the camera was unplugged' or r.message == 'there is no camera'");
    EXPECT_TRUE(there());
}

TEST_F(RecordingTest, ItEndsWithAMicrophoneThatIsUnplugged) {
    show();
    recordSome("{ microphone = 'default' }");
    microphones->unplug("m");
    expectEnded("lost", "the sound ended: the microphone was unplugged");
    ASSERT_TRUE(until("not c.recording"));
    check("c.status == 'running'");
}

TEST_F(RecordingTest, ItEndsWithTheElement) {
    show();
    recordSome();
    run("root = Column {}; c = nil; collectgarbage(); collectgarbage()");
    ASSERT_TRUE(until("r or failed"));
    check("failed == nil and r.ended == 'off'");
    EXPECT_TRUE(there());
}

TEST_F(RecordingTest, ACancelledOneLeavesNoFile) {
    show();
    recordSome("{ microphone = 'default' }");
    run("future:cancel()");
    EXPECT_TRUE(until([&] { return recordingThreads() == 0 && microphoneOn() == 0; }, "over"));
    frames(3);
    check("r == nil and not c.recording");
    EXPECT_TRUE(std::filesystem::is_empty(dir.path()));
}

TEST_F(RecordingTest, TheProgramsEndLeavesAWholeFile) {
    show();
    recordSome("{ microphone = 'default' }");
    for (const LinkedFeature& f : linkedFeatures()) // as the engine does
        if (f.shutdown) f.shutdown();
    EXPECT_TRUE(there());
    EXPECT_GE(encoders->last().duration, 0);
}

// ---- beside it

TEST_F(RecordingTest, APhotoCanBeTakenMeanwhile) {
    show();
    recordSome();
    run("photo = nil; c:capture():next(function(p) photo = p end)");
    ASSERT_TRUE(until("photo"));
    check("photo.width == 32 and c.recording");
    run("c:stopRecording(); photo = nil");
    expectEnded("stopped", "");
}

TEST_F(RecordingTest, IsZoomedAsItIsShownAndGoesOn) {
    constexpr int frameGray = 214; // cornerLuma's
    const auto plug = [&](Abilities abilities, video::Rotation rotation) {
        FakeCamera camera = recorded("a");
        camera.framed = true; // its middle half alone has the halves
        camera.abilities = abilities;
        camera.rotation = rotation;
        cameras->plug(std::move(camera));
    };
    const auto grays = [&] { return encoders->with([](const FakeEncoders& e) { return e.got.back().grays; }); };
    const auto untilGray = [&](int gray) {
        return until([&] { return std::abs(grays().back() - gray) <= 1; }, std::format("{}", gray));
    };
    for (const auto& [rotation, mirrored] : {std::pair{video::Rotation::None, false},
                                             {video::Rotation::None, true},
                                             {video::Rotation::Clockwise90, false},
                                             {video::Rotation::Clockwise90, true}}) {
        SCOPED_TRACE(std::format("{} {}", std::to_underlying(rotation), mirrored));
        plug({}, rotation);
        show(std::format("zoom = 3, mirrored = {}", mirrored));
        recordSome();
        // On its side the picture's left is up: mirrored upright it is the same rows from below.
        const int corner = mirrored && rotation == video::Rotation::None ? rightGray : leftGray;
        EXPECT_NEAR(grays()[0], corner, 1); // from the first picture on
        run("c.zoom = 1");
        ASSERT_TRUE(untilGray(frameGray));
        run("c.zoom = 2.5");
        ASSERT_TRUE(untilGray(corner));
        check("c.recording");
        run("c:stopRecording()");
        expectEnded("stopped", "");
        cameras->with("a", [](const FakeCamera& c) { EXPECT_EQ(c.opened, 1); });
        run("root = Column {}; c = nil; collectgarbage()");
        ASSERT_TRUE(until([&] { return cameras->on("a") == 0; }, "off"));
    }
    // A camera that zooms by itself: its pictures are what they are.
    plug({.maxZoom = 8, .light = true, .focus = true}, video::Rotation::None);
    show("zoom = 3");
    recordSome();
    run("c.zoom = 6; c.torch = true; assert(c:focusAt(80, 60))");
    frames(5);
    run("c:capture { flash = 'on' }:next(function() lit = true end)");
    ASSERT_TRUE(until("lit"));
    check("c.recording");
    run("c:stopRecording()");
    expectEnded("stopped", "");
    EXPECT_NEAR(grays()[0], frameGray, 1);
    cameras->with("a", [](const FakeCamera& c) { EXPECT_EQ(c.opened, 1); });
}

TEST_F(RecordingTest, ACamerasExposureIsInTheRecording) {
    FakeCamera camera = recorded("a");
    camera.flat = true;
    camera.abilities = {.minExposure = -2, .maxExposure = 2};
    cameras->plug(std::move(camera));
    show();
    recordSome();
    const auto grays = [&] { return encoders->with([](const FakeEncoders& e) { return e.got.back().grays; }); };
    const auto recordedAs = [](int luma) { return 16 + luma * 219 / 255; };
    EXPECT_NEAR(grays()[0], recordedAs(60), 1); // leftLuma
    run("c.exposure = -2");
    ASSERT_TRUE(until([&] { return std::abs(grays().back() - recordedAs(15)) <= 1; }, "darker"));
    check("c.recording");
    run("c:stopRecording()");
    expectEnded("stopped", "");
    cameras->with("a", [](const FakeCamera& c) { EXPECT_EQ(c.opened, 1); });
}

TEST_F(RecordingTest, APhotoInFullIsTakenMeanwhile) {
    FakeCamera camera = recorded("a");
    camera.still = {.width = 320, .height = 240};
    cameras->plug(std::move(camera));
    show("photoResolution = 'full'");
    recordSome();
    run("photo = nil; c:capture():next(function(p) photo = p end)");
    ASSERT_TRUE(until("photo"));
    check("photo.width == 320 and c.recording");
    run("c:stopRecording(); photo = nil");
    expectEnded("stopped", "");
    cameras->with("a", [](const FakeCamera& c) { EXPECT_EQ(c.opened, 1); });
}

TEST_F(RecordingTest, TwoElementsRecordOneCamera) {
    show();
    run("other = Camera { width = 160, mirrored = true }; root = Column { c, other }");
    ASSERT_TRUE(until("other.status == 'running'"));
    recordSome();
    run("other:record(folder .. '/b.mp4'):next(function(v) second = v end)");
    ASSERT_TRUE(until("other.recordedTime > 0 and c.recordedTime > 0"));
    EXPECT_EQ(cameras->with("a", [](const FakeCamera& c) { return c.most; }), 1);
    run("c:stopRecording()");
    expectEnded("stopped", "");
    check("other.recording");
    run("other:stopRecording()");
    ASSERT_TRUE(until("second"));
    EXPECT_TRUE(there("b.mp4"));
}

TEST_F(RecordingTest, AnEncoderThatHangsHoldsNeitherThePreviewNorTheAppUp) {
    show();
    recordSome();
    encoders->with([](FakeEncoders& e) { e.manner.stuck = true; });
    const auto pictures = [](const FakeCamera& f) { return f.pictures; };
    const int before = cameras->with("a", pictures);
    ASSERT_TRUE(until([&] { return cameras->with("a", pictures) > before + 50; }, "more pictures"));
    run("c:stopRecording()");
    frames(5);
    check("not c.recording and r == nil"); // the file isn't finished
    record("nil");
    ASSERT_TRUE(until("failed"));
    check("failed == 'Camera:record: the recording before to \\'' .. folder .. '/a.mp4\\' isn\\'t finished yet'");
    run("failed = nil; future = nil");
    encoders->with([](FakeEncoders& e) { e.manner.stuck = false; });
    EXPECT_TRUE(until([&] { return there(); }, "the file"));
}

// ---- the microphone's permission

TEST_F(RecordingTest, ItWaitsForTheUserToAllowTheMicrophone) {
    microphones->with("m", [](FakeMicrophone& m) { m.asks = true; });
    show();
    record("{ microphone = 'default' }");
    check("c.recording and c.recordedTime == 0"); // from the call on
    frames(20);
    m_h.advanceTime(30); // a user who reads
    frames(5);
    check("c.recording and c.recordedTime == 0 and failed == nil");
    // A phone's question puts the app in the background.
    setForeground(false);
    frames(5);
    check("c.recording and failed == nil");
    setForeground(true);
    microphones->with("m", [](FakeMicrophone& m) { m.asks = false; });
    ASSERT_TRUE(until("c.recordedTime > 0"));
    run("c:stopRecording()");
    expectEnded("stopped", "");
}

TEST_F(RecordingTest, StoppedWhileItWaitsItHasNoFile) {
    microphones->with("m", [](FakeMicrophone& m) { m.asks = true; });
    show();
    record("{ microphone = 'default' }");
    frames(3);
    run("c:stopRecording()");
    ASSERT_TRUE(until("failed"));
    check("failed == 'Camera:record: it was stopped before its first picture' and not c.recording");
    EXPECT_TRUE(until([&] { return microphoneOn() == 0; }, "microphone off"));
    EXPECT_TRUE(encoders->got.empty());
}

TEST_F(RecordingTest, WithoutTheSoundThatWasAskedForThereIsNone) {
    show();
    expectRefused("there is no microphone 'nobody'", "{ microphone = 'nobody' }");
    microphones->with("m", [](FakeMicrophone& m) { m.refuses = microphone::MicrophoneProblem::Busy; });
    expectRefused("another app has the microphone for itself", "{ microphone = 'default' }");
    microphones->with("m", [](FakeMicrophone& m) {
        m.refuses.reset();
        m.silent = true;
    });
    record("{ microphone = 'default' }");
    frames(20);
    m_h.advanceTime(6);
    advanceRealTime(6);
    ASSERT_TRUE(until("failed"));
    check("failed == 'Camera:record: the microphone gives no sound'");
    allow("microphone", permissions::Status::Denied);
    expectRefused("the microphone isn't allowed", "{ microphone = 'default' }");
    check("c.status == 'running'"); // it all concerns the recording alone
}

// A test's clock runs through the waits in no time, before a device's thread could give anything.
TEST_F(RecordingTest, AMicrophoneHasRealTimeToGiveItsFirstSound) {
    show();
    microphones->with("m", [](FakeMicrophone& m) { m.silent = true; });
    record("{ microphone = 'default' }");
    ASSERT_TRUE(until([&] { return microphoneOn() == 1; }, "microphone on"));
    m_h.advanceTime(60);
    frames(5);
    check("c.recording and c.recordedTime == 0 and failed == nil");
    microphones->with("m", [](FakeMicrophone& m) { m.silent = false; });
    ASSERT_TRUE(until("c.recordedTime > 0"));
    run("c:stopRecording()");
    expectEnded("stopped", "");
}

TEST_F(RecordingTest, TheCameraHasRealTimeToBeBackAfterTheUserWasAsked) {
    microphones->with("m", [](FakeMicrophone& m) { m.asks = true; });
    show();
    record("{ microphone = 'default' }");
    frames(5);
    setForeground(false);
    frames(5);
    cameras->with("a", [](FakeCamera& f) { f.stalls = true; });
    setForeground(true);
    microphones->with("m", [](FakeMicrophone& m) { m.asks = false; });
    ASSERT_TRUE(until([&] { return microphoneOn() == 1 && cameras->on("a") == 1; }, "both on"));
    m_h.advanceTime(60);
    frames(5);
    check("c.recording and c.recordedTime == 0 and failed == nil");
    cameras->with("a", [](FakeCamera& f) { f.stalls = false; });
    ASSERT_TRUE(until("c.recordedTime > 0"));
    run("c:stopRecording()");
    expectEnded("stopped", "");
}

// ---- what goes wrong

TEST_F(RecordingTest, ItSaysWhyItCannotRecord) {
    run("c = Camera { width = 160 }"); // not shown yet
    expectRefused("the camera is off, as it is only on while the element is seen");
}

TEST_F(RecordingTest, AWrongNameAndAWrongQualityAreRefused) {
    show();
    run("c:record('clip.avi'):next(nil, function(e) failed = tostring(e) end)");
    ASSERT_TRUE(until("failed"));
    check("failed == [[Camera:record: the file's name must end in .mp4, got 'clip.avi']]");
    expectRefused("quality must be \"low\", \"medium\", \"high\" or the bits a second", "{ quality = -1 }");
    const std::string wrong = m_h.run("c:record(folder .. '/a.mp4', { quality = 'best' })");
    EXPECT_NE(wrong.find("bad argument #2 to 'Camera:record' (CameraRecordOptions.quality: "
                         "'low'|'medium'|'high'|number expected, got string)"),
              std::string::npos)
        << wrong;
    recordSome("{ quality = 1500000 }");
    EXPECT_EQ(encoders->last().plan.videoBits, 1'500'000);
    run("c:record(folder .. '/b.mp4'):next(nil, function(e) second = tostring(e) end)");
    ASSERT_TRUE(until("second"));
    check("second == 'Camera:record: it is recording already' and c.recording");
    run("c:stopRecording()");
    expectEnded("stopped", "");
}

TEST_F(RecordingTest, APlatformWithoutAnEncoderSaysSo) {
    encoders->manner.none = "recording isn't supported on this platform yet";
    show();
    expectRefused("recording isn't supported on this platform yet", "{ microphone = 'default' }");
    EXPECT_EQ(microphones->with("m", [](const FakeMicrophone& m) { return m.opened; }), 0); // nor was anybody asked
}

TEST_F(RecordingTest, AnEncoderThatFailsEndsItWithTheFile) {
    show();
    recordSome();
    encoders->with([](FakeEncoders& e) { e.manner.failsAtPicture = "the driver is gone"; });
    expectEnded("failed", "the driver is gone");
    check("r.duration > 0 and r.size > 0");
    ASSERT_TRUE(until("not c.recording"));
    check("c.status == 'running'");
}

TEST_F(RecordingTest, ADiskThatIsFullAtOnceLeavesNoFile) {
    show();
    recordSome();
    encoders->with([](FakeEncoders& e) { e.manner.failsAtPicture = e.manner.cannotRescue = "the disk is full"; });
    ASSERT_TRUE(until("failed"));
    check("failed == [[Camera:record: the disk is full; what was recorded before can't be kept: the disk is full]]");
    ASSERT_TRUE(until("not c.recording"));
    EXPECT_TRUE(std::filesystem::is_empty(dir.path()));
    check("c.status == 'running'");
}

// ---- the platform's encoder

TEST_F(RecordingTest, WithThePlatformsEncoderAFileThatPlays) {
    if (const auto made = platformEncoder(); !made) GTEST_SKIP() << made.error();
    setEncoderMaker({});
    FakeCamera camera = recorded("a");
    camera.device.formats = {{.width = 640, .height = 480, .frameRate = 30}};
    camera.paced = true;
    cameras->plug(camera);
    show();
    record("{ microphone = 'default' }");
    ASSERT_TRUE(until("c.recordedTime > 1"));
    run("c:stopRecording()");
    ASSERT_TRUE(until("r or failed"));
    check("failed == nil and r.width == 640 and r.height == 480 and r.duration > 1");
    if (const auto decoder = video::platformDecoder(); decoder) {
        const auto info =
            (*decoder)->open({.kind = video::MediaSource::Kind::File, .name = "a.mp4", .path = dir.path() / "a.mp4"});
        ASSERT_TRUE(info) << info.error();
        EXPECT_TRUE(info->hasVideo && info->hasAudio);
        EXPECT_EQ(info->width, 640);
        run(std::format("assert(math.abs(r.duration - {}) < 0.05)", info->duration));
    }
}

// ---- a stream that records itself

TEST_F(RecordingTest, AStreamMayRecordItself) {
    setBackend(std::make_unique<SelfRecordingBackend>(browser));
    microphones->with("m", [](FakeMicrophone& m) { m.stream = 7; });
    show("zoom = 1.5");
    record();
    EXPECT_EQ(browser.zoom, 1.5);
    run("c.zoom = 3");
    frames(2);
    EXPECT_EQ(browser.zoom, 3);
    check("c.recording and c.recordedTime == 1.5");
    ASSERT_EQ(browser.paths.size(), 1u);
    run("c:stopRecording()");
    EXPECT_EQ(browser.ended, "0 ");
    check("not c.recording and r == nil");
    browser.finished(RecordedVideo{.path = browser.paths[0], .format = "webm", .duration = 2});
    ASSERT_TRUE(until("r"));
    check("r.format == 'webm' and r.duration == 2");
    record("{ microphone = 'default' }");
    ASSERT_TRUE(until([&] { return browser.paths.size() == 2; }, "with sound"));
    EXPECT_EQ(browser.sound, (std::vector{0, 7}));
    browser.finished(std::unexpected{"the browser gave up"});
    browser.going = false;
    ASSERT_TRUE(until("failed"));
    check("failed == 'Camera:record: the browser gave up'");
    ASSERT_TRUE(until("not c.recording"));
    EXPECT_TRUE(encoders->got.empty());
}
