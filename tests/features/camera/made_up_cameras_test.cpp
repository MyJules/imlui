// Tests for the cameras an app's tests make up (imlui.testing.made_up_cameras), as a script gets them, and that they
// stay the program's whatever its window or the UI tests' runner do about the platform's.
#include <gtest/gtest.h>

import std;

import imlui.features.camera.backend;
import imlui.features.camera.cameras;
import imlui.features.camera.frame_listener;
import imlui.lua.errors;
import imlui.runtime.main_thread;
import imlui.testing.headless_frame;
import imlui.testing.made_up_cameras;
import imlui.types.script_object;
import imlui.types.type_builder;

using namespace imlui;
using imlui::testing::MadeUpCameras;

namespace {

class MadeUpCamerasTest : public ::testing::Test {
protected:
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    ::testing::AssertionResult until(std::string_view condition) {
        for (int i = 0; i < 1000; ++i) {
            if (m_h.run(std::format("assert({})", condition)).empty()) return ::testing::AssertionSuccess();
            std::this_thread::sleep_for(std::chrono::milliseconds{2});
            runPosted();
            m_h.renderFrame("root");
        }
        return ::testing::AssertionFailure() << "never: " << condition;
    }

    std::shared_ptr<MadeUpCameras> m_cameras = std::make_shared<MadeUpCameras>();
    imlui::testing::HeadlessFrame m_h{{.width = 400, .height = 300, .builtins = true, .checkProps = true}};
};

/// A platform with a camera of its own, which no test may see.
class Platform final : public camera::Backend {
public:
    void watch(std::function<void(std::vector<camera::Device>)> found) override { found({{.id = "real"}}); }
    std::unique_ptr<camera::Stream> open(const camera::Device&, const camera::Wish&) override {
        ADD_FAILURE() << "a real camera was turned on";
        return nullptr;
    }
    void shutdown() override {}
};
std::unique_ptr<camera::Backend> platform() { return std::make_unique<Platform>(); }

/// An app's own look at the pictures: how bright the last one was, from 0 to 1.
class Meter final : public ScriptObject {
public:
    static void declare(TypeBuilder<Meter>& type) {
        type.property("listener", &Meter::listener).property("brightness", &Meter::brightness);
    }
    [[nodiscard]] const camera::FrameListener& listener() const { return m_listener; }
    [[nodiscard]] double brightness() const { return m_brightness; }

private:
    std::atomic<double> m_brightness = -1;
    camera::FrameListener m_listener{
        {.perSecond = camera::everyFrame, .frame = [this](const camera::CameraFrame& frame) {
             const auto sum = std::ranges::fold_left(frame.grey, std::uint64_t{0}, std::plus{});
             m_brightness = static_cast<double>(sum) / (255.0 * static_cast<double>(frame.grey.size()));
         }}};
};

} // namespace

TEST_F(MadeUpCamerasTest, AScriptPlugsThemIn) {
    m_h.types().registerSingleton("madeUp", m_cameras);
    run(R"(
        madeUp:plug { id = "lid" }
        madeUp:plug { id = "back", name = "Back camera", facing = "back", maxZoom = 8, hasTorch = true, canFocus = true,
                      canMeter = true, minExposure = -2, maxExposure = 2,
                      formats = { { width = 320, height = 240, frameRate = 60 } } }
        root = Column { Camera { id = "c", "back", width = 160, height = 120, zoom = 2 } })");
    ASSERT_TRUE(until("c.status == 'running' and #cameras() == 2"));
    run(R"(
        assert(cameras()[1].name == "lid" and cameras()[1].formats[1].width == 1280)
        assert(cameras()[2].name == "Back camera" and cameras()[2].facing == "back")
        assert(c.hasTorch and c.canFocus and c.maxZoom == 8)
        assert(c.canMeter and c.minExposure == -2 and c.maxExposure == 2)
        assert(madeUp:isOn("back") and not madeUp:isOn("lid"))
        c.torch = true
        c.exposure = 1
        c:focusAt(40, 90))");
    ASSERT_TRUE(until("madeUp:controls('back').torch and madeUp:controls('back').focus"));
    run(R"(
        local now = madeUp:controls("back")
        assert(now.zoom == 2, now.zoom)
        assert(now.exposure == 1, now.exposure)
        assert(math.abs(now.focus.x - 0.25) < 0.01 and math.abs(now.focus.y - 0.75) < 0.01)
        madeUp:setBusy("lid", true)
        madeUp:unplug("back"))");
    ASSERT_TRUE(until("c.status == 'busy' and not madeUp:isOn('back')")); // the other one, of which no side is known
    run("madeUp:unplug('lid')");
    ASSERT_TRUE(until("c.status == 'missing'"));
}

TEST_F(MadeUpCamerasTest, TakesPhotosOfItsOwn) {
    m_h.types().registerSingleton("madeUp", m_cameras);
    run(R"(
        madeUp:plug { id = "a", hasTorch = true, photoSize = { width = 400, height = 300 },
                      formats = { { width = 32, height = 24, frameRate = 60 } } }
        root = Column { Camera { id = "c", width = 160, height = 120, photoResolution = "full" } })");
    ASSERT_TRUE(until("c.status == 'running'"));
    run("c:capture { flash = 'on' }:next(function(p) photo = p end)");
    ASSERT_TRUE(until("photo"));
    run(R"(
        assert(photo.width == 400 and photo.height == 300)
        local now = madeUp:controls("a")
        assert(now.photos == 1 and now.flashes == 1 and not now.torch)
        assert(not pcall(function() madeUp:plug { id = "b", photoSize = { width = 0, height = 3 } } end)))");
}

// What an app that looks at the pictures itself sees of setDark(): a dark picture, unless the camera's light is on.
TEST_F(MadeUpCamerasTest, ADarkOnesPictureIsDark) {
    m_h.types().registerSingleton("madeUp", m_cameras);
    m_h.types().registerSingleton("meter", std::make_shared<Meter>());
    run(R"(
        madeUp:plug { id = "a", hasTorch = true, formats = { { width = 32, height = 24, frameRate = 60 } } }
        root = Column { Camera { id = "c", width = 160, height = 120, frameListener = meter.listener } })");
    ASSERT_TRUE(until("meter.brightness > 0.4 and meter.brightness < 0.6"));
    run("madeUp:setDark('a', true)");
    ASSERT_TRUE(until("meter.brightness < 0.1"));
    run("c.torch = true");
    ASSERT_TRUE(until("meter.brightness > 0.8"));
    run("c.torch = false");
    ASSERT_TRUE(until("meter.brightness < 0.1"));
    run("madeUp:setDark('a', false)");
    ASSERT_TRUE(until("meter.brightness > 0.4 and meter.brightness < 0.6"));
}

TEST_F(MadeUpCamerasTest, SaysWhatIsWrong) {
    m_h.types().registerSingleton("madeUp", m_cameras);
    run(R"(
        local function fails(why, f)
            local ok, message = pcall(f)
            assert(not ok and tostring(message):find(why, 1, true), message)
        end
        fails("needs an id", function() madeUp:plug {} end)
        fails("needs formats", function() madeUp:plug { id = "a", formats = { { width = 640, height = 480 } } } end)
        fails("a minExposure of at most 0", function() madeUp:plug { id = "a", minExposure = 1, maxExposure = 2 } end)
        for _, name in ipairs { "unplug", "setBusy", "setDark", "isOn", "controls" } do
            fails("no made-up camera 'gone' was plugged in", function() madeUp[name](madeUp, "gone", true) end)
        end)");
}

TEST_F(MadeUpCamerasTest, AreTheProgramsUntilTheyAreGone) {
    m_cameras->plug({.id = "desk"});
    run("root = Column {}");
    camera::usePlatformBackend(&platform); // its window opens
    ASSERT_TRUE(until("#cameras() == 1 and cameras()[1].id == 'desk'"));
    run("ui.native.cameraNone()"); // the UI tests' runner
    ASSERT_TRUE(until("#cameras() == 1 and cameras()[1].id == 'desk'"));

    // The next test's are made before this one's are gone.
    auto next = std::make_shared<MadeUpCameras>();
    m_cameras.reset();
    next->plug({.id = "lid"});
    ASSERT_TRUE(until("#cameras() == 1 and cameras()[1].id == 'lid'"));
    next.reset();
    ASSERT_TRUE(until("#cameras() == 0"));
    camera::usePlatformBackend(&platform);
    ASSERT_TRUE(until("#cameras() == 1 and cameras()[1].id == 'real'"));
    run("ui.native.cameraNone()");
    ASSERT_TRUE(until("#cameras() == 0"));
}
