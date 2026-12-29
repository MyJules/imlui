// Tests for the Microphone element (imlui.features.microphone.microphone) in scripts and for microphones(), with
// made-up microphones (imlui.testing.fake_microphone) behind the real SoundSink: which one it takes, when it is on, the
// permission, what goes wrong, microphones plugged in and out, the level, and the sound a recorder gets. The system's
// own backend is tried on miniaudio's null device. No test here can reach a real microphone: the system's come only
// with a window.
#include <gtest/gtest.h>

import std;

import imlui.app.permissions;
import imlui.features.audio.capture_clock;
import imlui.features.audio.converter;
import imlui.features.microphone.backend;
import imlui.features.microphone.backends.gui.platform;
import imlui.features.microphone.microphones;
import imlui.features.microphone.sound_sink;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.runtime.permissions;
import imlui.testing.fake_microphone;
import imlui.testing.headless_frame;

using namespace imlui;
using namespace imlui::microphone;
using imlui::audio::CaptureClock;
using imlui::audio::captureNow;
using imlui::testing::FakeMicrophone;
using imlui::testing::FakeMicrophones;

namespace {

FakeMicrophone plain(std::string id, bool isDefault = false) {
    return {.device = {.id = id, .name = "Fake " + id, .isDefault = isDefault}};
}

class MicrophoneTest : public ::testing::Test {
protected:
    void SetUp() override {
        permissions::reset();
        luaui::clearErrors();
        setMicrophoneBackend(FakeMicrophones::backend(m_fake));
        run("root = Column {}; told = {}; words = {}");
        allow(permissions::Status::Granted); // a new Lua state, as the first run() makes, forgets it
    }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
        run("root = Column {}; m = nil; collectgarbage(); collectgarbage()");
        frames(3); // drops what the test still holds
        EXPECT_EQ(microphonesOn(), 0u);
        setMicrophoneBackend({});
        setMicrophonesForeground(true);
        permissions::reset();
        runPosted();
        clearFrameRequests();
    }
    static void allow(permissions::Status status) { ASSERT_TRUE(permissions::inject("microphone", status)); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    /// `m`, whose words and errors are kept.
    void show(std::string_view props = "") {
        run(std::format(R"(m = Microphone {{ {} }}
                           m.onStatusChanged = function(_, s) words[#words + 1] = s end
                           m.onError = function(self, e) told[#told + 1] = self.status .. ": " .. e end
                           root = Column {{ m }})",
                        props));
    }
    bool holds(std::string_view condition) { return m_h.run(std::format("assert({})", condition)).empty(); }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}, status ]] .. tostring(m and m.status) .. ' ' .. "
                                      "table.concat(words, ' ') .. ' ' .. table.concat(told, ' '))",
                                      condition)),
                  "");
    }
    void frame() {
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
        runPosted();
        m_h.renderFrame("root");
    }
    void frames(int n) {
        for (int i = 0; i < n; ++i)
            frame();
    }
    ::testing::AssertionResult until(const std::function<bool()>& condition, std::string_view what) {
        for (int i = 0; i < 2000; ++i) {
            if (condition()) return ::testing::AssertionSuccess();
            frame();
        }
        run("print('status: ' .. tostring(m and m.status))");
        return ::testing::AssertionFailure() << "never: " << what;
    }
    ::testing::AssertionResult until(std::string_view condition) {
        return until([&] { return holds(condition); }, condition);
    }
    ::testing::AssertionResult untilOff(const std::string& id) {
        return until([&] { return m_fake->on(id) == 0; }, id + " off");
    }
    int opened(const std::string& id) {
        return m_fake->with(id, [](const FakeMicrophone& m) { return m.opened; });
    }

    std::shared_ptr<FakeMicrophones> m_fake = std::make_shared<FakeMicrophones>();
    imlui::testing::HeadlessFrame m_h{
        imlui::testing::HeadlessFrame::Options{.width = 400, .height = 300, .builtins = true, .checkProps = true}};
};

} // namespace

// ---- the element

TEST_F(MicrophoneTest, IsOnAndSaysHowLoudItIs) {
    m_fake->plug(plain("a", true));
    show();
    check("m.status == 'off' and m.currentDevice == '' and m.level == 0"); // at once
    ASSERT_TRUE(until("m.status == 'running' and m.level > 0"));
    check("table.concat(words, ' ') == 'starting running' and m.currentDevice == 'a'");
    EXPECT_EQ(microphonesOn(), 1u);
    ASSERT_TRUE(until("math.abs(m.level - 0.9) < 0.01")); // half as loud as can be: 6 dB of 60 under the top
    // It rises at once, and falls slowly.
    m_fake->with("a", [](FakeMicrophone& f) { f.loudness = 1; });
    ASSERT_TRUE(until("m.level > 0.99"));
    m_fake->with("a", [](FakeMicrophone& f) { f.loudness = 0; });
    std::this_thread::sleep_for(std::chrono::milliseconds{30});
    frames(1); // takes the last of it
    m_h.advanceTime(0.5);
    frames(1);
    check("m.level > 0.5 and m.level < 0.75");
    m_h.advanceTime(1.5);
    frames(1);
    check("m.level == 0 and m.status == 'running'");
}

TEST_F(MicrophoneTest, WhileItIsOnTheMeterHasItsFrames) {
    m_fake->plug(plain("a"));
    show();
    ASSERT_TRUE(until("m.status == 'running'"));
    frames(1);
    EXPECT_LE(secondsUntilFrame(), 1.0 / 30 + 1e-6);
    run("m.active = false");
    frames(5);
    EXPECT_GT(secondsUntilFrame(), 1.0);
}

TEST_F(MicrophoneTest, TakesTheDefaultOneOrTheOneNamed) {
    m_fake->plug(plain("a"));
    m_fake->plug(plain("b", true));
    show();
    ASSERT_TRUE(until("m.status == 'running'"));
    check("m.currentDevice == 'b'");
    EXPECT_EQ(opened("a"), 0);
    run("m.device = 'a'");
    ASSERT_TRUE(until("m.status == 'running' and m.currentDevice == 'a'"));
    ASSERT_TRUE(untilOff("b"));
    run("m.device = 'c'");
    ASSERT_TRUE(until("m.status == 'missing'"));
    check("#told == 1 and told[1] == \"missing: there is no microphone 'c'\"");
    ASSERT_TRUE(untilOff("a"));
    show("'a'"); // positional
    ASSERT_TRUE(until("m.status == 'running' and m.currentDevice == 'a'"));
}

TEST_F(MicrophoneTest, SeveralShareOneThatIsOnOnce) {
    m_fake->plug(plain("a", true));
    run("m = Microphone {}; n = Microphone { 'a' }; root = Column { m, n }");
    ASSERT_TRUE(until("m.level > 0 and n.level > 0"));
    check("m.level == n.level");
    EXPECT_EQ(opened("a"), 1);
    run("m.active = false");
    frames(5);
    check("m.status == 'off' and n.status == 'running'");
    EXPECT_EQ(m_fake->on("a"), 1);
    run("n.active = false");
    ASSERT_TRUE(untilOff("a"));
    run("n = nil");
}

// ---- when it is off

TEST_F(MicrophoneTest, IsOffWheneverItIsNotRendered) {
    m_fake->plug(plain("a"));
    run("m = Microphone {}; box = Column { m }; other = Column {}; root = Column { box }");
    ASSERT_TRUE(until("m.status == 'running'"));
    const auto offThenOn = [&](std::string_view how, std::string_view back) {
        SCOPED_TRACE(how);
        run(how);
        ASSERT_TRUE(untilOff("a"));
        frames(1);
        check("m.status == 'off' and m.currentDevice == '' and m.level == 0");
        EXPECT_EQ(microphonesOn(), 0u);
        run(back);
        ASSERT_TRUE(until("m.status == 'running'"));
    };
    offThenOn("m.active = false", "m.active = true");
    offThenOn("box.visible = false", "box.visible = true"); // a hidden page
    offThenOn("root = other", "root = Column { box }");     // out of the tree
}

TEST_F(MicrophoneTest, IsOffInTheBackground) {
    m_fake->plug(plain("a"));
    show();
    ASSERT_TRUE(until("m.status == 'running'"));
    MicrophoneUse recorder{"a"}; // whoever has it
    const auto reader = recorder.listen({});
    setMicrophonesForeground(false); // no frame comes there any more
    EXPECT_EQ(microphonesOn(), 0u);
    ASSERT_TRUE(untilOff("a"));
    frames(1);
    check("m.status == 'off'");
    EXPECT_EQ(recorder.listen({})->read(std::chrono::milliseconds{0}).error().message,
              "the microphone is off while the app is in the background");
    setMicrophonesForeground(true);
    ASSERT_TRUE(until("m.status == 'running'"));
    EXPECT_EQ(m_fake->with("a", [](const FakeMicrophone& f) { return f.most; }), 1);
}

TEST_F(MicrophoneTest, IsOffInAMinimizedWindow) {
    // As the Engine does there: no frame is rendered, and a tick runs when something asked for one.
    m_fake->plug(plain("a"));
    show();
    ASSERT_TRUE(until("m.status == 'running'"));
    for (int i = 0; i < 200 && secondsUntilFrame() < 1; ++i) {
        m_h.advanceTime(std::max(secondsUntilFrame(), 0.0));
        beginFrameRequests();
        run("ui.__tick()");
        runPosted();
    }
    check("m.status == 'off'");
    EXPECT_EQ(microphonesOn(), 0u);
    ASSERT_TRUE(until("m.status == 'running'")); // restored
}

TEST_F(MicrophoneTest, AReloadTurnsItOffAndTheNewScriptOn) {
    m_fake->plug(plain("a"));
    show();
    ASSERT_TRUE(until("m.status == 'running'"));
    ASSERT_EQ(m_h.reload("told = {}; words = {}; m = Microphone {}; root = Column { m }"), "");
    allow(permissions::Status::Granted);
    ASSERT_TRUE(until("m.status == 'running'"));
    EXPECT_EQ(opened("a"), 2);
}

// ---- the permission

TEST_F(MicrophoneTest, AsksOnceForThePermission) {
    m_fake->plug(plain("a"));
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
    show();
    ASSERT_TRUE(until("m.status == 'asking'"));
    frames(20);
    EXPECT_EQ(dialogs, 1);
    EXPECT_EQ(opened("a"), 0);
    // Not now: it may be asked again, but not by itself.
    answer(permissions::Status::Prompt);
    ASSERT_TRUE(until("m.status == 'denied'"));
    frames(20);
    check("#told == 1 and told[1] == \"denied: the microphone isn't allowed\"");
    EXPECT_EQ(dialogs, 1);
    // Switched on again: the user wants it.
    run("m.active = false");
    frames(3);
    run("m.active = true");
    ASSERT_TRUE(until("m.status == 'asking'"));
    EXPECT_EQ(dialogs, 2);
    answer(permissions::Status::Prompt);
    ASSERT_TRUE(until("m.status == 'denied'"));
    // The app asks.
    run("requestPermission('microphone')");
    EXPECT_EQ(dialogs, 3);
    answer(permissions::Status::Granted);
    ASSERT_TRUE(until("m.status == 'running'"));
    // Taken away in the settings.
    status = permissions::Status::Blocked;
    permissions::invalidate();
    ASSERT_TRUE(until("m.status == 'denied'"));
    ASSERT_TRUE(untilOff("a"));
}

TEST_F(MicrophoneTest, APermissionTheAppDoesNotDeclareIsAnError) {
    m_fake->plug(plain("a"));
    permissions::setDeclared(std::vector<std::string>{"camera"});
    show();
    EXPECT_TRUE(until("m.status == 'error'"));
    check("told[1]:find(\"permission 'microphone' isn't declared\", 1, true)");
    permissions::setDeclared(std::nullopt);
}

TEST_F(MicrophoneTest, ASystemThatAsksItselfIsWaitedForAndMayNameAnother) {
    // As a browser: the microphone is opened, its user is asked then, and only after it is known which one it is.
    FakeMicrophone unnamed = plain("default", true);
    unnamed.asks = true;
    unnamed.becomes = "real";
    m_fake->plug(std::move(unnamed));
    show();
    ASSERT_TRUE(until("m.status == 'asking'"));
    m_h.advanceTime(60);
    frames(3);
    check("m.status == 'asking' and m.currentDevice == 'default'");
    m_fake->with("default", [](FakeMicrophone& f) { f.asks = false; });
    // The two come together there: no frame in between.
    std::this_thread::sleep_for(std::chrono::milliseconds{30});
    m_fake->plug(plain("other"));
    m_fake->plug(plain("real", true));
    ASSERT_TRUE(until("m.status == 'running' and m.currentDevice == 'real'"));
    frames(5);
    EXPECT_EQ(opened("default"), 1);
    EXPECT_EQ(opened("real"), 0); // the user isn't asked again
}

// ---- what goes wrong

TEST_F(MicrophoneTest, ABusyOneIsTriedAgain) {
    FakeMicrophone busy = plain("a");
    busy.refuses = MicrophoneProblem::Busy;
    m_fake->plug(std::move(busy));
    show();
    ASSERT_TRUE(until("m.status == 'busy'"));
    check("told[1] == 'busy: another app has the microphone for itself' and m.currentDevice == ''");
    frames(5);
    EXPECT_EQ(opened("a"), 1); // not in each frame
    m_h.advanceTime(3);
    ASSERT_TRUE(until([&] { return opened("a") == 2; }, "tried again"));
    frames(10);
    check("m.status == 'busy' and #told == 1"); // and told once
    m_fake->with("a", [](FakeMicrophone& f) { f.refuses.reset(); });
    m_h.advanceTime(3);
    ASSERT_TRUE(until("m.status == 'running'"));
}

TEST_F(MicrophoneTest, AnUnpluggedOneComesBack) {
    m_fake->plug(plain("a"));
    show();
    ASSERT_TRUE(until("m.status == 'running'"));
    m_fake->unplug("a");
    ASSERT_TRUE(until("m.status == 'missing'"));
    check("#told == 1 and m.currentDevice == '' and m.level == 0");
    ASSERT_TRUE(untilOff("a"));
    m_fake->plug(plain("a"));
    ASSERT_TRUE(until("m.status == 'running'")); // at once, without the clock
}

TEST_F(MicrophoneTest, TheDefaultOneIsKeptUntilItIsUnplugged) {
    show();
    ASSERT_TRUE(until("m.status == 'missing'"));
    check("told[1] == 'missing: there is no microphone'");
    m_fake->plug(plain("a", true));
    ASSERT_TRUE(until("m.status == 'running'"));
    m_fake->plug(plain("a"));
    m_fake->plug(plain("b", true)); // the system's default is another now
    ASSERT_TRUE(until("#microphones() == 2"));
    frames(5);
    check("m.currentDevice == 'a'");
    m_fake->unplug("a");
    ASSERT_TRUE(until("m.status == 'running' and m.currentDevice == 'b'"));
}

TEST_F(MicrophoneTest, WhatTheSystemDeniesIsNotTriedAgainByItself) {
    FakeMicrophone denied = plain("a");
    denied.refuses = MicrophoneProblem::Denied;
    m_fake->plug(std::move(denied));
    show();
    ASSERT_TRUE(until("m.status == 'denied'"));
    check("told[1] == \"denied: the system doesn't allow the microphone\"");
    m_h.advanceTime(60);
    frames(5);
    EXPECT_EQ(opened("a"), 1);
}

TEST_F(MicrophoneTest, AnotherErrorIsAScriptErrorWithoutAHandler) {
    m_fake->plug(plain("a"));
    run("m = Microphone {}; root = Column { m }");
    ASSERT_TRUE(until("m.status == 'running'"));
    m_fake->with("a", [](FakeMicrophone& f) { f.fails = MicrophoneProblem::Failed; });
    ASSERT_TRUE(until("m.status == 'error'"));
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors().front().find("Microphone: the microphone failed"), std::string::npos);
    luaui::clearErrors();
    m_h.advanceTime(10);
    frames(5);
    check("m.status == 'error'"); // for good
    m_fake->with("a", [](FakeMicrophone& f) { f.fails.reset(); });
    run("m.active = false");
    frames(2);
    run("m.active = true");
    ASSERT_TRUE(until("m.status == 'running'"));
}

TEST_F(MicrophoneTest, WithoutABackendThereIsNone) {
    m_fake->plug(plain("a"));
    setMicrophoneBackend({}); // a terminal, a screenshot, IMLUI_MICROPHONE=none
    show();
    ASSERT_TRUE(until("m.status == 'missing'"));
    check("#microphones() == 0 and select(2, microphones())");
    EXPECT_EQ(opened("a"), 0);
}

TEST_F(MicrophoneTest, TheProgramEndsWithOneOn) {
    m_fake->plug(plain("a"));
    show();
    ASSERT_TRUE(until("m.status == 'running'"));
    setMicrophoneBackend({});
    EXPECT_EQ(m_fake->on("a"), 0);
}

// ---- the list

TEST_F(MicrophoneTest, ListsThemWithoutTurningOneOn) {
    m_fake->holdList(true);
    m_fake->plug(plain("a", true));
    run("list, known = microphones()");
    check("#list == 0 and not known");
    run("changes = 0; stop = onMicrophonesChanged(function() changes = changes + 1 end)");
    frames(3);
    check("changes == 0");
    m_fake->holdList(false);
    ASSERT_TRUE(until("changes == 1"));
    check("select(2, microphones()) and #microphones() == 1 and microphones() == microphones()");
    check("microphones()[1].id == 'a' and microphones()[1].name == 'Fake a' and microphones()[1].default == true");
    m_fake->plug(plain("b"));
    ASSERT_TRUE(until("changes == 2"));
    check("#microphones() == 2 and microphones()[2].default == false");
    run("stop()");
    m_fake->unplug("a");
    ASSERT_TRUE(until("#microphones() == 1"));
    frames(3);
    check("changes == 2");
    EXPECT_EQ(opened("a") + opened("b"), 0);
    EXPECT_NE(m_h.run("onMicrophonesChanged(5)").find("onMicrophonesChanged: a function expected, got number"),
              std::string::npos);
}

// ---- its sound, for a recorder

TEST_F(MicrophoneTest, ARecorderGetsAllOfItInOrderOnAThreadOfItsOwn) {
    FakeMicrophone counting = plain("a");
    counting.counts = true;
    m_fake->plug(std::move(counting));
    const double before = captureNow();
    MicrophoneUse use{"a"};
    const auto reader = use.listen({.format = SampleFormat::S16, .channels = 1});
    std::vector<SoundBlock> blocks;
    std::optional<MicrophoneFailure> ended;
    std::thread recorder{[&] {
        for (;;) {
            auto block = reader->read(std::chrono::seconds{5});
            if (!block) {
                ended = block.error();
                return;
            }
            if (!*block) return;
            blocks.push_back(std::move(**block));
        }
    }};
    std::this_thread::sleep_for(std::chrono::milliseconds{700});
    m_fake->unplug("a");
    recorder.join();
    const double after = captureNow();
    ASSERT_TRUE(ended);
    EXPECT_EQ(ended->problem, MicrophoneProblem::Unplugged);
    ASSERT_GT(blocks.size(), 20u);
    std::uint64_t next = 0;
    for (const SoundBlock& block : blocks) {
        ASSERT_EQ(block.frame, next);
        ASSERT_EQ(block.samples.size(), block.frames * 2);
        for (std::size_t i = 0; i < block.frames; ++i) {
            std::int16_t sample = 0;
            std::memcpy(&sample, block.samples.data() + i * 2, 2);
            ASSERT_NEAR(sample, imlui::testing::countedSample(next + i) * 32767, 2) << "frame " << next + i;
        }
        next += block.frames;
    }
    EXPECT_GT(blocks.front().time, before - 0.02);
    EXPECT_LT(blocks.back().time, after);
    // As far apart in time as in samples.
    const double heard = blocks.back().time - blocks.front().time;
    EXPECT_NEAR(heard, static_cast<double>(blocks.back().frame) / 48000, 0.05);
}

TEST_F(MicrophoneTest, ARecorderIsToldWhenItIsTurnedOff) {
    m_fake->plug(plain("a"));
    auto use = std::make_unique<MicrophoneUse>("a");
    const auto reader = use->listen({});
    EXPECT_TRUE(reader->read(std::chrono::seconds{5})->has_value());
    use.reset();
    std::expected<std::optional<SoundBlock>, MicrophoneFailure> last;
    do
        last = reader->read(std::chrono::seconds{5});
    while (last && *last);
    ASSERT_FALSE(last);
    EXPECT_EQ(last.error().message, "the microphone was turned off");
}

// ---- the system's own backend, on a device that is none

#if !defined(__EMSCRIPTEN__)
TEST_F(MicrophoneTest, TheSystemsBackendRunsANullDevice) {
    setMicrophoneBackend(backends::gui::nullMicrophones());
    show();
    ASSERT_TRUE(until("m.status == 'running'"));
    check("#microphones() == 1 and m.currentDevice == 'default' and m.level == 0");
    const std::string id = "default";
    MicrophoneUse use{id};
    EXPECT_GT(use.state().rate, 0);
    const auto reader = use.listen({});
    std::uint64_t next = 0;
    double time = 0;
    for (int i = 0; i < 20; ++i) {
        const auto block = reader->read(std::chrono::seconds{5});
        ASSERT_TRUE(block && *block);
        EXPECT_GE((*block)->frame, next); // the null device's clock is a timer's
        EXPECT_GT((*block)->time, time);
        EXPECT_NEAR((*block)->time, captureNow(), 0.5);
        next = (*block)->frame + (*block)->frames;
        time = (*block)->time;
    }
    // Off and on, and one that isn't there.
    setMicrophonesForeground(false);
    setMicrophonesForeground(true);
    ASSERT_TRUE(until("m.status == 'running'"));
    MicrophoneUse none{"none"};
    ASSERT_TRUE(until([&] { return none.state().status == SoundSink::Status::Failed; }, "refused"));
    EXPECT_EQ(none.state().failure.problem, MicrophoneProblem::Unplugged);
}

TEST_F(MicrophoneTest, TheSystemsBackendEndsWhileItOpens) {
    for (int i = 0; i < 5; ++i) {
        setMicrophoneBackend(backends::gui::nullMicrophones());
        MicrophoneUse use{"default"};
        if (i % 2 != 0) std::this_thread::sleep_for(std::chrono::milliseconds{i * 5});
        setMicrophoneBackend({});
        EXPECT_EQ(use.state().status, SoundSink::Status::Failed);
    }
    setMicrophoneBackend(backends::gui::nullMicrophones()); // never asked for anything
}
#endif

// ---- SoundSink

namespace {

/// `frames` of a made-up device's countedSample()s from `first` on.
std::vector<std::byte> counted(SampleFormat format, int channels, std::uint64_t first, std::size_t frames) {
    std::vector<float> samples;
    for (std::size_t i = 0; i < frames; ++i)
        samples.insert(samples.end(), static_cast<std::size_t>(channels), imlui::testing::countedSample(first + i));
    return imlui::testing::encoded(format, samples);
}

std::vector<float> floats(const SoundBlock& block) {
    std::vector<float> out(block.samples.size() / sizeof(float));
    std::memcpy(out.data(), block.samples.data(), block.samples.size());
    return out;
}

} // namespace

TEST(SoundSinkTest, EveryFormatBecomesTheOneAskedFor) {
    for (const SampleFormat format :
         {SampleFormat::U8, SampleFormat::S16, SampleFormat::S24, SampleFormat::S32, SampleFormat::F32})
        for (const int channels : {1, 2, 4}) {
            SCOPED_TRACE(std::format("format {}, {} channels", std::to_underlying(format), channels));
            SoundSink sink;
            const auto stereo = sink.listen({});
            const auto mono = sink.listen({.format = SampleFormat::S16, .channels = 1});
            sink.opened(format, channels, 48000);
            sink.samples(counted(format, channels, 0, 480), 1.0);
            EXPECT_EQ(sink.state().status, SoundSink::Status::Running);
            EXPECT_EQ(sink.state().channels, channels);
            const auto block = stereo->read(std::chrono::milliseconds{0});
            ASSERT_TRUE(block && *block);
            ASSERT_EQ((*block)->frames, 480u);
            const std::vector<float> got = floats(**block);
            ASSERT_EQ(got.size(), 960u);
            const float most = channels == 4 ? got[0] / imlui::testing::countedSample(0) : 1; // folded to two: a gain
            for (std::size_t i = 0; i < 480; ++i) {
                ASSERT_NEAR(got[i * 2], imlui::testing::countedSample(i) * most, 0.01F) << i;
                ASSERT_EQ(got[i * 2], got[i * 2 + 1]);
            }
            const auto small = mono->read(std::chrono::milliseconds{0});
            ASSERT_TRUE(small && *small);
            EXPECT_EQ((*small)->samples.size(), 960u);
        }
    runPosted();
}

TEST(SoundSinkTest, AnotherRateBecomes48000) {
    SoundSink sink;
    const auto reader = sink.listen({});
    sink.opened(SampleFormat::S16, 1, 44100);
    for (int i = 1; i <= 100; ++i)
        sink.samples(counted(SampleFormat::S16, 1, static_cast<std::uint64_t>(i) * 441, 441), i * 0.01);
    std::uint64_t frames = 0;
    double end = 0;
    while (const auto block = *reader->read(std::chrono::milliseconds{0})) {
        EXPECT_EQ(block->frame, frames);
        frames += block->frames;
        end = block->time + static_cast<double>(block->frames) / 48000;
    }
    EXPECT_NEAR(static_cast<double>(frames), 48000, 8);
    EXPECT_NEAR(end, 1.0, 0.002);
    runPosted();
}

TEST(SoundSinkTest, AFormatThatCannotBeUsedIsAFailure) {
    SoundSink sink;
    const auto reader = sink.listen({});
    sink.opened(SampleFormat::S16, 0, 48000);
    EXPECT_EQ(sink.state().status, SoundSink::Status::Failed);
    sink.samples({}, 0); // nothing comes of it
    EXPECT_FALSE(reader->read(std::chrono::milliseconds{0}));
    EXPECT_FALSE(sink.listen({})->read(std::chrono::milliseconds{0})); // nor later
    runPosted();
}

TEST(SoundSinkTest, ASlowReaderLosesTheOldest) {
    SoundSink sink;
    const auto slow = sink.listen({});
    sink.opened(SampleFormat::S16, 1, 48000);
    for (int i = 1; i <= 1200; ++i) // 12 s
        sink.samples(counted(SampleFormat::S16, 1, static_cast<std::uint64_t>(i) * 480, 480), i * 0.01);
    const auto first = slow->read(std::chrono::milliseconds{0});
    ASSERT_TRUE(first && *first);
    EXPECT_EQ((*first)->frame, 2u * 48000); // what is missing shows
    EXPECT_NEAR((*first)->time, 2.0, 0.001);
    int blocks = 1;
    while (*slow->read(std::chrono::milliseconds{0}))
        ++blocks;
    EXPECT_EQ(blocks, 1000);
    runPosted();
}

TEST(SoundSinkTest, AReaderThatWaitsCanBeCancelled) {
    SoundSink sink;
    const auto reader = sink.listen({});
    std::thread waiting{[&] { EXPECT_FALSE(reader->read(std::chrono::minutes{1})->has_value()); }};
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
    reader->cancel();
    waiting.join();
    EXPECT_FALSE(reader->read(std::chrono::minutes{1})->has_value());
}

TEST(SoundSinkTest, WhatWasHeardBeforeAFailureIsReadFirst) {
    SoundSink sink;
    const auto reader = sink.listen({});
    sink.opened(SampleFormat::F32, 2, 48000);
    sink.samples(counted(SampleFormat::F32, 2, 0, 480), 1.0);
    sink.failed({.problem = MicrophoneProblem::Unplugged, .message = "gone"});
    sink.samples(counted(SampleFormat::F32, 2, 480, 480), 1.01);
    EXPECT_TRUE(reader->read(std::chrono::milliseconds{0})->has_value());
    const auto ended = reader->read(std::chrono::milliseconds{0});
    ASSERT_FALSE(ended);
    EXPECT_EQ(ended.error().problem, MicrophoneProblem::Unplugged);
    EXPECT_EQ(sink.state().status, SoundSink::Status::Failed);
    runPosted();
}

// ---- CaptureClock

TEST(CaptureClockTest, SamplesAreAsFarApartAsTheyWereHeard) {
    // Blocks of 10 ms, each late by up to 20 ms, sometimes 80, as a busy system hands them over.
    CaptureClock clock;
    std::minstd_rand random{1};
    double before = 0;
    for (int i = 1; i <= 3000; ++i) {
        const double heard = 100 + i * 0.01;
        const double late = random() % 50 == 0 ? 0.08 : random() % 21 * 0.001;
        const double time = clock.at(i * 0.01, heard + late);
        EXPECT_GE(time, before);
        if (i > 100) ASSERT_NEAR(time, heard, 0.002) << i;
        before = time;
    }
    EXPECT_EQ(clock.takeMissing(), 0);
}

TEST(CaptureClockTest, AFirstBlockThatCameLateIsMadeUpFor) {
    CaptureClock clock;
    EXPECT_NEAR(clock.at(0.01, 10.09), 10.09, 1e-9); // 80 ms late
    for (int i = 2; i <= 200; ++i)
        (void)clock.at(i * 0.01, 10 + i * 0.01);
    EXPECT_NEAR(clock.at(2.01, 12.01), 12.01, 0.001);
}

TEST(CaptureClockTest, FollowsASoundCardWhoseClockIsOff) {
    for (const double off : {1.0002, 0.9998}) {
        CaptureClock clock;
        double time = 0;
        for (int i = 1; i <= 60000; ++i) // ten minutes: 120 ms off at the end
            time = clock.at(i * 0.01, i * 0.01 * off);
        EXPECT_NEAR(time, 600 * off, 0.002);
        EXPECT_EQ(clock.takeMissing(), 0);
    }
}

TEST(CaptureClockTest, WhatTheDeviceLeftOutIsToldOnce) {
    CaptureClock clock;
    double position = 0;
    double missing = 0;
    for (int i = 1; i <= 1000; ++i) {
        const double now = i * 0.01 + (i > 300 ? 0.5 : 0); // half a second left out
        position += 0.01;
        const double time = clock.at(position, now);
        const double told = clock.takeMissing();
        missing += told;
        position += told;
        if (i > 420) ASSERT_NEAR(time, now, 0.002) << i;
    }
    EXPECT_NEAR(missing, 0.5, 0.01);
}
