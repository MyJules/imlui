// Tests for Camera:record() in a program that links the recording feature and not the microphone's: it records without
// sound, and says what to add when it is asked for some. With a made-up camera (imlui.testing.fake_camera) and an encoder
// that notes what it gets (imlui.test.recorder_fakes).
#include <gtest/gtest.h>

import std;

import imlui.app.permissions;
import imlui.features.camera.backend;
import imlui.features.camera.cameras;
import imlui.features.recording.recorder;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.runtime.permissions;
import imlui.test.recorder_fakes;
import imlui.test.temp_dir;
import imlui.testing.fake_camera;
import imlui.testing.headless_frame;

using namespace imlui;
using imlui::testing::FakeCameras;
using imlui::test::FakeEncoders;

namespace {

class SilentRecordingTest : public ::testing::Test {
protected:
    void SetUp() override {
        permissions::reset();
        luaui::clearErrors();
        camera::setBackend(FakeCameras::backend(m_cameras));
        FakeEncoders::use(m_encoders);
        run("root = Column {}");
        ASSERT_TRUE(permissions::inject("camera", permissions::Status::Granted));
        m_cameras->plug(
            {.device = {.id = "a", .name = "Fake", .formats = {{.width = 16, .height = 12, .frameRate = 30}}}});
        run("c = Camera { width = 160 }; root = Column { c }");
        ASSERT_TRUE(until("c.status == 'running'"));
    }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        run("root = Column {}; c = nil; collectgarbage(); collectgarbage()");
        camera::setBackend({});
        recording::shutdownRecordings();
        recording::setEncoderMaker({});
        permissions::reset();
        runPosted();
        clearFrameRequests();
    }
    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), "") << code; }
    ::testing::AssertionResult until(std::string_view condition) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while (std::chrono::steady_clock::now() < end) {
            if (m_h.run(std::format("assert({})", condition)).empty()) return ::testing::AssertionSuccess();
            std::this_thread::sleep_for(std::chrono::microseconds{500});
            runPosted();
            m_h.renderFrame("root");
        }
        return ::testing::AssertionFailure() << "never: " << condition;
    }
    void record(std::string_view options) {
        const std::u8string path = (m_dir.path() / "a.mp4").generic_u8string();
        run(std::format("c:record([[{}]], {}):next(function(v) made = v end, function(e) failed = tostring(e) end)",
                        std::string{path.begin(), path.end()}, options));
    }

    test::TempDir m_dir;
    std::shared_ptr<FakeCameras> m_cameras = std::make_shared<FakeCameras>();
    std::shared_ptr<FakeEncoders> m_encoders = std::make_shared<FakeEncoders>();
    imlui::testing::HeadlessFrame m_h{imlui::testing::HeadlessFrame::Options{
        .width = 400, .height = 300, .builtins = true, .checkProps = true, .textureBackend = true}};
};

} // namespace

TEST_F(SilentRecordingTest, SoundNeedsTheMicrophoneFeature) {
    record("{ microphone = 'default' }");
    ASSERT_TRUE(until("failed"));
    run("assert(failed == 'Camera:record: a recording with sound needs the microphone feature: add it to the app\\'s "
        "FEATURES (imlui_add_app), or leave `microphone` out', failed)");
    run("assert(c.recording == false and c.recordedTime == 0)");
}

TEST_F(SilentRecordingTest, WithoutSoundItRecords) {
    record("nil");
    ASSERT_TRUE(until("c.recording and c.recordedTime > 0"));
    run("c:stopRecording()");
    ASSERT_TRUE(until("made"));
    run("assert(made.ended == 'stopped' and made.format == 'mp4' and made.duration > 0, made.message)");
    EXPECT_EQ(m_encoders->last().plan.channels, 0);
}
