// Tests for the microphones an app's tests make up (imlui.testing.made_up_microphones), as a script gets them, and that
// they stay the program's whatever its window or the UI tests' runner do about the platform's.
#include <gtest/gtest.h>

import std;

import imlui.features.microphone.backend;
import imlui.features.microphone.microphones;
import imlui.features.microphone.sound_sink;
import imlui.lua.errors;
import imlui.runtime.main_thread;
import imlui.testing.headless_frame;
import imlui.testing.made_up_microphones;

using namespace imlui;
using imlui::testing::MadeUpMicrophones;

namespace {

class MadeUpMicrophonesTest : public ::testing::Test {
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

    std::shared_ptr<MadeUpMicrophones> m_microphones = std::make_shared<MadeUpMicrophones>();
    imlui::testing::HeadlessFrame m_h{{.width = 400, .height = 300, .builtins = true, .checkProps = true}};
};

/// A platform with a microphone of its own, which no test may see.
class Platform final : public microphone::MicrophoneBackend {
public:
    void watch(std::function<void(std::vector<microphone::MicrophoneDevice>)> found) override {
        found({{.id = "real"}});
    }
    std::function<void()> open(const std::string&, std::shared_ptr<microphone::SoundSink>) override {
        ADD_FAILURE() << "a real microphone was turned on";
        return {};
    }
    void shutdown() override {}
};
std::unique_ptr<microphone::MicrophoneBackend> platform() { return std::make_unique<Platform>(); }

} // namespace

TEST_F(MadeUpMicrophonesTest, AScriptPlugsThemIn) {
    m_h.types().registerSingleton("madeUp", m_microphones);
    run(R"(
        madeUp:plug { id = "lid" }
        madeUp:plug { id = "headset", name = "Headset", default = true, loudness = 1 }
        root = Column { Microphone { id = "m" } })");
    ASSERT_TRUE(until("m.status == 'running' and m.level > 0.9"));
    run(R"(
        assert(#microphones() == 2 and microphones()[1].name == "lid" and microphones()[2].default)
        assert(m.currentDevice == "headset" and madeUp:isOn("headset") and not madeUp:isOn("lid"))
        madeUp:plug { id = "headset", loudness = 0 })");
    ASSERT_TRUE(until("m.level == 0"));
    run("madeUp:setBusy('lid', true); m.device = 'lid'");
    ASSERT_TRUE(until("m.status == 'busy' and not madeUp:isOn('headset')"));
    run("madeUp:unplug('lid')");
    ASSERT_TRUE(until("m.status == 'missing'"));
    run(R"(
        for _, name in ipairs { "unplug", "setBusy", "isOn" } do
            local ok, message = pcall(function() madeUp[name](madeUp, "gone", true) end)
            assert(not ok and tostring(message):find("no made-up microphone 'gone' was plugged in", 1, true), message)
        end
        assert(not pcall(function() madeUp:plug {} end)))");
}

TEST_F(MadeUpMicrophonesTest, AreTheProgramsUntilTheyAreGone) {
    m_microphones->plug({.id = "desk"});
    run("root = Column {}");
    microphone::usePlatformMicrophones(&platform); // its window opens
    ASSERT_TRUE(until("#microphones() == 1 and microphones()[1].id == 'desk'"));
    run("ui.native.microphoneNone()"); // the UI tests' runner
    ASSERT_TRUE(until("#microphones() == 1 and microphones()[1].id == 'desk'"));

    // The next test's are made before this one's are gone.
    auto next = std::make_shared<MadeUpMicrophones>();
    m_microphones.reset();
    next->plug({.id = "lid"});
    ASSERT_TRUE(until("#microphones() == 1 and microphones()[1].id == 'lid'"));
    next.reset();
    ASSERT_TRUE(until("#microphones() == 0"));
    microphone::usePlatformMicrophones(&platform);
    ASSERT_TRUE(until("#microphones() == 1 and microphones()[1].id == 'real'"));
    run("ui.native.microphoneNone()");
    ASSERT_TRUE(until("#microphones() == 0"));
}
