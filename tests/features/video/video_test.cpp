// Tests for the Video element (imlui.features.video.video) in scripts, with a made-up video (imlui.test.fake_video), the
// audio feature offline and the harness's clock: its properties, methods and events, what it opens, how it is drawn,
// its controls, reloads and the way out of the tree.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.audio.service;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.player;
import imlui.lua.errors;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.resources.embedded_mount;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.test.fake_video;
import imlui.testing.headless_frame;
import imlui.test.last_item_probe;
import imlui.test.temp_dir;
import imlui.testing.rasterizer;
import imlui.ui.elements.slider;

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
        setDecoderFactory([this] { return std::make_unique<FakeDecoder>(video); });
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
        const std::vector<float> sound = audio::renderOffline(800);
        peak = std::ranges::max(sound);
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
    // Before the first picture, and without a source: the transport alone.
    run("v.source = ''; v.height = nil");
    frames(3);
    EXPECT_LT(last->size().y, 60);
    EXPECT_EQ(last->size().x, 320);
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
    run("v.alt = ''");
    frames(2);
    EXPECT_EQ(last->size().y, 0);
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
