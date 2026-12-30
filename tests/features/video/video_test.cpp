// Tests for the Video element (imlui.features.video.video) in scripts, with a made-up video (imlui.test.fake_video), the
// audio feature offline and the harness's clock: its properties, methods and events, what it opens, how it is drawn,
// its controls, reloads and the way out of the tree.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.audio.service;
import imlui.features.video.awake;
import imlui.features.video.decode_threads;
import imlui.features.video.decoder;
import imlui.features.video.decoder_maker;
import imlui.features.video.frame;
import imlui.features.video.language;
import imlui.features.video.picture_store;
import imlui.features.video.player;
import imlui.image.decode;
import imlui.image.encode;
import imlui.lua.errors;
import imlui.platform.os_services;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.resources.embedded_mount;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.test.exif;
import imlui.test.fake_shader;
import imlui.test.fake_video;
import imlui.testing.headless_frame;
import imlui.test.last_item_probe;
import imlui.test.log_capture;
import imlui.test.scoped_env;
import imlui.test.temp_dir;
import imlui.testing.rasterizer;
import imlui.ui.elements.slider;
import imlui.ui.window_controls;

using namespace imlui;
using namespace imlui::video;
using imlui::test::FakeDecoder;
using imlui::test::FakeVideo;
using imlui::test::lumaOf;

namespace {

constexpr std::string_view packedBytes = "not really a video";
constexpr EmbeddedMount::Record packedFile{
    .path = "packed.mp4", .offset = 0, .storedSize = packedBytes.size(), .size = packedBytes.size()};

class LuaVideoTest : public ::testing::Test {
protected:
    LuaVideoTest() { m_h.registerType<test::LastItemProbe>("Last"); }
    void SetUp() override {
        audio::newState();
        audio::setOffline(true);
        setDecoderFactory([this](bool gpu) { return std::make_unique<FakeDecoder>(video, gpu); });
        luaui::clearErrors();
        dir.write("clip.mp4", "clip");
        dir.write("sub/part.lua", R"(return Video { "../clip.mp4" })");
        m_h.resources().mount("app:/", std::make_shared<EmbeddedMount>("packed", std::as_bytes(std::span{packedBytes}),
                                                                       std::span{&packedFile, 1}));
        m_h.resources().mount("app:/", std::make_shared<DirectoryMount>(dir.path()));
        run("root = Column {}; errors = {}; ended = 0");
    }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        luaui::clearErrors();
        run("root = Column {}; v = nil; collectgarbage(); collectgarbage()");
        shutdownPlayers();
        setDecoderFactory({});
        audio::setOffline(false);
        runPosted();
        clearFrameRequests();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    bool holds(std::string_view condition) { return m_h.run(std::format("assert({})", condition)).empty(); }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}, at ]] .. tostring(v and v.position))", condition)),
                  "");
    }
    /// A frame, the sixtieth of a second of sound before it, and real time for the decoder's thread.
    void frame() {
        std::this_thread::sleep_for(std::chrono::microseconds{300});
        if (!soundFollowsClock) {
            const std::vector<float> sound = audio::renderOffline(800);
            peak = std::ranges::max(sound);
        }
        runPosted();
        m_h.renderFrame("root");
    }
    void frames(int n) {
        for (int i = 0; i < n; ++i) frame();
    }
    /// Frames until `condition` (Lua) holds.
    ::testing::AssertionResult until(std::string_view condition, int most = 1500) {
        for (int i = 0; i < most; ++i) {
            if (holds(condition)) return ::testing::AssertionSuccess();
            frame();
        }
        return ::testing::AssertionFailure() << "never: " << condition;
    }
    static void press(ImGuiKey key) {
        ImGui::GetIO().AddKeyEvent(key, true);
        ImGui::GetIO().AddKeyEvent(key, false); // the next frame's: ImGui spreads them
    }
    /// The red at a place of the root's first element.
    [[nodiscard]] int red(float x, float y) const {
        const ImVec2 origin = ImGui::GetStyle().WindowPadding;
        x += origin.x;
        y += origin.y;
        return shot.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(shot.width) +
                          static_cast<std::size_t>(x)) * 4];
    }

    std::shared_ptr<FakeVideo> video = std::make_shared<FakeVideo>();
    test::TempDir dir;
    float peak = 0;
    bool soundFollowsClock = false; ///< the app's frames mix it, as in a UI test
    imlui::testing::RasterImage shot;
    imlui::testing::HeadlessFrame m_h{imlui::testing::HeadlessFrame::Options{
        .width = 400,
        .height = 300,
        .builtins = true,
        .textureBackend = true,
        .keepTextures = true,
        .afterRender = [this] { shot = imlui::testing::rasterize(*ImGui::GetDrawData(), m_h.textures()); }}};
};

} // namespace

TEST_F(LuaVideoTest, ItsPropertiesFollowThePlayer) {
    run(R"(statuses = {}
           v = Video { "clip.mp4", onStatusChanged = function(self, s) statuses[#statuses + 1] = s end,
                       onEnded = function(self) ended = ended + 1; who = self end }
           root = Column { v })");
    check("v.status == 'loading' and v.playing == false and v.position == 0 and v.duration == 0"); // at once
    check("v.videoWidth == 0 and v.videoHeight == 0");
    frame();
    check("v.playing == false and v.position == 0");
    ASSERT_TRUE(until("v.status == 'ready'"));
    check("statuses[1] == 'loading' and statuses[2] == 'ready'");
    check("v.duration == 1 and v.videoWidth == 8 and v.videoHeight == 6");
    frames(20);
    EXPECT_EQ(peak, 0);
    run("v:play()");
    check("v.playing");
    ASSERT_TRUE(until("v.position > 0.4"));
    EXPECT_GT(peak, 0);
    run("v.playing = false");
    frames(3);
    run("at = v.position");
    frames(30);
    check("v.position == at and ended == 0");
    EXPECT_EQ(peak, 0);
    run("v.playing = true");
    ASSERT_TRUE(until("ended == 1"));
    check("who == v and v.playing == false and v.position == 1 and v.status == 'ready'");
    frames(10);
    check("ended == 1");
    run("v:play()"); // from the start
    ASSERT_TRUE(until("v.position > 0 and v.position < 0.5"));
    run("v:stop()");
    check("v.playing == false and v.position == 0");
    frames(10);
    check("v.position == 0 and ended == 1");
}

TEST_F(LuaVideoTest, PausedItsPositionStandsStill) {
    run("native.audioFollowClock()");
    soundFollowsClock = true;
    for (const std::string_view rate : {"1", "2"}) {
        SCOPED_TRACE(rate);
        run(std::format("v = Video {{ 'clip.mp4', playing = true, playbackRate = {} }}; root = Column {{ v }}", rate));
        ASSERT_TRUE(until("v.position > 0.2"));
        run("v.playing = false");
        frame();
        run("at = v.position");
        for (int i = 0; i < 30; ++i) {
            frame();
            ASSERT_TRUE(holds("v.playing == false and v.position == at")) << i;
        }
    }
}

TEST_F(LuaVideoTest, WithoutASourceItIsEmpty) {
    run("v = Video {}; w = Video { source = '' }; root = Column { v, w }");
    check("v.status == 'empty' and w.status == 'empty'");
    // It had one until its first frame, or a binding to none.
    run("u = Video { 'clip.mp4' }; u.source = ''; b = Video { source = function() return '' end }");
    run("root = Column { v, w, u, b }");
    frame();
    check("v.status == 'empty' and w.status == 'empty' and u.status == 'empty' and b.status == 'empty'");
}

TEST_F(LuaVideoTest, SettingThePositionSeeks) {
    run(R"(v = Video { "clip.mp4", position = 0.5 }
           root = Column { v })");
    ASSERT_TRUE(until("v.status == 'ready'"));
    frames(10);
    check("v.position == 0.5"); // where it starts
    EXPECT_EQ(red(4, 3), lumaOf(12));
    run("v.position = 0.2");
    frames(20);
    EXPECT_EQ(red(4, 3), lumaOf(5));
    run("v.position = 50");
    frame();
    check("v.position == 1");
    run("v.position = 0/0");
    frame();
    check("v.position == 0");
}

// What was asked for goes back to what is, on both sides of a binding, and the log says why, once.
TEST_F(LuaVideoTest, ASourceThatCantSeekPlaysOn) {
    video->seconds = video->soundSeconds = video->duration = 1.5;
    video->soundTracks.resize(2);
    for (const auto seeking : {FakeVideo::Seeks::Refused, FakeVideo::Seeks::RefusedLate}) {
        SCOPED_TRACE(static_cast<int>(seeking));
        video->seeking = seeking;
        // The one before plays on until it is collected, and would count its end too.
        run("root = Column {}; v = nil; collectgarbage(); collectgarbage()");
        test::LogCapture capture;
        run(R"(ended = 0
               v = Video { "clip.mp4", playing = true, onEnded = function() ended = ended + 1 end }
               root = Column { v })");
        ASSERT_TRUE(until("v.position > 0.3"));
        for (int i = 0; i < 3; ++i) {
            run("v.position = 1.4");
            ASSERT_TRUE(until("v.position < 1.2", 60));
            run("v.audioTrack = 2");
            ASSERT_TRUE(until("v.audioTrack == 1", 60));
        }
        check("v.playing and v.status == 'ready' and v.position > 0.3 and ended == 0");
        // Its end, and again: opened once more.
        ASSERT_TRUE(until("ended == 1"));
        frames(5);
        check("v.playing == false and v.position == 1.5 and ended == 1 and v.status == 'ready'");
        run("v:play()");
        ASSERT_TRUE(until("v.position > 0.2 and v.position < 1"));
        check("v.playing and ended == 1");
        const std::string log = capture.take();
        const std::string_view line = "can't go to another place";
        const std::size_t first = log.find(line);
        ASSERT_NE(first, std::string::npos) << log;
        EXPECT_EQ(log.find(line, first + 1), std::string::npos) << log;

        run(R"(st = state { pos = 0, track = "default" }
               v = Video { "clip.mp4", position = bind(st, "pos"), audioTrack = bind(st, "track") }
               root = Column { v })");
        ASSERT_TRUE(until("v.status == 'ready' and st.track == 1"));
        run("st.pos = 1.4; st.track = 2"); // paused
        ASSERT_TRUE(until("st.pos < 1 and st.track == 1", 60));
        frames(10);
        check("st.pos < 1 and st.track == 1 and v.status == 'ready'");
    }
}

// The app hears what `loop` can't do: a live stream ends, a failure is an error.
TEST_F(LuaVideoTest, ALoopThatCantBeIsTold) {
    video->seeking = FakeVideo::Seeks::Refused;
    run(R"(function play()
               v = Video { "clip.mp4", loop = true, autoplay = true, onEnded = function() ended = ended + 1 end,
                           onError = function(self, message) errors[#errors + 1] = message end }
               root = Column { v }
           end
           play())");
    for (int round = 0; round < 2; ++round) { // the file of a server that gives no parts of it
        ASSERT_TRUE(until("v.position > 0.7"));
        ASSERT_TRUE(until("v.position < 0.3"));
        check("v.playing and v.status == 'ready' and v.duration == 1 and ended == 0 and #errors == 0");
    }
    video->duration = 0;
    run("play()");
    ASSERT_TRUE(until("ended == 1"));
    check("v.playing == false and v.status == 'ready' and #errors == 0");
    video->duration = 1;
    video->seeking = FakeVideo::Seeks::Broken;
    run("play()");
    ASSERT_TRUE(until("#errors == 1"));
    check("v.playing == false and v.status == 'error' and ended == 1 and errors[1] == \"can't go back to its start\"");
}

TEST_F(LuaVideoTest, BindsToState) {
    run(R"(st = state { pos = 0, on = false, file = "clip.mp4" }
           v = Video { source = bind(st, "file"), position = bind(st, "pos"), playing = bind(st, "on"),
                       onEnded = function() ended = ended + 1 end }
           root = Column { v })");
    ASSERT_TRUE(until("v.status == 'ready'"));
    run("st.on = true");
    ASSERT_TRUE(until("st.pos > 0.3"));
    run("st.pos = 0.8");
    ASSERT_TRUE(until("ended == 1"));
    check("st.on == false and st.pos == 1");
    // While a function says it plays, it stays at its end until that changed its mind.
    run(R"(on = true; v2 = Video { "clip.mp4", playing = function() return on end,
                                   onEnded = function() ended = ended + 1 end }
           root = Column { v2 })");
    ASSERT_TRUE(until("ended == 2"));
    frames(60);
    check("ended == 2");
}

TEST_F(LuaVideoTest, AutoplayLoopVolumeAndMuted) {
    run(R"(v = Video { "clip.mp4", autoplay = true, loop = true, onEnded = function() ended = ended + 1 end }
           root = Column { v })");
    frame();
    check("v.playing");
    ASSERT_TRUE(until("v.position > 0.7"));
    const float loud = peak;
    ASSERT_TRUE(until("v.position < 0.3"));
    ASSERT_TRUE(until("v.position > 0.7"));
    EXPECT_GT(loud, 0.05F);
    run("v.volume = 0.5");
    frames(2);
    EXPECT_LT(peak, 0.055F);
    run("v.muted = true");
    frames(2);
    EXPECT_EQ(peak, 0);
    check("v.volume == 0.5 and v.playing");
    run("v.muted = false; v.loop = false");
    ASSERT_TRUE(until("ended == 1"));
    run("v.source = ''");
    frame();
    check("v.status == 'empty' and v.duration == 0 and v.videoWidth == 0 and v.position == 0");
}

TEST_F(LuaVideoTest, PlaysAtARate) {
    video->seconds = video->soundSeconds = video->duration = 3;
    run(R"(v = Video { "clip.mp4", playbackRate = 2, autoplay = true }
           w = Video { "clip.mp4" }
           root = Column { v, w })");
    check("v.playbackRate == 2 and w.playbackRate == 1 and w.volume == 1 and w.muted == false");
    const auto framesTo = [&](double seconds) {
        int n = 0;
        for (; n < 2000 && !holds(std::format("v.position >= {}", seconds)); ++n) frame();
        return n;
    };
    (void)framesTo(0.3);
    EXPECT_NEAR(framesTo(1.3), 30, 7); // the position is read every fourth frame, and the machine may be busy
    run("v.playbackRate = 0.5");
    EXPECT_NEAR(framesTo(1.8), 60, 12);
    run("v.playbackRate = 100"); // held to 4
    EXPECT_NEAR(framesTo(2.8), 15, 7);
}

TEST_F(LuaVideoTest, ListsItsSoundsAndTakesAnother) {
    video->seconds = video->soundSeconds = video->duration = 3;
    video->soundTracks = {{.language = "eng", .label = "Commentary", .channels = 1},
                          {.language = "ger", .channels = 2},
                          {.language = "und"}};
    video->defaultTrack = 1;
    video->undecodable = 2;
    run(R"(changes = {}
           v = Video { "clip.mp4", onAudioTrackChanged = function(self, t) changes[#changes + 1] = t end }
           w = Video { "clip.mp4", audioTrack = 1 }
           root = Column { v, w })");
    check("v.audioTrack == 'default' and #v.audioTracks == 0 and v.bufferedPosition == 0 and w.audioTrack == 1");
    check("v.audioTracks ~= w.audioTracks"); // a list each
    ASSERT_TRUE(until("v.status == 'ready' and w.status == 'ready'"));
    check("v.audioTrack == 2 and w.audioTrack == 1 and #changes == 1 and #v.audioTracks == 3");
    run("a, b, c = table.unpack(v.audioTracks)");
    check("a.index == 1 and a.language == 'en' and a.label == 'Commentary' and a.channels == 1");
    check("b.index == 2 and b.language == 'de' and b.label == '' and b.channels == 2");
    check("c.index == 3 and c.language == '' and c.channels == 0");
    check("v.bufferedPosition == 3");
    run("v.audioTrack = 1; v:play()");
    ASSERT_TRUE(until("v.position > 0.3"));
    check("v.audioTrack == 1");
    // None that can be heard: the one that is stays.
    for (const std::string_view none : {"3", "4", "0", "-1"}) {
        run(std::format("v.audioTrack = {}", none));
        ASSERT_TRUE(until("v.audioTrack == 1")) << none;
    }
    run("v.audioTrack = 'default'");
    ASSERT_TRUE(until("v.audioTrack == 2"));
    // Another source has its own choice, or the one set with it.
    run("v.audioTrack = 1");
    frames(3);
    run("v.source = 'app:/clip.mp4'");
    ASSERT_TRUE(until("v.status == 'ready' and v.audioTrack == 2"));
    run("v.source = 'packed.mp4'; v.audioTrack = 1");
    frames(3);
    ASSERT_TRUE(until("v.status == 'ready'"));
    check("v.audioTrack == 1 and #v.audioTracks == 3");
    run("v.source = ''");
    frame();
    check("v.audioTrack == 'default' and #v.audioTracks == 0 and v.bufferedPosition == 0");
    video->hasAudio = false;
    run("v.source = 'clip.mp4'; v.audioTrack = 1");
    ASSERT_TRUE(until("v.status == 'ready' and v.audioTrack == 'default'"));
    check("#v.audioTracks == 0");
}

TEST_F(LuaVideoTest, ItsSoundFollowsABinding) {
    video->seconds = video->soundSeconds = video->duration = 3;
    video->soundTracks.resize(2);
    run(R"(st = state { track = "default" }; changes = 0; wanted = "default"
           v = Video { "clip.mp4", audioTrack = bind(st, "track") }
           w = Video { "clip.mp4", audioTrack = function() return wanted end,
                       onAudioTrackChanged = function() changes = changes + 1 end }
           root = Column { v, w })");
    ASSERT_TRUE(until("v.status == 'ready' and w.status == 'ready'"));
    check("st.track == 1");
    run("st.track = 2; wanted = 2");
    frames(20);
    check("st.track == 2 and changes == 0"); // what the function says isn't news to it
    // An error, and another try: the same sound.
    video->failsAt = 0.5;
    run("v.onError = function() end; w = nil; root = Column { v }; v:play()");
    ASSERT_TRUE(until("v.status == 'error'"));
    video->failsAt = 100;
    run("v:play()");
    ASSERT_TRUE(until("v.status == 'ready' and v.position > 0.6"));
    check("st.track == 2");
}

TEST_F(LuaVideoTest, TellsHowMuchHasLoaded) {
    video->loadedUntil = 0.5;
    run(R"(v = Video { "https://example.org/a.mp4" }; root = Column { v })");
    ASSERT_TRUE(until("v.status == 'ready' and v.bufferedPosition == 0.5"));
    video->loadedUntil = std::numeric_limits<double>::infinity();
    ASSERT_TRUE(until("v.bufferedPosition == v.duration"));
}

TEST_F(LuaVideoTest, TellsWhatDecodesIt) {
    video->seconds = video->soundSeconds = video->duration = 3;
    video->decoding = Decoding::Gpu;
    run(R"(changes = {}
           v = Video { "clip.mp4", onDecodingChanged = function(self, d) changes[#changes + 1] = d end }
           seen = state { what = "" }
           root = Column { v, Text { text = function() seen.what = v.decoding; return v.decoding end } })");
    check("v.decoding == 'unknown'"); // at once
    ASSERT_TRUE(until("v.decoding == 'gpu'")); // paused, by its first picture
    check("v.status == 'ready' and v.playing == false");
    run("v:play()");
    ASSERT_TRUE(until("v.position > 0.3"));
    check("#changes == 1");
    video->decoding = Decoding::Software; // the GPU failed on the way
    ASSERT_TRUE(until("v.decoding == 'software' and seen.what == 'software'")); // a binding follows
    check("v.status == 'ready' and v.playing and #changes == 2");
    run("v.position = 0.1");
    ASSERT_TRUE(until("v.position > 0.2"));
    check("v.decoding == 'software' and #changes == 2");
    // Another source is another decoder's.
    run("v.source = ''");
    frame();
    check("v.decoding == 'unknown' and #changes == 3");
}

TEST_F(LuaVideoTest, IsDecodedAsItsUserChooses) {
    video->seconds = video->soundSeconds = video->duration = 3;
    video->hasGpu = true;
    run(R"(s = state { decoder = "auto" }
           plain = Video {}
           v = Video { "clip.mp4", autoplay = true, decoder = function() return s.decoder end,
                       onEnded = function() ended = ended + 1 end, onError = function(_, m) errors[#errors + 1] = m end }
           root = Column { v })");
    check("plain.decoder == 'auto'");
    ASSERT_TRUE(until("v.decoding == 'gpu' and v.position > 0.5"));
    run("statuses = {}; v.onStatusChanged = function(_, st) statuses[#statuses + 1] = st end; s.decoder = 'software'");
    ASSERT_TRUE(until("v.decoding == 'software'"));
    check("v.playing and v.position >= 0.5 and v.position < 1.5 and v.duration == 3 and v.videoWidth == 8");
    run("for _, st in ipairs(statuses) do assert(st == 'ready' or st == 'buffering', st) end");
    ASSERT_TRUE(until("ended == 1"));
    // Another source is opened with it at once.
    video->made = 0;
    run("v.source = ''");
    frame();
    run("v.source = 'clip.mp4'");
    ASSERT_TRUE(until("v.decoding == 'software'"));
    EXPECT_EQ(video->made, 1);
    check("#errors == 0");
}

TEST_F(LuaVideoTest, AWrongDecoderIsAnError) {
    EXPECT_TRUE(m_h.run(R"(v = Video { "clip.mp4", decoder = "gpu" }; root = Column { v })").empty());
    frame();
    ASSERT_FALSE(luaui::errors().empty());
    EXPECT_TRUE(luaui::errors().front().contains("decoder") && luaui::errors().front().contains("software"))
        << luaui::errors().front();
    luaui::clearErrors();
}

TEST_F(LuaVideoTest, ALiveStreamFollowsWhenItIsOpenedAgain) {
    video->hasGpu = true;
    video->seeking = FakeVideo::Seeks::Refused;
    run(R"(v = Video { "clip.mp4", autoplay = true, onEnded = function() ended = ended + 1 end }; root = Column { v })");
    ASSERT_TRUE(until("v.position > 0.2"));
    run("v.decoder = 'software'");
    ASSERT_TRUE(until("ended == 1"));
    check("v.decoding == 'gpu' and v.status == 'ready'");
    run("v:play()");
    ASSERT_TRUE(until("ended == 2"));
    check("v.decoding == 'software'");
}

// The environment's word goes before the script's, on every platform.
TEST_F(LuaVideoTest, TheEnvironmentKeepsTheGpuOut) {
    video->hasGpu = true;
    const test::ScopedEnv asked{"IMLUI_VIDEO_DECODING", "software"};
    run(R"(v = Video { "clip.mp4", decoder = "auto" }; root = Column { v })");
    ASSERT_TRUE(until("v.decoding == 'software'"));
}

TEST_F(LuaVideoTest, WithoutPicturesNothingDecodesThem) {
    video->decoding = Decoding::Software;
    video->hasVideo = false;
    run(R"(v = Video { "clip.mp4", autoplay = true, onEnded = function() ended = ended + 1 end }
           root = Column { v })");
    ASSERT_TRUE(until("ended == 1"));
    check("v.decoding == 'unknown'");
}

TEST(VideoLanguage, IsAShortTag) {
    for (const auto& [stored, tag] : std::initializer_list<std::pair<std::string_view, std::string_view>>{
             {"deu", "de"}, {"ger", "de"}, {"de", "de"}, {"ENG", "en"}, {"eng-US", "en-US"}, {"pt_BR", "pt-BR"},
             {"aar", "aa"}, {"zza", "zza"}, {"zul", "zu"}, {"ast", "ast"}, {"und", ""}, {"", ""}})
        EXPECT_EQ(languageTag(stored), tag) << stored;
}

TEST_F(LuaVideoTest, OpensResourcesFilesAndUrls) {
    const auto opens = [&](const std::string& source) {
        {
            const std::scoped_lock lock{video->mutex};
            video->opened.clear();
        }
        run(std::format("v = Video {{ [[{}]] }}; root = Column {{ v }}", source));
        EXPECT_TRUE(until("v.status == 'ready'")) << source;
        const std::scoped_lock lock{video->mutex};
        return std::pair{video->openedAs, video->opened};
    };
    using Kind = MediaSource::Kind;
    EXPECT_EQ(opens("clip.mp4"), (std::pair{Kind::File, std::string{"app:/clip.mp4"}}));
    EXPECT_EQ(opens("app:/clip.mp4"), (std::pair{Kind::File, std::string{"app:/clip.mp4"}}));
    EXPECT_EQ(opens("packed.mp4"), (std::pair{Kind::Memory, std::string{"app:/packed.mp4"}}));
    EXPECT_EQ(video->openedBytes, packedBytes);
    EXPECT_EQ(opens("HTTPS://example.org/a.mp4"), (std::pair{Kind::Url, std::string{"HTTPS://example.org/a.mp4"}}));
    EXPECT_EQ(opens("C:/clips/a.mp4").first, Kind::File);
    EXPECT_EQ(opens("/clips/a.mp4").first, Kind::File);
    // A component's source is next to the component.
    run("ui.__dir = 'app:/'; v = require('sub.part'); root = Column { v }");
    EXPECT_TRUE(until("v.status == 'ready'"));
}

TEST_F(LuaVideoTest, TellsAnError) {
    run(R"(v = Video { "nothing.mp4", autoplay = true,
                       onError = function(self, message) errors[#errors + 1] = message end }
           root = Column { v })");
    frames(3);
    check("#errors == 1 and errors[1]:find('app:/nothing.mp4', 1, true)");
    check("v.status == 'error' and v.playing == false");
    video->openError = "no decoder for this";
    run("v.source = 'clip.mp4'");
    ASSERT_TRUE(until("#errors == 2"));
    check("errors[2] == 'no decoder for this' and v.status == 'error' and v.playing == false");
    frames(5);
    check("#errors == 2");
    // Another source is another chance, and so is playing it again.
    run("v:play()");
    ASSERT_TRUE(until("#errors == 3"));
    check("v.status == 'error' and v.playing == false");
    video->openError.clear();
    run("v.autoplay = false; v.playing = true");
    ASSERT_TRUE(until("v.status == 'ready' and v.playing"));
    run("v.source = 'nothing.mp4'");
    ASSERT_TRUE(until("#errors == 4"));
    run("v.source = 'app:/clip.mp4'; v.autoplay = true");
    ASSERT_TRUE(until("v.status == 'ready' and v.playing"));

    // Nobody listens: a script error, once.
    video->openError = "no decoder for this";
    run("root = Column { Video { 'clip.mp4' } }");
    for (int i = 0; i < 2000 && luaui::errors().empty(); ++i) frame();
    frames(5);
    ASSERT_EQ(luaui::errors().size(), 1U);
    EXPECT_EQ(luaui::errors().front(), "Video: no decoder for this");
    luaui::clearErrors();
}

TEST_F(LuaVideoTest, PlayedAgainAfterAnErrorItGoesOnFromThere) {
    video->failsAt = 0.5;
    run(R"(v = Video { "clip.mp4", autoplay = true,
                       onError = function(self, message) errors[#errors + 1] = message end }
           root = Column { v })");
    ASSERT_TRUE(until("#errors == 1"));
    run("at = v.position");
    video->failsAt = std::numeric_limits<double>::infinity();
    run("v:play()");
    ASSERT_TRUE(until("v.status == 'ready'"));
    check("v.playing and v.position >= at and #errors == 1");
    ASSERT_TRUE(until("not v.playing and v.position == 1"));

    // While a function says it plays: once, and again for another source.
    run(R"(st = state { file = "nothing.mp4" }; errors = {}
           v = Video { source = bind(st, "file"), playing = function() return true end,
                       onError = function(self, message) errors[#errors + 1] = message end }
           root = Column { v })");
    frames(10);
    check("#errors == 1");
    run("st.file = 'clip.mp4'");
    ASSERT_TRUE(until("v.position > 0.2"));
}

TEST_F(LuaVideoTest, IsSizedAndFilledAsAnImage) {
    run(R"(v = Video { "clip.mp4" }
           root = Column { Last { id = "last", v } })");
    ASSERT_TRUE(until("v.status == 'ready'"));
    frames(10);
    const auto* last = m_h.instance<test::LastItemProbe>("last");
    ASSERT_NE(last, nullptr);
    EXPECT_EQ(last->size().x, 8);
    EXPECT_EQ(last->size().y, 6);
    run("v.width = 80");
    frames(2);
    EXPECT_EQ(last->size().y, 60);
    // Twice as wide as the picture: letters at the sides, stretched, cut.
    run("v.width = 80; v.height = 30");
    frames(2);
    const int background = red(300, 250);
    EXPECT_EQ(red(40, 15), lumaOf(0));
    EXPECT_EQ(red(5, 15), background);
    run("v.fillMode = 'stretch'");
    frames(2);
    EXPECT_EQ(red(2, 15), lumaOf(0));
    run("v.fillMode = 'crop'; v.rounding = 10");
    frames(2);
    EXPECT_EQ(red(40, 1), lumaOf(0));
    EXPECT_EQ(red(0, 0), background);
    run("v.rounding = 0; v.fillMode = 'tile'");
    frames(2);
    EXPECT_EQ(red(77, 27), lumaOf(0));
}

TEST_F(LuaVideoTest, ShowsItsPosterUntilItPlays) {
    // White, 40 x 20: no picture of the video is.
    const std::vector<std::uint8_t> white(40 * 20 * 4, 255);
    const std::vector<std::byte> png = encodePng(40, 20, white);
    dir.write("sub/poster.png", std::string_view{reinterpret_cast<const char*>(png.data()), png.size()});
    dir.write("sub/posted.lua", R"(return function(props) props[1] = "../clip.mp4"; props.poster = "poster.png"
                                          return Video(props) end)");
    video->set(&FakeVideo::stallsOpen, true);
    run(R"(ui.__dir = 'app:/'; posted = require('sub.posted')
           v = posted {}
           root = Column { Last { id = "last", v } })");
    frames(10);
    const auto* last = m_h.instance<test::LastItemProbe>("last");
    ASSERT_NE(last, nullptr);
    // While it loads, at its own size; then at the video's.
    check("v.status == 'loading' and v.poster == 'poster.png'");
    EXPECT_EQ(last->size().x, 40);
    EXPECT_EQ(last->size().y, 20);
    EXPECT_EQ(red(20, 10), 255);
    video->set(&FakeVideo::stallsOpen, false);
    run("v.width = 80; v.height = 60");
    ASSERT_TRUE(until("v.status == 'ready'"));
    frames(20);
    EXPECT_EQ(red(40, 30), 255) << "paused at its start: still";
    const int background = red(300, 250);
    EXPECT_EQ(red(40, 5), background) << "fit, as the picture's";
    run("v.fillMode = 'crop'; v.rounding = 20");
    frames(2);
    EXPECT_EQ(red(40, 5), 255);
    EXPECT_EQ(red(0, 0), background);
    run("v:play()");
    ASSERT_TRUE(until("v.position > 0.2"));
    EXPECT_LT(red(40, 30), 200);
    run("v:pause()");
    frames(5);
    EXPECT_LT(red(40, 30), 200);
    ASSERT_NO_FATAL_FAILURE(run("v:play()"));
    ASSERT_TRUE(until("not v.playing"));
    frames(3);
    EXPECT_EQ(red(40, 30), lumaOf(24)) << "at the end its last picture stays";
    run("v:stop()");
    frames(3);
    EXPECT_EQ(red(40, 30), 255);
    run("v.position = 0.5"); // to look at a place is to look at the video
    frames(20);
    EXPECT_EQ(red(40, 30), lumaOf(12));

    // Another source starts with it; sound alone keeps it, as its cover.
    video->hasVideo = false;
    video->width = video->height = 0;
    run("v.source = 'app:/clip.mp4'; v.width = nil; v.height = nil; v.rounding = 0; v:play()");
    frame();
    ASSERT_TRUE(until("v.position > 0.2"));
    EXPECT_EQ(last->size().x, 40);
    EXPECT_EQ(red(20, 10), 255);

    // One that isn't there is told once, and the video's picture is shown.
    video->hasVideo = true;
    video->width = 8;
    video->height = 6;
    run("v = Video { 'clip.mp4', poster = 'none.png' }; root = Column { v }");
    ASSERT_TRUE(until("v.status == 'ready'"));
    frames(20);
    EXPECT_EQ(red(4, 3), lumaOf(0));
    ASSERT_EQ(luaui::errors().size(), 1U);
    EXPECT_NE(luaui::errors().front().find("Video: poster: "), std::string::npos) << luaui::errors().front();
    luaui::clearErrors();
}

TEST_F(LuaVideoTest, ShowsItsSubtitles) {
    video->seconds = video->soundSeconds = video->duration = 3;
    dir.write("text.srt", "1\n00:00:00,500 --> 00:00:01,000\n<i>First</i>\nline\n\n"
                          "2\n00:00:01,500 --> 00:00:02,000\nSecond \xD0\x96\n\n");
    run(R"(texts = {}
           v = Video { "clip.mp4", width = 320, height = 240, subtitles = "text.srt",
                       onSubtitleTextChanged = function(self, t) texts[#texts + 1] = t end }
           root = Column { v })");
    check("v.subtitleText == ''");
    // The pictures are gray, 255 at most in none; the letters are white, the box darkens.
    const auto brightest = [&](int from, int to) {
        int most = 0;
        for (int y = from; y < to; ++y)
            for (int x = 20; x < 300; ++x) most = std::max(most, red(static_cast<float>(x), static_cast<float>(y)));
        return most;
    };
    ASSERT_TRUE(until("v.status == 'ready'"));
    frames(10);
    check("v.subtitleText == ''");
    EXPECT_LT(brightest(180, 240), 20);
    run("v.position = 0.7"); // a seek, paused
    ASSERT_TRUE(until("v.subtitleText == 'First\\nline'"));
    frames(20);
    EXPECT_GT(brightest(180, 240), 230);
    EXPECT_LT(brightest(0, 150), 40) << "at the bottom";
    const int beside = red(5, 225);
    EXPECT_LT(red(160, 229), beside) << "on a dark box";
    run("v.showSubtitles = false");
    frames(2);
    EXPECT_LT(brightest(180, 240), 40);
    check("v.subtitleText == 'First\\nline'");
    run("v.showSubtitles = true; v.position = 1.2");
    frames(20);
    check("v.subtitleText == ''");
    EXPECT_LT(brightest(180, 240), 60);

    // Played, at a rate, round after round: each at its time.
    run("texts = {}; seen = {}; v.position = 0; v.loop = true; v.playbackRate = 2; v:play()");
    for (int i = 0; i < 2000 && !holds("#texts >= 6"); ++i) {
        frame();
        run("if v.subtitleText ~= '' then seen[v.subtitleText] = v.position end");
        ASSERT_TRUE(holds("v.subtitleText ~= 'First\\nline' or (v.position > 0.35 and v.position < 1.15)"));
        ASSERT_TRUE(holds("v.subtitleText:sub(1, 6) ~= 'Second' or (v.position > 1.35 and v.position < 2.15)"));
    }
    check(R"(texts[1] == 'First\nline' and texts[2] == '' and texts[3] == 'Second \u{416}' and texts[4] == '')");
    check(R"(texts[5] == 'First\nline')");

    // Another file, none, and those that can't be.
    dir.write("other.vtt", "WEBVTT\n\n00:00.000 --> 00:03.000 line:0\n<v Someone>Always</v>\n");
    run("v:pause(); v.loop = false; v.subtitles = 'other.vtt'");
    ASSERT_TRUE(until("v.subtitleText == 'Always'"));
    run("v.subtitles = ''");
    frames(3);
    check("v.subtitleText == ''");
    const auto refused = [&](const std::string& source, std::string_view why) {
        run(std::format("v.subtitles = [[{}]]", source));
        for (int i = 0; i < 1000 && luaui::errors().empty(); ++i) frame();
        frames(5);
        ASSERT_EQ(luaui::errors().size(), 1U) << source;
        EXPECT_EQ(luaui::errors().front(), std::format("Video: subtitles: {}", why));
        luaui::clearErrors();
        check("v.status == 'ready' and v.subtitleText == ''");
    };
    refused("none.srt", "resource 'app:/none.srt' not found");
    refused("clip.mp4", "'app:/clip.mp4': not an .srt or .vtt file: no cue in it");
    refused("https://example.org/a.srt", "'https://example.org/a.srt': a URL: only a resource or a file is read");
    refused("/nowhere/a.srt", "'/nowhere/a.srt': no such file");
    // By its full path.
    const std::u8string path = (dir.path() / "text.srt").generic_u8string();
    run(std::format("v.subtitles = [[{}]]; v.position = 1.6", std::string{path.begin(), path.end()}));
    ASSERT_TRUE(until("v.subtitleText:sub(1, 6) == 'Second'"));
    // No video, no moment to have a text for.
    run("v.source = ''");
    frames(3);
    check("v.subtitleText == ''");
}

TEST_F(LuaVideoTest, SubtitlesWaitForThePosterAndClearTheControls) {
    const std::vector<std::uint8_t> black = [] {
        std::vector<std::uint8_t> rgba(16 * 16 * 4, 0);
        for (std::size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
        return rgba;
    }();
    const std::vector<std::byte> png = encodePng(16, 16, black);
    dir.write("poster.png", std::string_view{reinterpret_cast<const char*>(png.data()), png.size()});
    dir.write("text.srt", "1\n00:00:00,000 --> 00:00:09,000\nHHHHHHHHHH\n");
    run(R"(v = Video { "clip.mp4", width = 320, height = 240, fillMode = "stretch", poster = "poster.png",
                       subtitles = "text.srt", controls = true }
           root = Column { v })");
    ASSERT_TRUE(until("v.subtitleText ~= ''"));
    frames(10);
    // The rows with white letters, of the whole window.
    const auto rows = [&] {
        std::pair found{shot.height, -1};
        for (int y = 0; y < shot.height; ++y)
            for (int x = shot.width / 2 - 40; x < shot.width / 2 + 40; ++x)
                if (shot.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(shot.width) +
                               static_cast<std::size_t>(x)) * 4] > 250)
                    found = {std::min(found.first, y), y};
        return found;
    };
    run("v.controls = false; v.height = 180");
    frames(3);
    EXPECT_LT(red(160, 170), 20) << "the poster alone";
    run("v.position = 0.2");
    frames(20);
    int white = 0;
    for (int x = 100; x < 220; ++x)
        for (int y = 150; y < 180; ++y) white += red(static_cast<float>(x), static_cast<float>(y)) > 230 ? 1 : 0;
    EXPECT_GT(white, 30);

    // Full screen: at the bottom, and above the controls while they show.
    setWindowActionHandler([](WindowAction) {});
    const auto shown = [&](int n) {
        for (int i = 0; i < n; ++i) {
            frame();
            if (const auto r = takeWindowRequests(); r.fullscreen) setWindowState({.fullscreen = *r.fullscreen});
        }
    };
    run("v.fullscreen = true");
    shown(5);
    const auto [top, bottom] = rows();
    EXPECT_GT(top, 230);
    EXPECT_GT(bottom, 270);
    run("v.controls = true");
    shown(5);
    const int bar = 300 - 60; // its button and the room around it, about
    int lowest = 0;
    for (int y = 0; y < bar; ++y)
        for (int x = 160; x < 240; ++x)
            if (shot.rgba[(static_cast<std::size_t>(y) * 400 + static_cast<std::size_t>(x)) * 4] > 250) lowest = y;
    EXPECT_GT(lowest, 180) << "above the bar";
    run("v.fullscreen = false");
    shown(3);
    setWindowState({});
    setWindowActionHandler({});
}

TEST_F(LuaVideoTest, GivesThePictureOnScreen) {
    video->marked = true;
    video->rotation = Rotation::Clockwise90;
    run(R"(v = Video { "clip.mp4" }; root = Column { v }
           function take() got, failed = nil, nil; v:capture():next(function(p) got = p end, function(e) failed = e end) end
           take())");
    ASSERT_TRUE(until("failed"));
    check("failed == 'Video:capture: there is no picture yet'");
    ASSERT_TRUE(until("v.status == 'ready'"));
    run("v.position = 0.4");
    frames(20);
    run("take()");
    ASSERT_TRUE(until("got"));
    check("got.width == 6 and got.height == 8 and got.source:match('^picture:/%d+%.png$') and got.nothing == nil");
    check("tostring(got) == 'Picture (6 x 8)'");

    // To a file, as a PNG: the pixels that are on screen, the stored top left at the top right.
    const std::u8string folder = dir.path().generic_u8string();
    run(std::format("folder = [[{}]]; got:save(folder .. '/a.png'):next(function(p) saved = p end)",
                    std::string{folder.begin(), folder.end()}));
    ASSERT_TRUE(until("saved == folder .. '/a.png'"));
    std::ifstream in{dir.path() / "a.png", std::ios::binary};
    const std::string bytes{std::istreambuf_iterator<char>{in}, {}};
    const DecodedImage file = decodeImage(std::as_bytes(std::span{bytes}));
    ASSERT_TRUE(file.ok()) << file.error;
    EXPECT_FALSE(test::readExif(bytes)) << "a video's picture is no photo of now";
    ASSERT_EQ(file.width, 6);
    ASSERT_EQ(file.height, 8);
    for (std::size_t y = 0; y < 8; ++y)
        for (std::size_t x = 0; x < 6; ++x)
            EXPECT_EQ(file.rgba[(y * 6 + x) * 4], x >= 3 && y < 4 ? 255 : lumaOf(10)) << x << ", " << y;

    // In an Image, while it is kept.
    run(R"(shown = Image { source = got.source, width = 60, height = 80 }; root = Column { shown }; frozen = got
           got:encode("jpeg"):next(function(b) jpeg = b end))");
    ASSERT_TRUE(until("shown.status == 'ready' and jpeg"));
    frames(2);
    EXPECT_EQ(red(15, 60), lumaOf(10));
    EXPECT_EQ(red(45, 10), 255);
    check("jpeg:sub(1, 2) == '\\xFF\\xD8'");

    // What isn't asked for right, and what can't be written.
    check("not pcall(got.save, got, 'a.gif') and not pcall(got.save, got) and not pcall(got.encode, got, 'gif')");
    check("not pcall(got.save) and not pcall(got.save, io or {}, 'a.png')");
    run("got:save(folder .. '/no such folder/a.png'):next(nil, function(e) refused = e end)");
    ASSERT_TRUE(until("refused"));
    check("refused:find(\"can't save the picture to '\", 1, true) == 1");

    run("name = got.source; got = nil; frozen = nil; root = Column {}; shown = nil; collectgarbage(); collectgarbage()");
    frames(3);
    EXPECT_FALSE(m_h.resources().exists("picture:/1.png"));

    // Of a video that is only heard, or not there.
    run("v = Video {}; root = Column { v }; take()");
    ASSERT_TRUE(until("failed"));
}

TEST_F(LuaVideoTest, APictureIsReleased) {
    run(R"(v = Video { "clip.mp4" }; root = Column { v }
           function take() got = nil; v:capture():next(function(p) got = p end) end
           function kept(f) value, failed = nil, nil; f:next(function(x) value = x end, function(e) failed = e end) end)");
    ASSERT_TRUE(until("v.status == 'ready'"));
    run("v.position = 0.4");
    frames(20);
    EXPECT_EQ(heldPictureBytes(), 0U);
    // What a worker still has goes when it is done.
    const auto noneHeld = [&] {
        for (int i = 0; i < 1500 && heldPictureBytes() != 0; ++i) frame();
        return heldPictureBytes() == 0;
    };

    // At once, though a script still holds it, and as often as it likes.
    run("take()");
    ASSERT_TRUE(until("got"));
    run("width, height, source = got.width, got.height, got.source");
    EXPECT_EQ(heldPictureBytes(), static_cast<std::size_t>(video->width) * static_cast<std::size_t>(video->height) * 4);
    run("got:release()");
    EXPECT_EQ(heldPictureBytes(), 0U);
    run("got:release()");
    check("width > 0 and got.width == width and got.height == height and got.source == source");
    check("tostring(got) == ('Picture (%d x %d, released)'):format(width, height)");
    check("not pcall(got.release) and not pcall(got.release, {})");

    // Nothing is written of it, and the caller hears why.
    const std::u8string folder = dir.path().generic_u8string();
    run(std::format("folder = [[{}]]; kept(got:save(folder .. '/gone.png'))", std::string{folder.begin(), folder.end()}));
    ASSERT_TRUE(until("value or failed"));
    check("failed == 'Picture:save: the picture was released'");
    EXPECT_FALSE(std::filesystem::exists(dir.path() / "gone.png"));
    run("kept(got:encode('jpeg'))");
    ASSERT_TRUE(until("value or failed"));
    check("failed == 'Picture:encode: the picture was released'");
    run("root = Column { v, Image { got.source, onError = function(_, e) broken = e end } }");
    ASSERT_TRUE(until("broken"));
    check("broken == (\"image '%s' not found\"):format(got.source)");
    run("root = Column { v }");

    // A save under way has the pixels.
    run("take()");
    ASSERT_TRUE(until("got"));
    run("kept(got:save(folder .. '/kept.png')); got:release()");
    ASSERT_TRUE(until("value or failed"));
    check("value == folder .. '/kept.png'");
    std::ifstream in{dir.path() / "kept.png", std::ios::binary};
    const std::string bytes{std::istreambuf_iterator<char>{in}, {}};
    const DecodedImage file = decodeImage(std::as_bytes(std::span{bytes}));
    ASSERT_TRUE(file.ok()) << file.error;
    EXPECT_EQ(file.width, video->width);
    EXPECT_EQ(file.rgba[0], lumaOf(10));
    EXPECT_TRUE(noneHeld());

    // An Image that has it goes on showing it.
    run("take()");
    ASSERT_TRUE(until("got"));
    run("shown = Image { got.source, width = 60, height = 80 }; root = Column { shown }");
    ASSERT_TRUE(until("shown.status == 'ready'"));
    run("got:release()");
    EXPECT_TRUE(noneHeld());
    frames(5);
    check("shown.status == 'ready'");
    EXPECT_EQ(red(30, 40), lumaOf(10));

    // By the end of its block, also when an error is what ends it.
    run(R"(root = Column { v }
           kept(async(function()
               local picture <close> = await(v:capture())
               got = picture
               await(picture:save(folder .. '/no such folder/a.png'))
           end)()))");
    ASSERT_TRUE(until("value or failed"));
    check("tostring(failed):find('no such folder', 1, true) and tostring(got):find('released', 1, true)");
    EXPECT_TRUE(noneHeld());
}

// The captured picture in an Image looks as the video itself, point for point: turned, stretched, both; converted by the
// player or by the renderer's shader.
class LuaVideoCaptureTest : public LuaVideoTest, public ::testing::WithParamInterface<bool> {};
INSTANTIATE_TEST_SUITE_P(Converted, LuaVideoCaptureTest, ::testing::Bool(),
                         [](const auto& test) { return test.param ? "ByTheShader" : "ByThePlayer"; });

TEST_P(LuaVideoCaptureTest, IsWhatIsDrawn) {
    const test::FakeShaderPictures renderer;
    video->planes = GetParam();
    video->quartered = true;
    video->width = 24;
    video->height = 16;
    for (const int shownWidth : {24, 36, 12})
        for (const Rotation rotation :
             {Rotation::None, Rotation::Clockwise90, Rotation::Clockwise180, Rotation::Clockwise270}) {
            SCOPED_TRACE(std::format("{} wide, turn {}", shownWidth, static_cast<int>(rotation)));
            video->shownWidth = shownWidth;
            video->rotation = rotation;
            run("got = nil; v = Video { 'clip.mp4', width = 120, height = 96, fillMode = 'stretch' }; root = Column { "
                "v }");
            ASSERT_TRUE(until("v.status == 'ready'"));
            frames(10);
            const imlui::testing::RasterImage drawn = shot;
            run("v:capture():next(function(p) got = p end)");
            ASSERT_TRUE(until("got"));
            check("got.width == v.videoWidth and got.height == v.videoHeight");
            run("i = Image { got.source, width = 120, height = 96, fillMode = 'stretch' }; root = Column { i }");
            ASSERT_TRUE(until("i.status == 'ready'"));
            frames(2);
            // Clear of the quarters' borders, where one is stretched twice.
            std::set<int> seen;
            for (int y = 4; y < 96; y += 4)
                for (int x = 4; x < 120; x += 4) {
                    if (std::abs(x - 60) < 12 || std::abs(y - 48) < 12) continue;
                    const std::size_t at = (static_cast<std::size_t>(y + 8) * static_cast<std::size_t>(shot.width) +
                                            static_cast<std::size_t>(x + 8)) *
                                           4;
                    ASSERT_NEAR(shot.rgba[at], drawn.rgba[at], 1) << x << ", " << y;
                    seen.insert(drawn.rgba[at]);
                }
            EXPECT_EQ(seen.size(), 4U) << "every quarter was looked at";
        }
    EXPECT_EQ(renderer.counts->draws > 0, GetParam());
}

TEST_F(LuaVideoTest, FullScreenItCoversTheWindow) {
    std::vector<WindowAction> asked;
    setWindowActionHandler([&](WindowAction action) { asked.push_back(action); });
    // The host: does what was asked after a frame.
    const auto shown = [&](int n) {
        for (int i = 0; i < n; ++i) {
            frame();
            if (const auto r = takeWindowRequests(); r.fullscreen) setWindowState({.fullscreen = *r.fullscreen});
        }
    };
    const auto at = [&](int x, int y, int channel = 0) {
        return int{shot.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(shot.width) +
                              static_cast<std::size_t>(x)) * 4 + static_cast<std::size_t>(channel)]};
    };
    // The pictures are gray, the bar has the scheme's tint.
    const auto barShows = [&] { return std::abs(at(200, 298) - at(200, 298, 2)) > 2; };
    run(R"(changes = {}
           v = Video { "clip.mp4", width = 200, height = 160, controls = true, loop = true,
                       onFullscreenChanged = function(self, on) changes[#changes + 1] = on end }
           root = Column { Last { id = "last", v }, Text { "below" } })");
    check("v.fullscreen == false");
    ASSERT_TRUE(until("v.status == 'ready'"));
    shown(10);
    const auto* last = m_h.instance<test::LastItemProbe>("last");
    ASSERT_NE(last, nullptr);
    const ImVec2 size = last->size();

    run("v.fullscreen = true");
    shown(3);
    EXPECT_EQ(asked, std::vector{WindowAction::EnterFullscreen});
    EXPECT_TRUE(windowState().fullscreen);
    EXPECT_TRUE(fullscreenBorrowed());
    EXPECT_EQ(last->size().x, size.x) << "its place is kept";
    EXPECT_EQ(last->size().y, size.y);
    EXPECT_EQ(at(200, 5), lumaOf(0)); // 8 x 6 in 400 x 300: all of it
    EXPECT_EQ(at(395, 150), lumaOf(0));
    // Paused, the controls stay.
    m_h.advanceTime(5);
    shown(2);
    EXPECT_TRUE(barShows());
    // Playing they go after three seconds, the pointer with them, and come with it.
    run("v:play()");
    shown(2);
    m_h.advanceTime(2.5);
    shown(2);
    EXPECT_TRUE(barShows());
    m_h.advanceTime(0.5);
    shown(3);
    EXPECT_FALSE(barShows());
    EXPECT_EQ(ImGui::GetCurrentContext()->MouseCursor, ImGuiMouseCursor_None);
    ImGui::GetIO().AddMousePosEvent(200, 100);
    shown(1);
    ImGui::GetIO().AddMousePosEvent(210, 100);
    shown(2);
    EXPECT_TRUE(barShows());
    EXPECT_NE(ImGui::GetCurrentContext()->MouseCursor, ImGuiMouseCursor_None);

    // Escape leaves, and the window is as it was.
    press(ImGuiKey_Escape);
    shown(3);
    check("v.fullscreen == false and v.playing and #changes == 1 and changes[1] == false");
    EXPECT_EQ(asked, (std::vector{WindowAction::EnterFullscreen, WindowAction::ExitFullscreen}));
    EXPECT_FALSE(windowState().fullscreen);
    EXPECT_FALSE(fullscreenBorrowed());

    // A window that was full screen before stays so.
    setWindowState({.fullscreen = true});
    run("v.fullscreen = true");
    shown(3);
    EXPECT_FALSE(fullscreenBorrowed());
    run("v.fullscreen = false");
    shown(3);
    EXPECT_EQ(asked.size(), 2U);
    EXPECT_TRUE(windowState().fullscreen);
    setWindowState({});
    setWindowActionHandler({});
}

TEST_F(LuaVideoTest, FullScreenEndsWithTheWindowsAndWithItsElement) {
    std::vector<WindowAction> asked;
    setWindowActionHandler([&](WindowAction action) { asked.push_back(action); });
    const auto shown = [&](int n) {
        for (int i = 0; i < n; ++i) {
            frame();
            if (const auto r = takeWindowRequests(); r.fullscreen) setWindowState({.fullscreen = *r.fullscreen});
        }
    };
    run(R"(st = state { full = false, page = true, always = false }
           v = Video { "clip.mp4", fullscreen = bind(st, "full"), visible = bind(st, "page") }
           w = Video { "clip.mp4", fullscreen = function() return st.always end }
           root = Column { v, w })");
    shown(5);
    run("st.full = true");
    shown(3);
    EXPECT_TRUE(windowState().fullscreen);
    // The system, a browser or a script takes the window out of it.
    setWindowState({});
    shown(2);
    check("st.full == false");
    // Its page goes.
    run("st.full = true");
    shown(3);
    EXPECT_TRUE(windowState().fullscreen);
    run("st.page = false");
    shown(4);
    check("st.full == false");
    EXPECT_FALSE(windowState().fullscreen);
    // Another takes over.
    run("st.page = true; st.full = true");
    shown(3);
    run("st.always = true");
    shown(3);
    check("st.full == false");
    EXPECT_TRUE(windowState().fullscreen);
    // A function that still says so doesn't bring it back.
    press(ImGuiKey_Escape);
    shown(5);
    EXPECT_FALSE(windowState().fullscreen);
    run("st.always = false");
    shown(2);
    run("st.always = true");
    shown(3);
    EXPECT_TRUE(windowState().fullscreen);
    // Collected, or its script reloaded.
    run("root = Column {}; v = nil; w = nil; collectgarbage(); collectgarbage()");
    shown(3);
    EXPECT_FALSE(windowState().fullscreen);
    EXPECT_FALSE(fullscreenBorrowed());
    setWindowState({});
    setWindowActionHandler({});
}

TEST_F(LuaVideoTest, KeepsTheScreenOnWhileItIsWatched) {
    static std::vector<bool> asked;
    asked.clear();
    platform::setOsServices({.keepScreenOn = [](bool on) { asked.push_back(on); }});
    video->seconds = video->soundSeconds = video->duration = 4;
    run(R"(st = state { shown = true }
           v = Video { "clip.mp4", visible = bind(st, "shown") }
           w = Video { "clip.mp4", loop = true }
           root = Column { v, w })");
    ASSERT_TRUE(until("v.status == 'ready' and w.status == 'ready'"));
    frames(5);
    EXPECT_TRUE(asked.empty());
    run("v:play()");
    frames(5);
    EXPECT_EQ(asked, std::vector{true});
    run("w:play()");
    frames(5);
    EXPECT_EQ(screenHolds(), 2);
    run("v:pause()");
    frames(3);
    EXPECT_EQ(screenHolds(), 1);
    run("w:pause()");
    frames(3);
    EXPECT_EQ(asked, (std::vector{true, false}));
    // Hidden it plays on, unseen.
    run("v:play()");
    frames(5);
    run("st.shown = false");
    frames(5);
    check("v.playing");
    EXPECT_EQ(asked, (std::vector{true, false, true, false}));
    run("st.shown = true");
    frames(5);
    EXPECT_EQ(screenHolds(), 1);
    ASSERT_TRUE(until("not v.playing"));
    frames(3);
    EXPECT_EQ(screenHolds(), 0) << "ended";
    // Sound alone has nothing to see, nor has a video that goes while it plays.
    run("w:play()");
    frames(5);
    EXPECT_EQ(screenHolds(), 1);
    run("root = Column {}; v = nil; w = nil; collectgarbage(); collectgarbage()");
    frames(3);
    EXPECT_EQ(screenHolds(), 0);
    video->hasVideo = false;
    video->width = video->height = 0;
    run("v = Video { 'clip.mp4', autoplay = true }; root = Column { v }");
    ASSERT_TRUE(until("v.position > 0.2"));
    EXPECT_EQ(screenHolds(), 0);
    platform::setOsServices({});
}

TEST_F(LuaVideoTest, IsShownUpright) {
    struct Turn {
        Rotation rotation;
        ImVec2 white; ///< the quarter where the stored top left comes to lie, in an upright 60 x 60
    };
    video->marked = true;
    for (const Turn& turn : {Turn{Rotation::None, {15, 15}}, Turn{Rotation::Clockwise90, {45, 15}},
                             Turn{Rotation::Clockwise180, {45, 45}}, Turn{Rotation::Clockwise270, {15, 45}}}) {
        video->rotation = turn.rotation;
        for (const char* rounding : {"0", "4"}) {
            run(std::format("v = Video {{ 'clip.mp4', width = 60, height = 60, fillMode = 'stretch', rounding = {} }}; "
                            "root = Column {{ v }}", rounding));
            ASSERT_TRUE(until("v.status == 'ready'"));
            frames(10);
            for (const ImVec2 at : {ImVec2{15, 15}, ImVec2{45, 15}, ImVec2{15, 45}, ImVec2{45, 45}})
                EXPECT_EQ(red(at.x, at.y) == 255, at.x == turn.white.x && at.y == turn.white.y)
                    << static_cast<int>(turn.rotation) << " at " << at.x << ", " << at.y;
        }
        const bool sideways = turn.rotation == Rotation::Clockwise90 || turn.rotation == Rotation::Clockwise270;
        check(sideways ? "v.videoWidth == 6 and v.videoHeight == 8" : "v.videoWidth == 8 and v.videoHeight == 6");
    }
}

TEST_F(LuaVideoTest, ItsControlsPlayAndSeek) {
    run(R"(v = Video { "clip.mp4", controls = true, width = 320, height = 200 }
           root = Column { Last { id = "last", v } })");
    ASSERT_TRUE(until("v.status == 'ready'"));
    frames(5);
    const auto* last = m_h.instance<test::LastItemProbe>("last");
    ASSERT_NE(last, nullptr);
    EXPECT_EQ(last->size().x, 320);
    EXPECT_EQ(last->size().y, 200);
    const float barY = last->max().y - 20;
    m_h.click("root", last->min().x + 20, barY, 2);
    check("v.playing");
    ASSERT_TRUE(until("v.position > 0.1"));
    m_h.click("root", last->min().x + 20, barY, 2);
    check("not v.playing");
    m_h.click("root", last->min().x + 170, barY, 2);
    frames(20);
    check("v.position > 0.5 and v.position < 0.95 and not v.playing");
    // Full screen, and mute before it.
    m_h.click("root", last->max().x - 60, barY, 2);
    check("v.muted and v.volume == 1");
    m_h.click("root", last->max().x - 60, barY, 2);
    check("not v.muted");
    m_h.click("root", last->max().x - 20, barY, 2);
    check("v.fullscreen");
    m_h.click("root", 400 - 12 - 20, 300 - 12 - 20, 2);
    check("not v.fullscreen");
    // Before the first picture, and without a source: the transport alone.
    run("v.source = ''; v.height = nil");
    frames(3);
    EXPECT_LT(last->size().y, 60);
    EXPECT_EQ(last->size().x, 320);
}

// Its slider shows the place and takes neither the pointer nor the keyboard, as soon as it is known, in every design
// and in a terminal.
TEST_F(LuaVideoTest, ItsSliderIsDisabledWhereItCantSeek) {
    video->seconds = video->soundSeconds = video->duration = 60;
    const auto clickSlider = [&] {
        run("r = ui.rectOf(v, 'position'); x, y = r.x + r.width * 0.75, r.y + r.height / 2");
        for (const std::string_view down : {"false", "true", "false"}) {
            run(std::format("ui.native.injectMouse(x, y, {})", down));
            frame();
        }
        frames(10);
    };
    for (const std::string_view where : {"material", "fluent", "terminal"})
        for (const auto seeking : {FakeVideo::Seeks::Work, FakeVideo::Seeks::Refused, FakeVideo::Seeks::RefusedLate}) {
            SCOPED_TRACE(std::format("{}, {}", where, static_cast<int>(seeking)));
            video->seeking = seeking;
            m_h.renderer().setCharacters(where == "terminal");
            run(std::format("ui.inTerminal = {}", where == "terminal"));
            if (where != "terminal") run(std::format("theme {{ design = '{}' }}", where));
            run(R"(if v then v:pause() end
                   v = Video { "clip.mp4", controls = true, width = 360, height = 200, playing = true }
                   root = Column { v })");
            ASSERT_TRUE(until("v.position > 0.2"));
            if (seeking == FakeVideo::Seeks::RefusedLate) { // found out by the first try
                clickSlider();
                ASSERT_TRUE(until("v.position < 30"));
            }
            const std::size_t sought = video->seeksSoFar().size();
            run("moved = 0; v.onPositionChanged = function(self, at) if at > 30 then moved = moved + 1 end end");
            clickSlider();
            if (seeking == FakeVideo::Seeks::Work) {
                check("moved > 0 and v.position > 40");
                continue;
            }
            check("moved == 0 and v.playing and v.position > 0.2 and v.position < 30 and v.status == 'ready'");
            EXPECT_EQ(video->seeksSoFar().size(), sought);
            run("r = ui.rectOf(v, 'play'); x, y = r.x + r.width / 2, r.y + r.height / 2");
            for (const std::string_view down : {"false", "true", "false"}) {
                run(std::format("ui.native.injectMouse(x, y, {})", down));
                frame();
            }
            check("not v.playing"); // the others are as ever
        }
    m_h.renderer().setCharacters(false);
    run("ui.inTerminal = nil");
}

TEST_F(LuaVideoTest, ItsControlsTurnTheSubtitlesOffAndOn) {
    dir.write("text.srt", "1\n00:00:00,000 --> 00:00:09,000\nAlways\n");
    dir.write("other.srt", "1\n00:00:00,000 --> 00:00:09,000\nOther\n");
    run(R"(changes = {}; st = state { show = true }
           v = Video { "clip.mp4", controls = true, width = 384, height = 200, showSubtitles = bind(st, "show"),
                       onShowSubtitlesChanged = function(self, on) changes[#changes + 1] = on end }
           root = Column { v }
           function has(part) return ui.rectOf(v, part) ~= nil end
           function middle(part) local r = ui.rectOf(v, part); return r.x + r.width / 2, r.y + r.height / 2 end)");
    const auto click = [&](std::string_view part) {
        for (const std::string_view down : {"false", "true", "false"}) {
            run(std::format("x, y = middle('{}'); ui.native.injectMouse(x, y, {})", part, down));
            frame();
        }
        frame();
    };
    const auto parkMouse = [&] {
        run("ui.native.injectMouse(5, 290)");
        frames(30); // the hover fades
    };
    ASSERT_TRUE(until("v.status == 'ready'"));
    parkMouse();
    check("v.showSubtitles and not has('subtitles')");
    for (const std::string_view part : {"play", "position", "mute", "fullscreen"})
        check(std::format("has('{}')", part));
    const std::vector<std::uint8_t> without = shot.rgba;

    run("v.subtitles = 'text.srt'");
    ASSERT_TRUE(until("has('subtitles')"));
    check("v.subtitleText == 'Always'");
    parkMouse();
    const std::vector<std::uint8_t> on = shot.rgba;
    click("subtitles");
    check("st.show == false and #changes == 1 and changes[1] == false");
    check("v.subtitleText == 'Always'");
    parkMouse();
    // It looks different: compared in the bar alone, as the text over the picture went too.
    const auto barDiffers = [&](const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
        const std::size_t from = static_cast<std::size_t>(shot.width) * 4 * 170;
        return !std::ranges::equal(std::span{a}.subspan(from), std::span{b}.subspan(from));
    };
    EXPECT_TRUE(barDiffers(on, shot.rgba));
    click("subtitles");
    check("st.show and #changes == 2 and changes[2]");
    parkMouse();
    EXPECT_FALSE(barDiffers(on, shot.rgba));
    run("st.show = false");
    parkMouse();
    EXPECT_TRUE(barDiffers(on, shot.rgba));
    // The others are where they say.
    click("mute");
    check("v.muted");
    click("mute");
    click("play");
    check("v.playing");
    click("play");
    run("st.show = true; v:stop()");

    // Another file: it stays. One that can't be read, or none: gone, all as it was.
    run("v.subtitles = 'other.srt'");
    for (int i = 0; i < 1000 && !holds("v.subtitleText == 'Other'"); ++i) {
        frame();
        ASSERT_TRUE(holds("has('subtitles')"));
    }
    run("v.subtitles = 'clip.mp4'");
    ASSERT_TRUE(until("not has('subtitles')"));
    EXPECT_EQ(luaui::errors().size(), 1U);
    luaui::clearErrors();
    run("v.subtitles = 'text.srt'");
    ASSERT_TRUE(until("has('subtitles')"));
    run("v.subtitles = ''");
    ASSERT_TRUE(until("not has('subtitles')"));
    parkMouse();
    EXPECT_EQ(without, shot.rgba);

    // A sound's player has none.
    run("root = Column { AudioPlayer { id = 'sound', controls = true, width = 480 } }");
    frames(2);
    check("ui.rectOf('sound', 'mute') and not ui.rectOf('sound', 'subtitles')");
}

// Narrower and narrower: the volume's slider goes first, then the subtitles' button, then what went before there was
// one.
TEST_F(LuaVideoTest, ANarrowTransportDropsTheVolumeThenTheSubtitles) {
    dir.write("text.srt", "1\n00:00:00,000 --> 00:00:09,000\nAlways\n");
    run(R"(v = Video { "clip.mp4", controls = true, height = 200, width = 480, subtitles = "text.srt" }
           w = Video { "clip.mp4", controls = true, height = 80, width = 480 }
           root = Column { v, w }
           function has(e, part) return ui.rectOf(e, part) ~= nil end)");
    ASSERT_TRUE(until("has(v, 'subtitles')"));
    // The widest each is gone at; and nothing lies over another, or past the end.
    run("gone = { v = {}, w = {} }");
    for (int width = 480; width > 100; width -= 4) {
        run(std::format("v.width = {0}; w.width = {0}", width));
        frame();
        run(R"(for name, e in pairs { v = v, w = w } do
                   local before = 0
                   for _, part in ipairs { "play", "position", "mute", "volume", "subtitles", "fullscreen" } do
                       local r = ui.rectOf(e, part)
                       if r then
                           assert(r.x >= before - 0.5, part .. " at " .. e.width)
                           before = r.x + r.width
                       else
                           gone[name][part] = gone[name][part] or e.width
                       end
                   end
                   local r = ui.rectOf(e)
                   assert(before <= r.x + r.width + 0.5, "past its end at " .. e.width)
               end)");
    }
    check("gone.v.volume > gone.v.subtitles and gone.v.subtitles > gone.v.mute");
    check("gone.v.mute == gone.w.mute and gone.w.volume < gone.v.volume"); // as without subtitles, but for the volume
    check("not gone.v.play and not gone.v.position and not gone.v.fullscreen");
    check("gone.v.subtitles < 320"); // at the natural width it is there
}

TEST_F(LuaVideoTest, ItsPlayButtonTriesAgainAfterAnError) {
    video->openError = "no decoder for this";
    run(R"(v = Video { "clip.mp4", controls = true, width = 320, height = 200,
                       onError = function(self, message) errors[#errors + 1] = message end }
           root = Column { Last { id = "last", v } })");
    ASSERT_TRUE(until("#errors == 1"));
    frames(5);
    const auto* last = m_h.instance<test::LastItemProbe>("last");
    ASSERT_NE(last, nullptr);
    const float barY = last->max().y - 20;
    m_h.click("root", last->min().x + 220, barY, 2); // the slider is disabled
    frames(5);
    check("v.status == 'error' and v.position == 0 and #errors == 1");
    m_h.click("root", last->min().x + 20, barY, 2);
    ASSERT_TRUE(until("#errors == 2"));
    check("v.status == 'error' and not v.playing");
    frames(5);
    check("#errors == 2");
    video->openError.clear();
    m_h.click("root", last->min().x + 20, barY, 2);
    ASSERT_TRUE(until("v.status == 'ready' and v.playing and v.position > 0"));
    check("#errors == 2");
}

TEST_F(LuaVideoTest, InATerminalItIsSoundAndText) {
    m_h.renderer().setCharacters(true);
    run(R"(ui.inTerminal = true
           v = Video { "clip.mp4", alt = "A clip", autoplay = true, onEnded = function() ended = ended + 1 end }
           root = Column { Last { id = "last", v } })");
    ASSERT_TRUE(until("v.position > 0.3"));
    EXPECT_GT(peak, 0);
    const auto* last = m_h.instance<test::LastItemProbe>("last");
    ASSERT_NE(last, nullptr);
    EXPECT_GT(last->size().x, 20);
    ASSERT_TRUE(until("ended == 1"));
    EXPECT_EQ(video->pictures, 0);
    EXPECT_EQ(screenHolds(), 0);
    run("v.fullscreen = true; v.poster = 'none.png'"); // nothing here
    frames(3);
    EXPECT_EQ(ImGui::FindWindowByName("###fullScreen"), nullptr);
    EXPECT_GT(last->size().x, 20);
    run("v.alt = ''");
    frames(2);
    EXPECT_EQ(last->size().y, 0);
    // Its subtitles are a line, whose place is kept while there is none.
    dir.write("text.srt", "1\n00:00:00,300 --> 00:00:00,600\nTwo\nlines\n");
    run("texts = 0; v.onSubtitleTextChanged = function() texts = texts + 1 end; v.subtitles = 'text.srt'; v.position = 0");
    frames(20);
    const float line = last->size().y;
    EXPECT_GT(line, 0);
    EXPECT_EQ(last->size().x, 0);
    run("v.position = 0.4");
    ASSERT_TRUE(until("v.subtitleText == 'Two\\nlines'"));
    frames(3);
    EXPECT_GT(last->size().x, 20);
    EXPECT_EQ(last->size().y, line);
    run("v:capture():next(nil, function(e) failed = e end)");
    ASSERT_TRUE(until("failed"));
    // Nothing else asks for frames there: the text's own times do.
    run("v.position = 0; texts = 0; v:play()");
    frame();
    clearFrameRequests();
    frame();
    EXPECT_LT(secondsUntilFrame(), 0.31);
    ASSERT_TRUE(until("texts == 2"));
    run("v.showSubtitles = false");
    frames(2);
    EXPECT_EQ(last->size().y, 0);
    // The transport's button brings them back.
    run("v.controls = true");
    frames(2);
    run("assert(not ui.rectOf(v, 'fullscreen')); r = ui.rectOf(v, 'subtitles'); x, y = r.x + 5, r.y + 5");
    for (const std::string_view down : {"false", "true", "false"}) {
        run(std::format("ui.native.injectMouse(x, y, {})", down));
        frame();
    }
    check("v.showSubtitles");
    m_h.renderer().setCharacters(false);
}

// A silent one has neither pictures nor sound there: its time goes on all the same, round after round.
TEST_F(LuaVideoTest, InATerminalASilentOneLoops) {
    m_h.renderer().setCharacters(true);
    video->hasAudio = false;
    run(R"(ui.inTerminal = true; rounds, before = 0, 0
           v = Video { "clip.mp4", loop = true, autoplay = true, controls = true,
                       onPositionChanged = function(self, at)
                           if at < before then rounds = rounds + 1 end
                           before = at
                       end,
                       onEnded = function() ended = ended + 1 end }
           root = Column { v })");
    ASSERT_TRUE(until("rounds == 3"));
    check("v.playing and ended == 0 and v.status == 'ready'");
    run("v.loop = false");
    ASSERT_TRUE(until("ended == 1"));
    m_h.renderer().setCharacters(false);
}

TEST_F(LuaVideoTest, HiddenItPlaysOn) {
    video->seconds = video->soundSeconds = video->duration = 3;
    run(R"(s = state { shown = true }
           v = Video { "clip.mp4", autoplay = true, visible = bind(s, "shown") }
           root = Column { v })");
    ASSERT_TRUE(until("v.position > 0.3"));
    run("s.shown = false");
    ASSERT_TRUE(until("v.position > 1.5"));
    EXPECT_GT(peak, 0);
    run("s.shown = true");
    frames(12);
    EXPECT_GT(red(4, 3), lumaOf(35));
    EXPECT_LT(red(4, 3), lumaOf(74));
}

TEST_F(LuaVideoTest, PausesWhenItsContainerDropsIt) {
    run(R"(s = state { count = 1 }
           root = Column { Repeater { model = function() return s.count end, delegate = function()
               v = Video { "clip.mp4", loop = true, autoplay = true }
               return v end } })");
    ASSERT_TRUE(until("v and v.position > 0.2"));
    run("s.count = 0");
    frames(3);
    EXPECT_EQ(peak, 0);
    check("v.playing == false and v.position > 0");
    run("v = nil; collectgarbage(); collectgarbage()");
    for (int i = 0; i < 2000 && video->decoders > 0; ++i) frame();
    EXPECT_EQ(video->decoders, 0) << "collected: its decoder is gone";
}

TEST_F(LuaVideoTest, AReloadWhilePlaying) {
    constexpr std::string_view script = R"(errors = {}; ended = 0
        v = Video { "clip.mp4", loop = true, autoplay = true }
        root = Column { v })";
    EXPECT_EQ(m_h.reload(script), "");
    ASSERT_TRUE(until("v.position > 0.2"));
    EXPECT_EQ(m_h.reload(script), "");
    for (int i = 0; i < 2000 && video->decoders != 1; ++i) frame();
    EXPECT_EQ(video->decoders, 1) << "the old script's is gone";
    ASSERT_TRUE(until("v.position > 0.2"));
    // One whose decoder stalls doesn't hold the reload up.
    video->set(&FakeVideo::stalls, true);
    frames(5);
    EXPECT_EQ(m_h.reload("errors = {}; root = Column {}"), "");
    for (int i = 0; i < 2000 && video->decoders > 0; ++i) frame();
    EXPECT_EQ(video->decoders, 0);
    // A failed reload stops the old script's sounds; its video plays on.
    video->set(&FakeVideo::stalls, false);
    EXPECT_EQ(m_h.reload(script), "");
    ASSERT_TRUE(until("v.position > 0.2"));
    audio::newState();
    frames(3);
    run("at = v.position");
    ASSERT_TRUE(until("math.abs(v.position - at) > 0.2"));
    EXPECT_GT(peak, 0);
}
