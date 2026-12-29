// Tests for the Camera element (imlui.features.camera.camera) in scripts and for cameras(), with made-up cameras
// (imlui.test.fake_camera) behind the real threads, queue and presenter: which camera and format it takes, when it is
// on, the permission, what goes wrong, cameras plugged in and out, how the picture is drawn. No test here can reach a
// real camera: the platform's isn't linked.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.app.permissions;
import imlui.features.camera.backend;
import imlui.features.camera.cameras;
import imlui.features.camera.driver_backend;
import imlui.features.camera.raw_picture;
import imlui.features.video.awake;
import imlui.features.video.frame;
import imlui.features.video.picture;
import imlui.features.video.picture_draw;
import imlui.features.video.picture_store;
import imlui.image.decode;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.runtime.permissions;
import imlui.test.fake_camera;
import imlui.test.fake_shader;
import imlui.test.log_capture;
import imlui.test.temp_dir;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;

using namespace imlui;
using namespace imlui::camera;
using imlui::test::cornerLuma;
using imlui::test::FakeCamera;
using imlui::test::FakeCameras;
using imlui::test::leftLuma;
using imlui::test::rightLuma;

namespace {

/// The camera most tests have: 16 x 12 pictures.
FakeCamera small(std::string id, Facing facing = Facing::Unknown) {
    return {.device = {.id = std::move(id),
                       .name = "Fake",
                       .facing = facing,
                       .formats = {{.width = 16, .height = 12, .frameRate = 30}}}};
}

/// What the camera of ASystemThatAsksItself... says.
Stream::State& asked() {
    static Stream::State state;
    return state;
}

/// A browser's cameras: until its user allows one it lists one it knows nothing of, "default", and the one opened as
/// that turns out to be `becomes`.
struct Browser {
    std::vector<Device> list{{.id = "default", .name = "Camera 1"}};
    std::string becomes = "real";
    Stream::Status status = Stream::Status::Asking;
    std::vector<Device> opened{};
    std::vector<Wish> wishes{};
    int on = 0;
    std::function<void(std::vector<Device>)> found{};

    void allow(std::vector<Device> all) {
        list = std::move(all);
        status = Stream::Status::Running;
        found(list);
    }
};

class BrowserStream final : public Stream {
public:
    BrowserStream(Browser& browser, bool known) : m_browser{browser}, m_known{known} { ++browser.on; }
    ~BrowserStream() override { --m_browser.on; }
    [[nodiscard]] State state() const override {
        State state{.status = m_browser.status, .width = 16, .height = 12};
        if (!m_known && state.status == Status::Running) state.device = m_browser.becomes;
        return state;
    }
    video::MovingPicture present(int) override { return {}; }
    [[nodiscard]] std::expected<video::ShownPicture, std::string> capture() const override {
        return std::unexpected{std::string{video::noPictureYet}};
    }

private:
    Browser& m_browser;
    bool m_known;
};

class BrowserBackend final : public Backend {
public:
    explicit BrowserBackend(Browser& browser) : m_browser{browser} {}
    void watch(std::function<void(std::vector<Device>)> found) override {
        m_browser.found = std::move(found);
        m_browser.found(m_browser.list);
    }
    std::unique_ptr<Stream> open(const Device& device, const Wish& wish) override {
        m_browser.opened.push_back(device);
        m_browser.wishes.push_back(wish);
        return std::make_unique<BrowserStream>(m_browser, device.id != "default");
    }
    void shutdown() override { m_browser.found = {}; }

private:
    Browser& m_browser;
};

class CameraTest : public ::testing::Test {
protected:
    void SetUp() override {
        permissions::reset();
        luaui::clearErrors();
        setBackend(FakeCameras::backend(fake));
        run("root = Column {}; seen = {}; told = {}");
        allow(permissions::Status::Granted); // a new Lua state, as the first run() makes, forgets it
    }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
        run("root = Column {}; c = nil; collectgarbage(); collectgarbage()");
        frames(3); // drops what the test still holds
        setBackend({});
        EXPECT_EQ(cameraThreads(), 0u);
        EXPECT_EQ(camerasOn(), 0u);
        EXPECT_EQ(video::screenHolds(), 0);
        setForeground(true);
        permissions::reset();
        runPosted();
        clearFrameRequests();
    }
    static void allow(permissions::Status status, std::optional<permissions::Status> answer = std::nullopt) {
        ASSERT_TRUE(permissions::inject("camera", status, answer));
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    bool holds(std::string_view condition) { return m_h.run(std::format("assert({})", condition)).empty(); }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}, status ]] .. tostring(c and c.status))", condition)),
                  "");
    }
    /// A frame, and real time for the camera's thread.
    void frame() {
        std::this_thread::sleep_for(std::chrono::microseconds{300});
        runPosted();
        m_h.renderFrame("root");
    }
    void frames(int n) {
        for (int i = 0; i < n; ++i)
            frame();
    }
    ::testing::AssertionResult until(const std::function<bool()>& condition, std::string_view what, int most = 1000) {
        for (int i = 0; i < most; ++i) {
            if (condition()) return ::testing::AssertionSuccess();
            frame();
        }
        run("print('status: ' .. tostring(c and c.status))");
        return ::testing::AssertionFailure() << "never: " << what;
    }
    ::testing::AssertionResult until(std::string_view condition) {
        return until([&] { return holds(condition); }, condition);
    }
    ::testing::AssertionResult untilOff(const std::string& id) {
        return until([&] { return fake->on(id) == 0; }, id + " off");
    }
    /// The red at a place of the root's first element.
    [[nodiscard]] int red(float x, float y) const {
        const ImVec2 origin = ImGui::GetStyle().WindowPadding;
        return shot.rgba[(static_cast<std::size_t>(y + origin.y) * static_cast<std::size_t>(shot.width) +
                          static_cast<std::size_t>(x + origin.x)) *
                         4];
    }
    /// The picture's two halves are at the left and the right, `swapped` or not.
    void expectHalves(bool swapped, float width = 160, float height = 120) {
        frames(2);
        EXPECT_NEAR(red(width / 4, height / 2), swapped ? rightLuma : leftLuma, 3);
        EXPECT_NEAR(red(width * 3 / 4, height / 2), swapped ? leftLuma : rightLuma, 3);
    }

    /// Takes a photo of `c`; `got` is it, or `failed` why there is none.
    void capture(std::string_view options = "") {
        run(std::format("got, failed = nil, nil; "
                        "c:capture({}):next(function(p) got = p end, function(e) failed = tostring(e) end)",
                        options));
    }
    void expectNoPhoto(std::string_view why) {
        capture();
        ASSERT_TRUE(until("failed or got"));
        check(std::format("failed == 'Camera:capture: {}'", why));
    }
    /// `got`, saved to a PNG and read.
    [[nodiscard]] DecodedImage photo() {
        const std::u8string folder = dir.path().generic_u8string();
        run(std::format("saved = nil; got:save([[{}/photo.png]]):next(function() saved = true end)",
                        std::string{folder.begin(), folder.end()}));
        EXPECT_TRUE(until("saved"));
        std::ifstream in{dir.path() / "photo.png", std::ios::binary};
        const std::string bytes{std::istreambuf_iterator<char>{in}, {}};
        return decodeImage(std::as_bytes(std::span{bytes}));
    }
    /// The grays in the middles of its quarters: top left, top right, bottom left, bottom right.
    static std::array<int, 4> quarters(const DecodedImage& image) {
        std::array<int, 4> grays{};
        for (std::size_t i = 0; i < 4; ++i) {
            const int x = image.width * (i % 2 == 0 ? 1 : 3) / 4;
            const int y = image.height * (i < 2 ? 1 : 3) / 4;
            grays[i] = image.rgba[static_cast<std::size_t>(y * image.width + x) * 4];
        }
        return grays;
    }
    static void expectNear(const std::array<int, 4>& grays, const std::array<int, 4>& expected) {
        for (std::size_t i = 0; i < 4; ++i)
            EXPECT_NEAR(grays[i], expected[i], 3) << "quarter " << i;
    }

    test::TempDir dir;
    std::shared_ptr<FakeCameras> fake = std::make_shared<FakeCameras>();
    Browser browser;
    imlui::testing::RasterImage shot;
    imlui::testing::HeadlessFrame m_h{imlui::testing::HeadlessFrame::Options{
        .width = 400,
        .height = 300,
        .builtins = true,
        .checkProps = true,
        .textureBackend = true,
        .keepTextures = true,
        .afterRender = [this] { shot = imlui::testing::rasterize(*ImGui::GetDrawData(), m_h.textures()); }}};
};

} // namespace

// ---- the element

TEST_F(CameraTest, ShowsTheCameraAndSaysWhatItGot) {
    fake->plug(small("a"));
    run(R"(c = Camera { width = 160, onStatusChanged = function(self, s) told[#told + 1] = s end }
           root = Column { c })");
    check("c.status == 'off' and c.currentDevice == ''"); // at once
    check("c.videoWidth == 0 and c.videoHeight == 0 and c.videoFrameRate == 0");
    ASSERT_TRUE(until("c.status == 'running'"));
    check("table.concat(told, ' ') == 'starting running'");
    check("c.currentDevice == 'a' and c.videoWidth == 16 and c.videoHeight == 12 and c.videoFrameRate == 30");
    EXPECT_EQ(fake->on("a"), 1);
    EXPECT_EQ(camerasOn(), 1u);
    EXPECT_EQ(video::screenHolds(), 1);
    expectHalves(true); // a camera nothing is known of mirrors
    const auto pictures = [](const FakeCamera& f) { return f.pictures; };
    const int before = fake->with("a", pictures);
    ASSERT_TRUE(until([&] { return fake->with("a", pictures) > before + 5; }, "more pictures")); // it goes on
}

TEST_F(CameraTest, TurnedOnAndOffOnOneThreadThatIsNotTheMainOne) {
    fake->plug(small("a"));
    run("c = Camera {}; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    run("c.active = false");
    ASSERT_TRUE(untilOff("a"));
    fake->with("a", [](const FakeCamera& f) {
        EXPECT_EQ(f.openedOn, f.closedOn);
        EXPECT_NE(f.openedOn, std::this_thread::get_id());
    });
}

TEST_F(CameraTest, EachLayoutIsDrawnRight) {
    for (const RawLayout layout :
         {RawLayout::Nv12, RawLayout::I420, RawLayout::Yv12, RawLayout::Yuy2, RawLayout::Rgba, RawLayout::MotionJpeg}) {
        SCOPED_TRACE(std::to_underlying(layout));
        FakeCamera camera = small("a");
        camera.device.formats = {{.width = 32, .height = 16, .frameRate = 30}};
        camera.layout = layout;
        fake->plug(std::move(camera));
        run("c = Camera { width = 160, mirrored = false }; root = Column { c }");
        ASSERT_TRUE(until("c.status == 'running'"));
        expectHalves(false, 160, 80);
        run("root = Column {}; c = nil; collectgarbage()");
        ASSERT_TRUE(untilOff("a"));
    }
}

TEST_F(CameraTest, MirrorsUnlessTheCameraLooksAway) {
    fake->plug(small("back", Facing::Back));
    fake->plug(small("front", Facing::Front));
    run("c = Camera { 'back', width = 160 }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running' and c.currentDevice == 'back'"));
    expectHalves(false);
    run("c.mirrored = true");
    expectHalves(true);
    run("c.mirrored = 'auto'; c.device = 'front'");
    ASSERT_TRUE(until("c.status == 'running' and c.currentDevice == 'front'"));
    expectHalves(true);
    run("c.mirrored = false");
    expectHalves(false);
    EXPECT_TRUE(untilOff("back")); // switched, not both
}

TEST_F(CameraTest, IsLaidOutAsAVideoIs) {
    fake->plug(small("a"));
    // Its own size, before and with a picture; an asked size before it.
    run(R"(c = Camera { mirrored = false, fillMode = "crop", width = 60, height = 120 }
           root = Column { c })");
    ASSERT_TRUE(until("c.status == 'running'"));
    frames(2);
    // 16:12 in 60 x 120: covered, 50 of 160 dp on each side cut off.
    EXPECT_NEAR(red(10, 60), leftLuma, 3);
    EXPECT_NEAR(red(50, 60), rightLuma, 3);
    EXPECT_NEAR(red(10, 5), leftLuma, 3);
    run("c.fillMode = 'fit'");
    frames(2);
    EXPECT_NEAR(red(10, 60), leftLuma, 3);
    EXPECT_EQ(red(10, 5), red(200, 200)); // the window behind it
    run("c.fillMode = 'stretch'");
    frames(2);
    EXPECT_NEAR(red(10, 5), leftLuma, 3);
}

TEST_F(CameraTest, APictureTurnedByTheCameraIsShownUpright) {
    FakeCamera camera = small("a", Facing::Back);
    camera.rotation = video::Rotation::Clockwise90;
    fake->plug(std::move(camera));
    run("c = Camera { height = 160 }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    check("c.videoWidth == 12 and c.videoHeight == 16");
    frames(2);
    EXPECT_NEAR(red(60, 30), leftLuma, 3); // the left half is on top now
    EXPECT_NEAR(red(60, 130), rightLuma, 3);
}

TEST_F(CameraTest, ATurnedPictureIsMirroredAsItIsSeen) {
    FakeCamera camera = small("a", Facing::Front);
    camera.rotation = video::Rotation::Clockwise90;
    fake->plug(std::move(camera));
    run("c = Camera { 'front', height = 160 }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    frames(2);
    EXPECT_NEAR(red(60, 30), leftLuma, 3); // upright first, then left and right swapped: the top stays the top
    EXPECT_NEAR(red(60, 130), rightLuma, 3);
}

TEST_F(CameraTest, WithoutAPictureItIsAnEmptyBox) {
    fake->holdList(true);
    run("c = Camera { width = 160, resolution = { width = 1600, height = 800 } }; root = Column { c }");
    frames(3);
    check("c.status == 'starting'");
    const int box = red(80, 40);
    EXPECT_NE(box, red(80, 90)); // half as high as wide, as the resolution asked for
    fake->holdList(false);
    ASSERT_TRUE(until("c.status == 'missing'"));
    frame();
    EXPECT_EQ(red(80, 40), box);
}

// ---- photos

// By the CPU and by the renderer's shader, whose planes the photo converts itself.
class CameraPhotoTest : public CameraTest, public ::testing::WithParamInterface<bool> {};
INSTANTIATE_TEST_SUITE_P(Converted, CameraPhotoTest, ::testing::Bool(),
                         [](const auto& test) { return test.param ? "ByTheShader" : "ByTheCamera"; });

TEST_P(CameraPhotoTest, APhotoIsUprightAndMirroredAsItIsShown) {
    std::optional<test::FakeShaderPictures> renderer;
    if (GetParam()) renderer.emplace();
    struct Turned {
        video::Rotation rotation;
        std::array<int, 4> quarters;
    };
    constexpr int l = leftLuma, r = rightLuma, c = cornerLuma;
    for (const Turned& t :
         {Turned{video::Rotation::None, {c, r, l, r}}, Turned{video::Rotation::Clockwise90, {l, c, r, r}},
          Turned{video::Rotation::Clockwise180, {r, l, r, c}}, Turned{video::Rotation::Clockwise270, {r, r, c, l}}})
        for (const Facing facing : {Facing::Front, Facing::Back}) {
            const bool front = facing == Facing::Front;
            SCOPED_TRACE(std::format("turn {}, {}", std::to_underlying(t.rotation), front ? "front" : "back"));
            FakeCamera camera = small("a", facing);
            camera.rotation = t.rotation;
            camera.marked = true;
            fake->plug(std::move(camera));
            // Neither the box nor what is cut off counts.
            run("c = Camera { width = 30, height = 90, fillMode = 'crop' }; root = Column { c }");
            ASSERT_TRUE(until("c.status == 'running'"));
            frames(2);
            const auto& q = t.quarters;
            const std::array<int, 4> swapped{q[1], q[0], q[3], q[2]};
            const bool upright = t.rotation == video::Rotation::None || t.rotation == video::Rotation::Clockwise180;
            const auto expectPhoto = [&](std::string_view options, bool mirrored) {
                SCOPED_TRACE(options);
                capture(options);
                ASSERT_TRUE(until("got"));
                const DecodedImage image = photo();
                ASSERT_TRUE(image.ok()) << image.error;
                EXPECT_EQ(image.width, upright ? 16 : 12);
                EXPECT_EQ(image.height, upright ? 12 : 16);
                check("got.width == c.videoWidth and got.height == c.videoHeight");
                expectNear(quarters(image), mirrored ? swapped : q);
            };
            expectPhoto("", front);
            expectPhoto("{}", front);
            expectPhoto("{ mirrored = false }", false);
            expectPhoto("{ mirrored = true }", true);
            run(front ? "c.mirrored = false" : "c.mirrored = true");
            expectPhoto("", !front);
            run("root = Column {}; c = nil; got = nil; collectgarbage()");
            ASSERT_TRUE(untilOff("a"));
        }
}

TEST_F(CameraTest, APhotoCanBeTakenAsSoonAsItRuns) {
    fake->plug(small("a", Facing::Back));
    run(R"(c = Camera { width = 160, onStatusChanged = function(self, status)
               if status ~= 'running' then return end
               self:capture():next(function(p) got = p end, function(e) failed = tostring(e) end)
           end }
           root = Column { c })"); // before the frame that shows the first picture
    ASSERT_TRUE(until("got or failed"));
    check("failed == nil and got.width == 16 and got.height == 12");
    expectNear(quarters(photo()), {leftLuma, rightLuma, leftLuma, rightLuma});
}

TEST_F(CameraTest, APhotoOutlivesTheCamera) {
    fake->plug(small("a", Facing::Back));
    run("c = Camera { width = 160 }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    capture();
    run("c.active = false"); // before it is made: the picture was copied
    ASSERT_TRUE(until("got and c.status == 'off'"));
    ASSERT_TRUE(untilOff("a"));
    fake->unplug("a");
    run("c = nil; i = Image { got.source, width = 160, height = 120 }; root = Column { i }; collectgarbage()");
    ASSERT_TRUE(until("i.status == 'ready'"));
    expectHalves(false);
    expectNear(quarters(photo()), {leftLuma, rightLuma, leftLuma, rightLuma});
    run("root = Column {}; i = nil; got = nil; collectgarbage(); collectgarbage()");
    EXPECT_EQ(video::heldPictureBytes(), 0u);
}

TEST_F(CameraTest, APhotoOfAPictureThatChangesItsSizeIsOneOfThem) {
    FakeCamera camera = small("a", Facing::Back);
    camera.device.formats = {{16, 12, 30}, {32, 24, 30}};
    fake->plug(std::move(camera));
    run("c = Camera { width = 160, resolution = { width = 16, height = 12 } }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    // While the camera gives others by itself, a photo in each frame.
    run("sizes = {}");
    for (int i = 0; i < 40; ++i) {
        if (i == 10) fake->with("a", [](FakeCamera& f) { f.becomes = Format{16, 8, 30}; });
        run("c:capture():next(function(p) sizes[p.width .. 'x' .. p.height] = true end, "
            "function(e) failed = tostring(e) end)");
        frame();
    }
    ASSERT_TRUE(until("sizes['16x12'] and sizes['16x8']"));
    check("failed == nil");
    fake->with("a", [](FakeCamera& f) { f.becomes.reset(); });
    // Another format turns it off and on: meanwhile there is none, and then one of the new size.
    run("c.resolution = { width = 32, height = 24 }; sizes = {}; failed = nil");
    ASSERT_TRUE(until(
        [&] {
            run("c:capture():next(function(p) sizes[p.width .. 'x' .. p.height] = true end, "
                "function(e) failed = tostring(e) end)");
            return holds("sizes['32x24']");
        },
        "a photo of the new size"));
    check("failed == 'Camera:capture: there is no picture yet'");
    run("for size in pairs(sizes) do assert(size == '32x24' or size == '16x12' or size == '16x8', size) end");
}

TEST_F(CameraTest, WithoutAPictureAPhotoSaysWhy) {
    run("c = Camera { width = 160, onError = function() end }; root = Column {}");
    frames(2);
    expectNoPhoto("the camera is off, as it is only on while the element is seen");
    fake->holdList(true);
    run("root = Column { c }");
    ASSERT_TRUE(until("c.status == 'starting'"));
    expectNoPhoto("there is no picture yet");
    fake->holdList(false);
    ASSERT_TRUE(until("c.status == 'missing'"));
    expectNoPhoto("there is no camera");
    FakeCamera camera = small("a");
    camera.refuses = Problem::Busy;
    fake->plug(std::move(camera));
    ASSERT_TRUE(until("c.status == 'busy'"));
    expectNoPhoto("another app uses the camera");
    fake->with("a", [](FakeCamera& f) { f.refuses.reset(); });
    m_h.advanceTime(3);
    ASSERT_TRUE(until("c.status == 'running'"));
    run("c.device = 'other'"); // until the next frame looks for it
    expectNoPhoto("there is no picture yet");
    ASSERT_TRUE(until("c.status == 'missing'"));
    expectNoPhoto("there is no camera \\'other\\'");
    run("c.device = 'a'");
    ASSERT_TRUE(until("c.status == 'running'"));
    setForeground(false);
    expectNoPhoto("the camera is off while the app is in the background");
    setForeground(true);
    ASSERT_TRUE(until("c.status == 'running'"));
    run("c.active = false");
    expectNoPhoto("the camera is off (active = false)");
    run("c.active = true");
    ASSERT_TRUE(until("c.status == 'running'"));
    run("root.visible = false");
    ASSERT_TRUE(until("c.status == 'off'"));
    expectNoPhoto("the camera is off, as it is only on while the element is seen");
    run("root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    fake->with("a", [](FakeCamera& f) { f.fails = Problem::Failed; });
    ASSERT_TRUE(until("c.status == 'error'"));
    expectNoPhoto("the camera failed");
}

TEST_F(CameraTest, APhotoWithoutThePermissionSaysSo) {
    fake->plug(small("a"));
    allow(permissions::Status::Denied);
    run("c = Camera { width = 160 }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'denied'"));
    expectNoPhoto("the camera isn\\'t allowed");
    setBackend(std::make_unique<BrowserBackend>(browser));
    allow(permissions::Status::Granted);
    ASSERT_TRUE(until("c.status == 'asking'"));
    expectNoPhoto("the user is still being asked for the camera");
}

TEST_F(CameraTest, ATerminalTakesNoPhoto) {
    fake->plug(small("a"));
    m_h.renderer().setCharacters(true);
    run("c = Camera { alt = 'The camera' }; root = Column { c }");
    frames(3);
    expectNoPhoto("a terminal shows no camera");
}

TEST_F(CameraTest, AWrongPhotoOptionIsNamed) {
    fake->plug(small("a"));
    run("c = Camera { width = 160 }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    const auto problem = [&](std::string_view options) { return m_h.run(std::format("c:capture({})", options)); };
    EXPECT_NE(problem("{ mirrored = 'auto' }")
                  .find("bad argument #1 to 'Camera:capture' (CameraCaptureOptions.mirrored: "
                        "true or false expected, got string \"auto\")"),
              std::string::npos)
        << problem("{ mirrored = 'auto' }");
    EXPECT_NE(problem("{ mirrored = 1 }").find("true or false expected, got number"), std::string::npos);
    EXPECT_NE(problem("false").find("CameraCaptureOptions expected, got boolean"), std::string::npos)
        << problem("false");
}

// ---- a recording, without the feature that makes them (its own tests: features/recording)

TEST_F(CameraTest, RecordingWithoutItsFeatureSaysSo) {
    fake->plug(small("a"));
    run("c = Camera { width = 160 }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    for (const std::string_view call : {"record", "stopRecording"}) {
        SCOPED_TRACE(call);
        run(std::format("ok, failed = pcall(function() c:{}('C:/a.mp4') end)", call));
        // At the caller's line, as the error of any name of a feature that isn't linked.
        check(
            std::format("not ok and failed:match('^[^:]+:%d+: Camera:{}: the recording feature isn\\'t linked in this "
                        "program: add it to the program\\'s FEATURES')",
                        call));
        check("failed:find('FEATURES recording', 1, true) and not failed:find('camera.lua', 1, true)");
    }
    check("c.recording == nil and c.recordedTime == nil"); // what isn't there isn't false
    check("c.status == 'running'");
}

// ---- which camera, which format

TEST_F(CameraTest, TakesTheFormatAskedFor) {
    FakeCamera camera = small("a");
    camera.device.formats = {{16, 12, 30}, {32, 24, 30}, {64, 48, 10}};
    fake->plug(std::move(camera));
    const auto format = [&] { return fake->with("a", [](const FakeCamera& f) { return f.format; }); };
    run("c = Camera {}; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    EXPECT_EQ(format(), (Format{32, 24, 30}));
    run("c.resolution = { width = 60, height = 50 }");
    ASSERT_TRUE(until("c.videoWidth == 64"));
    check("c.videoFrameRate == 10 and c.status == 'running'");
    // The same format in other words doesn't turn it off and on.
    const int opened = fake->with("a", [](const FakeCamera& f) { return f.opened; });
    run("c.resolution = { width = 64, height = 48 }; c.frameRate = 30");
    frames(10);
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.opened; }), opened);
    run("c.resolution = 'auto'; c.frameRate = 'auto'");
    ASSERT_TRUE(until("c.videoWidth == 32"));
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.most; }), 1); // never open twice
}

TEST_F(CameraTest, AWrongMirroredIsNamedAndNotTrue) {
    fake->plug(small("back", Facing::Back)); // not mirrored by itself
    run("c = Camera { 'back', width = 160, mirrored = 'atuo' }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    ASSERT_FALSE(luaui::errors().empty());
    EXPECT_NE(luaui::errors().front().find(R"(Camera.mirrored: "auto", true or false expected, got string "atuo")"),
              std::string::npos)
        << luaui::errors().front();
    expectHalves(false);
    luaui::clearErrors();
    run("c.mirrored = 1");
    m_h.renderFrame("root");
    ASSERT_FALSE(luaui::errors().empty());
    EXPECT_NE(luaui::errors().front().find(R"("auto", true or false expected, got number)"), std::string::npos)
        << luaui::errors().front();
    expectHalves(false);
    run("c.mirrored = true");
    luaui::clearErrors();
    expectHalves(true);
}

TEST_F(CameraTest, WrongValuesAreErrors) {
    for (const std::string_view props : {"resolution = 'large'", "resolution = 'atuo'", "resolution = 720",
                                         "frameRate = 'fast'", "frameRate = 'atuo'", "fillMode = 'zoom'"}) {
        run(std::format("ok = pcall(function() c = Camera {{ {} }}; root = Column {{ c }} end)", props));
        m_h.renderFrame("root");
        EXPECT_TRUE(!luaui::errors().empty() || holds("not ok")) << props;
        luaui::clearErrors();
        run("root = Column {}");
    }
}

TEST_F(CameraTest, FollowsAPictureThatChangesItsSize) {
    fake->plug(small("a"));
    run("c = Camera { width = 160 }; root = Column { c }");
    ASSERT_TRUE(until("c.videoHeight == 12"));
    fake->with("a", [](FakeCamera& f) { f.becomes = Format{16, 8, 30}; });
    ASSERT_TRUE(until("c.videoHeight == 8"));
    expectHalves(true, 160, 80);
}

TEST_F(CameraTest, SeveralShowOneCameraThatIsOnOnce) {
    FakeCamera camera = small("a");
    camera.device.formats = {{16, 12, 30}, {32, 24, 30}};
    fake->plug(std::move(camera));
    run(R"(c = Camera { width = 80, mirrored = false, resolution = { width = 16, height = 12 } }
           d = Camera { "a", width = 80, mirrored = false, resolution = { width = 32, height = 24 } }
           root = Column { spacing = 0, padding = 0, c, d })");
    ASSERT_TRUE(until("c.status == 'running' and d.status == 'running'"));
    frames(2);
    check("c.videoWidth == 16 and d.videoWidth == 16"); // the first's
    for (const float y : {30.0f, 90.0f}) {
        EXPECT_NEAR(red(20, y), leftLuma, 3);
        EXPECT_NEAR(red(60, y), rightLuma, 3);
    }
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.opened; }), 1);
    run("c.active = false"); // the other's wish now
    ASSERT_TRUE(until("d.videoWidth == 32"));
    check("c.status == 'off' and d.status == 'running'");
    run("d.active = false");
    ASSERT_TRUE(untilOff("a"));
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.most; }), 1);
}

// ---- when it is off

TEST_F(CameraTest, IsOffWheneverItIsNotSeen) {
    fake->plug(small("a"));
    run("c = Camera { width = 160 }; box = Column { c }; other = Column {}; root = Column { box }");
    ASSERT_TRUE(until("c.status == 'running'"));
    const auto offThenOn = [&](std::string_view how, std::string_view back) {
        SCOPED_TRACE(how);
        run(how);
        ASSERT_TRUE(untilOff("a"));
        frame();
        check("c.status == 'off' and c.currentDevice == '' and c.videoWidth == 0");
        EXPECT_EQ(camerasOn(), 0u);
        EXPECT_EQ(video::screenHolds(), 0);
        run(back);
        ASSERT_TRUE(until("c.status == 'running'"));
    };
    offThenOn("c.active = false", "c.active = true");
    offThenOn("c.visible = false", "c.visible = true");
    offThenOn("box.visible = false", "box.visible = true"); // a hidden page
    offThenOn("root = other", "root = Column { box }");     // out of the tree
}

TEST_F(CameraTest, IsOffWhenScrolledAway) {
    fake->plug(small("a"));
    run(R"(c = Camera { width = 160 }
           view = ScrollView { width = 300, height = 200, Column { c, Column { width = 10, height = 2000 } } }
           root = Column { view })");
    ASSERT_TRUE(until("c.status == 'running'"));
    run("view:scrollTo(nil, 1500)");
    ASSERT_TRUE(until("c.status == 'off'"));
    ASSERT_TRUE(untilOff("a"));
    run("view:scrollTo(nil, 0)");
    ASSERT_TRUE(until("c.status == 'running'"));
}

TEST_F(CameraTest, IsOffInTheBackground) {
    fake->plug(small("a"));
    run("c = Camera {}; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    setForeground(false); // no frame comes there any more
    EXPECT_EQ(camerasOn(), 0u);
    ASSERT_TRUE(untilOff("a"));
    frame();
    check("c.status == 'off'");
    setForeground(true);
    ASSERT_TRUE(until("c.status == 'running'"));
}

TEST_F(CameraTest, IsOffInAMinimizedWindow) {
    // As the Engine does there: no frame is rendered, and a tick runs when something asked for one.
    const auto minimized = [&] {
        for (int i = 0; i < 200 && secondsUntilFrame() < 1; ++i) {
            m_h.advanceTime(std::max(secondsUntilFrame(), 0.0));
            beginFrameRequests();
            run("ui.__tick()");
            std::this_thread::sleep_for(std::chrono::microseconds{300});
            runPosted();
        }
    };
    fake->plug(small("a"));
    run("c = Camera {}; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    fake->with("a", [](FakeCamera& f) { f.stalls = true; }); // not even a new picture wakes the app
    frames(2);
    minimized();
    check("c.status == 'off'");
    EXPECT_EQ(camerasOn(), 0u);
    fake->with("a", [](FakeCamera& f) { f.stalls = false; });
    ASSERT_TRUE(until("c.status == 'running'"));                                 // restored
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.opened; }), 2); // off in between
    // One that is plugged in meanwhile isn't turned on.
    fake->unplug("a");
    ASSERT_TRUE(until("c.status == 'missing'"));
    fake->plug(small("b"));
    while (devices()->empty()) {
        std::this_thread::yield();
        runPosted();
    }
    minimized();
    EXPECT_EQ(fake->with("b", [](const FakeCamera& f) { return f.opened; }), 0);
    ASSERT_TRUE(until("c.status == 'running'"));
}

TEST_F(CameraTest, IsNeverOnInATerminal) {
    fake->plug(small("a"));
    m_h.renderer().setCharacters(true);
    run("c = Camera { alt = 'The camera' }; root = Column { c }");
    frames(20);
    check("c.status == 'off'");
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.opened; }), 0);
    EXPECT_EQ(fake->listings(), 0);
}

TEST_F(CameraTest, AReloadTurnsItOffAndTheNewScriptOn) {
    fake->plug(small("a"));
    run("c = Camera {}; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    ASSERT_EQ(m_h.reload("told = {}; c = Camera {}; root = Column { c }"), "");
    allow(permissions::Status::Granted);
    ASSERT_TRUE(until("c.status == 'running'"));
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.most; }), 1);
}

// ---- the permission

TEST_F(CameraTest, AsksOnceForThePermission) {
    fake->plug(small("a"));
    // A device whose dialog stays up until the test closes it.
    int dialogs = 0;
    auto status = permissions::Status::Prompt;
    permissions::clearInjected();
    permissions::setBackend(permissions::Backend{.query = [&](std::string_view) { return status; },
                                                 .request = [&](std::string_view) { return ++dialogs, true; },
                                                 .openSettings = [](std::optional<std::string_view>) { return false; },
                                                 .dialogPending = {}});
    const auto answer = [&](permissions::Status s) {
        status = s;
        permissions::dialogClosed();
    };
    run(R"(c = Camera { onError = function(self, m) told[#told + 1] = self.status end }
           c.width = 160; d = Camera { width = 160 }; root = Column { c, d })");
    ASSERT_TRUE(until("c.status == 'asking' and d.status == 'asking'"));
    frames(20);
    EXPECT_EQ(dialogs, 1);
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.opened; }), 0);
    // Not now: it may be asked again, but not by itself.
    answer(permissions::Status::Prompt);
    ASSERT_TRUE(until("c.status == 'denied'"));
    frames(20);
    check("#told == 1 and told[1] == 'denied'");
    EXPECT_EQ(dialogs, 1);
    // Switched on again: the user wants it.
    run("c.active = false; d.active = false");
    frames(3);
    run("c.active = true");
    ASSERT_TRUE(until("c.status == 'asking'"));
    EXPECT_EQ(dialogs, 2);
    answer(permissions::Status::Prompt);
    ASSERT_TRUE(until("c.status == 'denied'"));
    // The app asks.
    run("requestPermission('camera')");
    EXPECT_EQ(dialogs, 3);
    answer(permissions::Status::Granted);
    ASSERT_TRUE(until("c.status == 'running'"));
    EXPECT_EQ(dialogs, 3);
    // Taken away in the settings.
    status = permissions::Status::Blocked;
    permissions::invalidate();
    ASSERT_TRUE(until("c.status == 'denied'"));
    ASSERT_TRUE(untilOff("a"));
}

TEST_F(CameraTest, APermissionTheAppDoesNotDeclareIsAnError) {
    fake->plug(small("a"));
    permissions::setDeclared(std::vector<std::string>{"microphone"});
    run("c = Camera { onError = function(self, m) told[#told + 1] = m end }; root = Column { c }");
    EXPECT_TRUE(until("c.status == 'error'"));
    check("told[1]:find(\"permission 'camera' isn't declared\", 1, true)");
    permissions::setDeclared(std::nullopt);
}

TEST_F(CameraTest, ASystemThatAsksItselfWhenACameraIsOpenedIsWaitedFor) {
    // As a browser: the camera is opened, and its user is asked then.
    Stream::State& state = asked();
    struct Asking final : Stream {
        [[nodiscard]] State state() const override { return asked(); }
        video::MovingPicture present(int) override { return {}; }
        [[nodiscard]] std::expected<video::ShownPicture, std::string> capture() const override {
            return std::unexpected{std::string{video::noPictureYet}};
        }
    };
    struct Browser final : Backend {
        void watch(std::function<void(std::vector<Device>)> found) override { found({{.id = "a"}}); }
        std::unique_ptr<Stream> open(const Device&, const Wish&) override { return std::make_unique<Asking>(); }
        void shutdown() override {}
    };
    state = {.status = Stream::Status::Asking};
    setBackend(std::make_unique<Browser>());
    run("c = Camera { onError = function(self, m) told[#told + 1] = m end }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'asking'"));
    m_h.advanceTime(60);
    frames(3);
    check("c.status == 'asking'");
    state = {.status = Stream::Status::Starting};
    frames(3);
    check("c.status == 'starting'"); // from now on it has the time others have
    state = {.status = Stream::Status::Failed, .failure = {.problem = Problem::Denied, .message = "no"}};
    ASSERT_TRUE(until("c.status == 'denied'"));
    m_h.advanceTime(60);
    frames(3);
    check("c.status == 'denied' and #told == 1"); // not asked again by itself
}

TEST_F(CameraTest, ACameraNamedOnceItIsAllowedStaysOn) {
    setBackend(std::make_unique<BrowserBackend>(browser));
    run(R"(c = Camera { width = 80, onStatusChanged = function(self, s) told[#told + 1] = s end }
           d = Camera { width = 80 }; root = Column { c, d })");
    ASSERT_TRUE(until("c.status == 'asking' and d.status == 'asking'"));
    check("cameras()[1].name == 'Camera 1' and c.currentDevice == 'default'");
    browser.allow({{.id = "other", .name = "Other"}, {.id = "real", .name = "Real"}});
    ASSERT_TRUE(until("c.status == 'running' and d.status == 'running'"));
    frames(5);
    check("c.currentDevice == 'real' and d.currentDevice == 'real' and cameras()[2].name == 'Real'");
    EXPECT_EQ(browser.opened.size(), 1u); // the user isn't asked again
    // One that is wanted by its id now shares it.
    run("e = Camera { 'real', width = 80 }; root = Column { c, d, e }");
    ASSERT_TRUE(until("e.status == 'running'"));
    EXPECT_EQ(browser.opened.size(), 1u);
    // On again after the background: the one it was.
    setForeground(false);
    EXPECT_EQ(browser.on, 0);
    setForeground(true);
    ASSERT_TRUE(until("c.status == 'running' and c.currentDevice == 'real'"));
    ASSERT_EQ(browser.opened.size(), 2u);
    EXPECT_EQ(browser.opened.back().id, "real");
    check("table.concat(told, ' ') == 'asking running'");
}

TEST_F(CameraTest, FrontAndBackAreToldApartOnceTheyAreKnown) {
    setBackend(std::make_unique<BrowserBackend>(browser));
    run("c = Camera { 'back', width = 80 }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'asking'"));
    EXPECT_EQ(browser.opened.back().facing, Facing::Back); // what to ask the browser for
    run("d = Camera { 'front', width = 80 }; root = Column { c, d }");
    ASSERT_TRUE(until("d.status == 'asking'"));
    EXPECT_EQ(browser.opened.size(), 1u);
    browser.allow({{.id = "selfie", .facing = Facing::Front}, {.id = "real", .facing = Facing::Back}});
    ASSERT_TRUE(until("d.currentDevice == 'selfie' and d.status == 'running'"));
    check("c.currentDevice == 'real' and c.status == 'running'");
    ASSERT_EQ(browser.opened.size(), 2u);
    EXPECT_EQ(browser.opened.back().id, "selfie");
    EXPECT_EQ(browser.on, 2);
}

TEST_F(CameraTest, ACameraWithoutFormatsIsOpenedAgainForAnotherWish) {
    browser.list = {{.id = "real", .name = "Real"}};
    browser.status = Stream::Status::Running;
    setBackend(std::make_unique<BrowserBackend>(browser));
    run("c = Camera { resolution = { width = 640, height = 480 } }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    run("c.resolution = { width = 1280, height = 720 }");
    ASSERT_TRUE(until([&] { return browser.opened.size() == 2; }, "opened again"));
    EXPECT_EQ(browser.wishes.back(), (Wish{.width = 1280, .height = 720}));
    EXPECT_EQ(browser.on, 1);
    run("c.resolution = { width = 1280, height = 720 }"); // the same
    frames(5);
    EXPECT_EQ(browser.opened.size(), 2u);
    check("c.status == 'running'");
}

// ---- what goes wrong

TEST_F(CameraTest, ABusyCameraIsTriedAgain) {
    FakeCamera camera = small("a");
    camera.refuses = Problem::Busy;
    fake->plug(std::move(camera));
    const auto opened = [&] { return fake->with("a", [](const FakeCamera& f) { return f.opened; }); };
    run("c = Camera { onError = function(self, m) told[#told + 1] = m end }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'busy'"));
    check("told[1] == 'another app uses the camera' and c.currentDevice == ''");
    frames(5);
    EXPECT_EQ(opened(), 1); // not in each frame
    m_h.advanceTime(3);
    ASSERT_TRUE(until([&] { return opened() == 2; }, "tried again"));
    frames(10);
    check("c.status == 'busy' and #told == 1"); // and told once
    fake->with("a", [](FakeCamera& f) { f.refuses.reset(); });
    m_h.advanceTime(3);
    ASSERT_TRUE(until("c.status == 'running'"));
}

TEST_F(CameraTest, AnUnpluggedCameraComesBack) {
    fake->plug(small("a"));
    run("c = Camera { width = 160, onError = function(self, m) told[#told + 1] = self.status end }; root = Column { c "
        "}");
    ASSERT_TRUE(until("c.status == 'running'"));
    fake->unplug("a");
    ASSERT_TRUE(until("c.status == 'missing'"));
    check("#told == 1 and c.currentDevice == '' and c.videoWidth == 0");
    ASSERT_TRUE(untilOff("a"));
    frames(5);
    check("#told == 1");
    fake->plug(small("a"));
    ASSERT_TRUE(until("c.status == 'running'")); // at once, without the clock
}

TEST_F(CameraTest, WithoutOneItWaitsForOne) {
    run("c = Camera {}; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'missing'"));
    fake->plug(small("a"));
    ASSERT_TRUE(until("c.status == 'running'"));
    // One that comes later doesn't take over, but takes its place.
    fake->plug(small("b"));
    ASSERT_TRUE(until("#cameras() == 2"));
    frames(5);
    check("c.currentDevice == 'a'");
    fake->unplug("a");
    ASSERT_TRUE(until("c.status == 'running' and c.currentDevice == 'b'"));
}

TEST_F(CameraTest, AnotherErrorIsAScriptErrorWithoutAHandler) {
    FakeCamera camera = small("a");
    fake->plug(std::move(camera));
    run("c = Camera {}; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    fake->with("a", [](FakeCamera& f) { f.fails = Problem::Failed; });
    ASSERT_TRUE(until("c.status == 'error'"));
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors().front().find("Camera: the camera failed"), std::string::npos);
    luaui::clearErrors();
    m_h.advanceTime(10);
    frames(5);
    check("c.status == 'error'"); // for good
    fake->with("a", [](FakeCamera& f) { f.fails.reset(); });
    run("c.active = false");
    frames(2);
    run("c.active = true");
    ASSERT_TRUE(until("c.status == 'running'"));
}

TEST_F(CameraTest, ACameraWithoutPicturesIsAnError) {
    FakeCamera camera = small("a");
    camera.stalls = true;
    fake->plug(std::move(camera));
    run("c = Camera { onError = function(self, m) told[#told + 1] = m end }; root = Column { c }");
    ASSERT_TRUE(until([&] { return fake->on("a") == 1; }, "on"));
    m_h.advanceTime(5);
    frames(3);
    check("c.status == 'starting'"); // slow ones take a while
    m_h.advanceTime(6);
    ASSERT_TRUE(until("c.status == 'error'"));
    check("told[1] == 'the camera gives no pictures'");
    ASSERT_TRUE(untilOff("a"));
}

TEST_F(CameraTest, ASlowCameraIsNotWaitedForWhenItIsTurnedOff) {
    FakeCamera camera = small("a");
    fake->plug(std::move(camera));
    run("c = Camera {}; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    fake->with("a", [](FakeCamera& f) { f.stalls = f.deaf = true; });
    frames(5);
    run("c.active = false");
    frames(3); // would hang here
    check("c.status == 'off'");
    EXPECT_EQ(fake->on("a"), 1); // it still is, in its thread
    run("c.active = true");
    frames(10);
    check("c.status == 'starting'"); // open once: it waits until the one before is done
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.opened; }), 1);
    fake->with("a", [](FakeCamera& f) { f.stalls = f.deaf = false; });
    ASSERT_TRUE(until("c.status == 'running'"));
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.most; }), 1);
}

TEST_F(CameraTest, TheProgramEndsWithACameraOn) {
    fake->plug(small("a"));
    run("c = Camera { onError = function() end }; root = Column { c }");
    ASSERT_TRUE(until("c.status == 'running'"));
    setBackend({}); // as at the program's end
    EXPECT_EQ(fake->on("a"), 0);
    EXPECT_EQ(cameraThreads(), 0u);
}

TEST_F(CameraTest, AndWithOneThatHangs) {
    FakeCamera camera = small("a");
    camera.stalls = camera.deaf = true;
    fake->plug(std::move(camera));
    run("c = Camera {}; root = Column { c }");
    ASSERT_TRUE(until([&] { return fake->on("a") == 1; }, "on"));
    {
        test::LogCapture log;
        setBackend({});
        EXPECT_NE(log.take().find("the camera 'Fake' doesn't end"), std::string::npos);
    }
    EXPECT_EQ(cameraThreads(), 0u);
    fake->with("a", [](FakeCamera& f) { f.stalls = false; }); // its thread ends after all
    while (fake->on("a") != 0)
        std::this_thread::yield();
}

// ---- cameras()

TEST_F(CameraTest, ListsTheCamerasWithoutTurningOneOn) {
    fake->plug(small("a", Facing::Front));
    fake->plug(small("b"));
    fake->holdList(true);
    run("list, known = cameras()");
    check("#list == 0 and not known");
    fake->holdList(false);
    ASSERT_TRUE(until("select(2, cameras())"));
    run("list = cameras()");
    check("#list == 2 and list == cameras()"); // the same table until they change
    check("list[1].id == 'a' and list[1].name == 'Fake' and list[1].facing == 'front' and list[2].facing == 'unknown'");
    check("#list[1].formats == 1 and list[1].formats[1].width == 16 and list[1].formats[1].height == 12");
    check("list[1].formats[1].frameRate == 30");
    EXPECT_EQ(fake->with("a", [](const FakeCamera& f) { return f.opened; }), 0);
}

TEST_F(CameraTest, SaysWhenTheyChange) {
    run("n = 0; stop = onCamerasChanged(function() n = n + 1; count = #cameras() end)");
    ASSERT_TRUE(until("n == 1")); // they are known
    check("count == 0");
    fake->plug(small("a"));
    ASSERT_TRUE(until("n == 2"));
    check("count == 1");
    fake->unplug("a");
    ASSERT_TRUE(until("n == 3"));
    check("count == 0");
    run("stop()");
    fake->plug(small("a"));
    ASSERT_TRUE(until("#cameras() == 1"));
    frames(3);
    check("n == 3");
    EXPECT_NE(m_h.run("onCamerasChanged(5)").find("a function expected"), std::string::npos);
}

TEST_F(CameraTest, ABindingFollowsTheList) {
    run("t = Text { text = function() n = #cameras(); return tostring(n) end }; root = Column { t }");
    fake->plug(small("a"));
    ASSERT_TRUE(until("n == 1"));
}

TEST_F(CameraTest, WithoutABackendThereAreNone) {
    setBackend({});
    run("list, known = cameras(); c = Camera {}; root = Column { c }");
    check("#list == 0 and known");
    ASSERT_TRUE(until("c.status == 'missing'"));
}

TEST_F(CameraTest, IsAFeature) { check("table.concat(features(), ' '):find('camera')"); }
