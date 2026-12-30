// Tests for what an app's tests make go wrong with its recordings (imlui.testing.recording_trouble), with the
// platform's encoder: that a file it leaves has all that was recorded, that it lets go of the recorder, and what
// tests/devices_app/tests/recording_test.lua can't time, a recording that is stopped as its encoder breaks.
#include <gtest/gtest.h>

import std;

import imlui.features.camera.backend;
import imlui.features.camera.cameras;
import imlui.features.recording.platform_encoder;
import imlui.features.recording.recorder;
import imlui.features.recording.whole_mp4;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.test.temp_dir;
import imlui.testing.headless_frame;
import imlui.testing.made_up_cameras;
import imlui.testing.recording_trouble;

using namespace imlui;
using namespace imlui::recording;
using imlui::testing::MadeUpCameras;
using imlui::testing::RecordingTrouble;

namespace {

class RecordingTroubleTest : public ::testing::Test {
protected:
    void SetUp() override {
        if (const std::string why = recorderUnsupported(); !why.empty()) GTEST_SKIP() << why;
        show();
    }
    void show() {
        m_cameras.plug({.id = "a", .formats = {{.width = 320, .height = 240, .frameRate = 30}}});
        m_h.types().registerSingleton("trouble", m_trouble);
        run("c = Camera { width = 160 }; root = Column { c }");
        ASSERT_TRUE(until("c.status == 'running'"));
    }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
        run("root = Column {}; c = nil; collectgarbage(); collectgarbage()");
        waitForRecordings(std::chrono::seconds{10});
        runPosted();
        EXPECT_EQ(recordingThreads(), 0u);
        clearFrameRequests();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    ::testing::AssertionResult until(std::string_view condition) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds{20};
        while (std::chrono::steady_clock::now() < end) {
            if (m_h.run(std::format("assert({})", condition)).empty()) return ::testing::AssertionSuccess();
            std::this_thread::sleep_for(std::chrono::milliseconds{2});
            runPosted();
            m_h.renderFrame("root");
        }
        return ::testing::AssertionFailure() << "never: " << condition;
    }
    void record() {
        const std::u8string path = file().generic_u8string();
        run(std::format("r, failed = nil, nil; c:record([[{}]]):next(function(v) r = v end, "
                        "function(e) failed = tostring(e) end)",
                        std::string{path.begin(), path.end()}));
    }
    [[nodiscard]] std::filesystem::path file() const { return m_dir.path() / "a.mp4"; }

    test::TempDir m_dir;
    MadeUpCameras m_cameras;
    std::shared_ptr<RecordingTrouble> m_trouble = std::make_shared<RecordingTrouble>();
    imlui::testing::HeadlessFrame m_h{{.width = 400, .height = 300, .builtins = true, .checkProps = true}};
};

/// On every system, whose own encoder is left out where it has one.
class RecordingTroubleWithoutEncoderTest : public RecordingTroubleTest {
protected:
    void SetUp() override {
        if (recorderUnsupported().empty())
            setEncoderMaker([](PlatformEncoderOptions) -> MadeEncoder {
                return std::unexpected{std::string{"there is no encoder"}};
            });
        show();
    }
};

} // namespace

TEST_F(RecordingTroubleTest, AfterTheFirstPicturesThereIsAFileWithThem) {
    record();
    ASSERT_TRUE(until("c.recordedTime > 0"));
    run("trouble:setEncoderBroken(true); seen = c.recordedTime");
    ASSERT_TRUE(until("r or failed"));
    run("assert(not failed, failed); assert(r.ended == 'failed' and r.message == 'the encoder failed')");
    run("assert(r.duration > seen and r.size > 0)");
    const std::optional<double> length = lengthOfMp4(file());
    ASSERT_TRUE(length);
    run(std::format("assert(math.abs(r.duration - {}) < 0.05)", *length));
}

TEST_F(RecordingTroubleTest, OneThatIsStoppedThenFailedToo) {
    record();
    ASSERT_TRUE(until("c.recordedTime > 0.3"));
    run("trouble:setEncoderBroken(true); c:stopRecording()");
    ASSERT_TRUE(until("r or failed"));
    run("assert(not failed, failed); assert(r.ended == 'failed' and r.message == 'the encoder failed')");
    EXPECT_GT(lengthOfMp4(file()).value_or(0), 0.3);
}

TEST_F(RecordingTroubleTest, TheLastOneMadeCountsAndItsEndIsTheEnd) {
    auto next = std::make_shared<RecordingTrouble>();
    next->setEncoderBroken(true);
    m_trouble->setEncoderBroken(false); // nobody asks it any more
    record();
    ASSERT_TRUE(until("r or failed"));
    run("assert(failed == 'Camera:record: the encoder failed', failed)");
    EXPECT_TRUE(std::filesystem::is_empty(m_dir.path()));
    next.reset();
    record();
    ASSERT_TRUE(until("c.recordedTime > 0.3"));
    run("c:stopRecording()");
    ASSERT_TRUE(until("r or failed"));
    run("assert(not failed, failed); assert(r.ended == 'stopped' and r.message == '')");
}

TEST_F(RecordingTroubleWithoutEncoderTest, ARecordingSaysWhatIsMissing) {
    const std::string why = recorderUnsupported();
    for (const bool broken : {false, true}) {
        SCOPED_TRACE(broken);
        m_trouble->setEncoderBroken(broken);
        m_trouble->setDiskFull(broken);
        record();
        ASSERT_TRUE(until("r or failed"));
        run(std::format("assert(failed == [[Camera:record: {}]], failed); assert(not c.recording)", why));
        EXPECT_TRUE(std::filesystem::is_empty(m_dir.path()));
    }
}
