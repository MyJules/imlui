// Tests for the video feature's player (imlui.features.video.player) and its sound ring, with a made-up video
// (imlui.test.fake_video), the audio feature offline and a simulated clock: what is seen and heard at each time, seeks,
// loops, the end, errors, a hidden video, a stalled decoder. The decoder's thread is a real one: the tests give it real
// time to work in, and hold whatever it makes of it.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.audio.mixer;
import imlui.features.audio.service;
import imlui.features.video.decode_threads;
import imlui.features.video.decoder;
import imlui.features.video.decoder_maker;
import imlui.features.video.feeder;
import imlui.features.video.frame;
import imlui.features.video.player;
import imlui.features.video.player_state;
import imlui.features.video.sound_ring;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.test.fake_video;
import imlui.test.log_capture;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;

using namespace imlui;
using namespace imlui::video;
using imlui::test::FakeDecoder;
using imlui::test::FakeVideo;
using imlui::test::lumaOf;

namespace {

constexpr double noFrame = std::numeric_limits<double>::infinity();

double ringTestNow = 0;
double ringTestClock() { return ringTestNow; }

std::vector<float> ramp(std::size_t frames, float from) {
    std::vector<float> samples;
    for (std::size_t i = 0; i < frames; ++i)
        samples.insert(samples.end(), 2, from + static_cast<float>(i));
    return samples;
}

/// A player as an element has it, in an app that renders the frames asked for and nothing else.
struct Seen {
    std::unique_ptr<Player> player;
    bool rendered = true;
    float x = 0;
    int red = -1; ///< of the picture on screen
};

class PlayerTest : public ::testing::Test {
protected:
    static constexpr double step = 0.01;
    /// A video that isn't rendered any more is hidden from its third update on, which come up to 1/15, 1/4 and 1/15 of
    /// a second after one another: later than this it asks for no frames.
    static constexpr double noticesHidden = 0.5;
    /// Several times what the sound waits for the first picture of a new place: a second.
    static constexpr int mostWaitsInVain = 20;

    void SetUp() override {
        audio::newState();
        audio::setOffline(true);
        setDecoderFactory([this](bool gpu) { return std::make_unique<FakeDecoder>(video, gpu); });
        frame();
        runPosted();
        clearFrameRequests();
        frames = 0;
    }
    void TearDown() override {
        seen.clear();
        EXPECT_TRUE(eventually([] { return closingThreadCount() == 0; }));
        EXPECT_EQ(video->decoders, 0);
        (void)audio::renderOffline(0);
        audio::setOffline(false);
        setDecoderFactory({});
        runPosted();
        clearFrameRequests();
    }

    Seen& open(const Player::Options& options = {}) {
        auto& s = *seen.emplace_back(std::make_unique<Seen>());
        s.x = static_cast<float>(seen.size() - 1) * 10;
        s.player = std::make_unique<Player>(MediaSource{.kind = kind, .name = "fake"}, options);
        requestFrame();
        return s;
    }
    Seen& openReady(const Player::Options& options = {}) {
        Seen& s = open(options);
        EXPECT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Ready && s.red >= 0; }));
        return s;
    }

    void frame() {
        beginFrameRequests();
        h.renderFrame("nothing");
        ++frames;
    }
    /// One hundredth of a second: the device takes its sound, and the frame is rendered that was asked for by then.
    void tick() {
        const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds{500};
        while (std::chrono::steady_clock::now() < until) std::this_thread::yield();
        if (patient) waitForSound();
        heard = deviceRuns ? audio::renderOffline(static_cast<std::size_t>(step * audio::mixRate)) : std::vector<float>{};
        h.advanceTime(step);
        advanceRealTime(step); // as in an app, where the clocks are one
        video->tell(clockTime());
        runPosted();
        if (secondsUntilFrame() <= 0) frame();
        if (eachTick) eachTick();
    }
    /// Real time for the decode thread to bring sound. One that waits for the app's time brings none, however long:
    /// that is told rather than waited out at every tick.
    void waitForSound() {
        const auto isShort = [&] { return std::ranges::any_of(seen, &PlayerTest::soundIsShort); };
        for (int i = 0; i < 200 && isShort(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds{1});
        waitsInVain = isShort() ? waitsInVain + 1 : 0;
        if (waitsInVain < mostWaitsInVain) return;
        patient = false;
        ADD_FAILURE() << "no sound came in real time at " << clockTime();
    }
    void play(double seconds) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds / step)); ++i) tick();
    }
    bool playUntil(const std::function<bool()>& done, double seconds = 20) {
        for (int i = 0; i < static_cast<int>(seconds / step); ++i) {
            if (done()) return true;
            tick();
        }
        return done();
    }
    static bool soundIsShort(const std::unique_ptr<Seen>& s) {
        return s->player && s->player->playing() && s->player->soundAhead() < 0.05 &&
               s->player->position() < s->player->duration() - 0.1;
    }
    /// Real time for the threads, none for the app.
    static bool eventually(const std::function<bool()>& done) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while (std::chrono::steady_clock::now() < until) {
            runPosted();
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        return false;
    }
    /// Real time for the decode thread to get as far as it goes, none for the app and no frame. Too little on a busy
    /// machine: a test may only be easier to pass for it.
    static void decodeAhead() {
        std::this_thread::sleep_for(std::chrono::milliseconds{50});
        runPosted();
    }
    /// The video's time of the last sample heard; -1 for silence.
    [[nodiscard]] double heardTime() const {
        if (heard.empty() || heard.back() == 0) return -1;
        return static_cast<double>(heard.back()) * test::secondsPerSample;
    }
    /// Which of two tracks was heard last; -1 for silence.
    [[nodiscard]] int heardTrack() const {
        if (heardTime() < 0) return -1;
        return heard[heard.size() - 2] < 0 ? 1 : 0;
    }
    [[nodiscard]] double pictureTime(const Seen& s) const {
        return video->pictureFrom + (s.red - lumaOf(0)) / video->rate;
    }

    std::shared_ptr<FakeVideo> video = std::make_shared<FakeVideo>();
    std::vector<std::unique_ptr<Seen>> seen;
    std::vector<float> heard;
    std::function<void()> eachTick;
    MediaSource::Kind kind = MediaSource::Kind::File;
    bool deviceRuns = true;
    int maxTextureSize = 0; ///< 0: not known
    bool patient = false; ///< time stands until there is sound to play: this machine may be busy
    int waitsInVain = 0;  ///< waitForSound()'s, one after another
    int frames = 0;
    imlui::testing::HeadlessFrame h{imlui::testing::HeadlessFrame::Options{
        .width = 60,
        .height = 40,
        .deltaTime = 1e-6F,
        .textureBackend = true,
        .keepTextures = true,
        .afterTree =
            [this] {
                for (const auto& s : seen) {
                    if (!s->player) continue;
                    s->player->update(clockTime());
                    if (!s->rendered) continue;
                    s->player->present(maxTextureSize);
                    if (s->player->picture().texture().width() == 0) continue;
                    ImGui::GetForegroundDrawList()->AddImage(s->player->picture().texture().texture(), {s->x, 0},
                                                             {s->x + 8, 6});
                }
            },
        .afterRender =
            [this] {
                const auto shot = imlui::testing::rasterize(*ImGui::GetDrawData(), h.textures());
                for (const auto& s : seen)
                    if (s->player && s->rendered && s->player->picture().texture().width() > 0)
                        s->red = shot.rgba[static_cast<std::size_t>(s->x) * 4];
            }}};
};

} // namespace

TEST(VideoSoundRing, HandsOutWhatWasWrittenAndTellsTheTime) {
    ringTestNow = 100;
    SoundRing ring{5.0, &ringTestClock};
    EXPECT_EQ(ring.room(), SoundRing::capacity);
    EXPECT_DOUBLE_EQ(ring.time(), 5.0);
    std::vector<float> out(sampleCount(480));

    // Too little to start with: silence, and the clock stands.
    EXPECT_EQ(ring.write(ramp(100, 1)), 100U);
    EXPECT_EQ(ring.read(out.data(), 480), 480U);
    EXPECT_EQ(out[0], 0);
    ringTestNow += 1;
    EXPECT_DOUBLE_EQ(ring.time(), 5.0);

    EXPECT_EQ(ring.write(ramp(SoundRing::resumeFrames, 101)), SoundRing::resumeFrames);
    EXPECT_EQ(ring.read(out.data(), 480), 480U);
    EXPECT_EQ(out[0], 1);
    EXPECT_EQ(out[sampleCount(479) + 1], 480);
    EXPECT_DOUBLE_EQ(ring.time(), 5.0);
    ringTestNow += 0.004;
    EXPECT_NEAR(ring.time(), 5.004, 1e-9);
    ringTestNow += 1; // the device stopped: no further than what it took
    EXPECT_NEAR(ring.time(), 5.01, 1e-9);
    EXPECT_NEAR(ring.handedUntil(), 5.01, 1e-9);
}

TEST(VideoSoundRing, IsBoundedAndGoesRound) {
    SoundRing ring{0, &ringTestClock};
    std::vector<float> out(sampleCount(1000));
    float next = 1;
    float expected = 1;
    for (int i = 0; i < 60; ++i) {
        next += static_cast<float>(ring.write(ramp(1100, next)));
        ASSERT_LE(ring.room(), SoundRing::capacity);
        const bool started = i >= 4; // resumeFrames are there
        ASSERT_EQ(ring.read(out.data(), 1000), 1000U);
        if (!started) continue;
        for (std::size_t f = 0; f < 1000; ++f, ++expected) ASSERT_EQ(out[sampleCount(f)], expected) << i;
    }
    while (ring.room() > 0) (void)ring.writeSilence(5000);
    EXPECT_EQ(ring.write(ramp(10, 0)), 0U);
}

TEST(VideoSoundRing, EndsAfterTheLastSample) {
    ringTestNow = 0;
    SoundRing ring{0, &ringTestClock};
    std::vector<float> out(sampleCount(480));
    (void)ring.write(ramp(500, 1));
    ring.finish(); // little, but no more comes
    EXPECT_FALSE(ring.drained());
    EXPECT_EQ(ring.read(out.data(), 480), 480U);
    EXPECT_EQ(out[0], 1);
    EXPECT_EQ(ring.read(out.data(), 480), 20U);
    EXPECT_TRUE(ring.drained());
    EXPECT_EQ(ring.read(out.data(), 480), 0U);
    ringTestNow = 1;
    EXPECT_NEAR(ring.time(), 500.0 / audio::mixRate, 1e-9);
}

TEST(VideoSoundRing, GivesTheLittleItHasWhenItsWriterWaits) {
    SoundRing ring{0, &ringTestClock};
    std::vector<float> out(sampleCount(480));
    (void)ring.write(ramp(480, 1));
    ring.setWriterWaits(true);
    EXPECT_EQ(ring.read(out.data(), 480), 480U);
    EXPECT_EQ(out[0], 1);
}

TEST(VideoSoundRing, TellsTheVideosTimeAtARate) {
    ringTestNow = 0;
    SoundRing ring{5.0, &ringTestClock};
    ring.setRate(2);
    std::vector<float> out(sampleCount(480));
    (void)ring.write(ramp(SoundRing::capacity, 1));
    double before = ring.time();
    for (int i = 0; i < 12; ++i) {
        ASSERT_EQ(ring.read(out.data(), 480), 480U);
        ringTestNow += 0.005;
        EXPECT_NEAR(ring.time() - before, i == 0 ? 0.01 : 0.02, 1e-6) << i; // half a read further, at twice the pace
        before = ring.time();
        EXPECT_NEAR(ring.handedUntil(), 5.0 + (i + 1) * 0.02, 1e-6) << i;
        ringTestNow += 0.005;
    }
    ring.finish();
    int reads = 0;
    while (ring.read(out.data(), 480) == 480) ASSERT_LT(++reads, 100);
    EXPECT_TRUE(ring.drained());
    ringTestNow += 1;
    EXPECT_NEAR(ring.time(), 5.0 + static_cast<double>(SoundRing::capacity) / audio::mixRate, 1e-6);
}

TEST(VideoPictures, GiveWayToTheSoundOnASlowPc) {
    // Fast enough: none is left out, not even while the sound is short.
    EXPECT_FALSE(pictureGivesWay(0.13, 0.033, 0.003));
    EXPECT_FALSE(pictureGivesWay(0, 0.033, 0.003));
    // 70 ms a picture: only while enough sound waits, and then every other moment at the least.
    EXPECT_FALSE(pictureGivesWay(0.2, 0.033, 0.07));
    EXPECT_TRUE(pictureGivesWay(0.05, 0.033, 0.07));
    EXPECT_FALSE(pictureGivesWay(0.05, 0.15, 0.07));
    // Far too slow: two a second.
    EXPECT_TRUE(pictureGivesWay(0.3, 0.4, 2));
    EXPECT_FALSE(pictureGivesWay(0.3, 0.5, 2));
}

TEST_F(PlayerTest, OpensPausedOnItsFirstPicture) {
    video->rotation = Rotation::Clockwise90;
    Seen& s = open();
    EXPECT_EQ(s.player->status(), Player::Status::Loading);
    ASSERT_TRUE(playUntil([&] { return s.red >= 0; }));
    EXPECT_EQ(s.player->status(), Player::Status::Ready);
    EXPECT_EQ(s.red, lumaOf(0));
    EXPECT_EQ(s.player->duration(), 1);
    EXPECT_EQ(s.player->info().width, 8);
    EXPECT_EQ(s.player->picture().rotation(), Rotation::Clockwise90);
    play(0.5);
    const int before = frames;
    play(2);
    EXPECT_EQ(frames, before) << "paused: no frames";
    EXPECT_EQ(secondsUntilFrame(), noFrame);
    EXPECT_EQ(s.player->position(), 0);
    EXPECT_EQ(s.red, lumaOf(0));
    EXPECT_EQ(heardTime(), -1);
}

TEST_F(PlayerTest, PicturesFollowTheSound) {
    video->seconds = video->soundSeconds = video->duration = 2;
    Seen& s = openReady();
    s.player->setPlaying(true);
    int checks = 0;
    eachTick = [&] {
        if (heardTime() < 0 || !s.player->playing()) return;
        ++checks;
        // A picture's length, and the hundredth between two looks.
        EXPECT_NEAR(pictureTime(s) + 0.5 / video->rate, heardTime(), 0.5 / video->rate + 2 * step);
        EXPECT_NEAR(s.player->position(), heardTime(), 0.08);
    };
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_GT(checks, 150);
    EXPECT_EQ(s.red, lumaOf(49));
    EXPECT_FALSE(s.player->playing());
    EXPECT_EQ(s.player->position(), 2);
    EXPECT_FALSE(s.player->takeEnded());
    EXPECT_EQ(s.player->picture().error(), "");
    play(0.1);
    EXPECT_EQ(secondsUntilFrame(), noFrame);
}

TEST_F(PlayerTest, PausesAndGoesOn) {
    Seen& s = openReady();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->position() >= 0.4; }));
    s.player->setPlaying(false);
    play(0.05);
    const double at = s.player->position();
    const int red = s.red;
    play(1);
    EXPECT_EQ(s.player->position(), at);
    EXPECT_EQ(s.red, red);
    EXPECT_EQ(heardTime(), -1);
    EXPECT_EQ(secondsUntilFrame(), noFrame);
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0; }));
    EXPECT_NEAR(heardTime(), at, 3 * step) << "the sound goes on where it stopped";
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    // Again from the start.
    s.player->setPlaying(true);
    tick();
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0; }));
    EXPECT_LT(heardTime(), 0.05);
    ASSERT_TRUE(playUntil([&] { return s.red == lumaOf(3); }));
}

// The sound mixed right before the pause, as with a device or in a UI test (audio::followClock()): what it was still to
// play of that doesn't move the place.
TEST_F(PlayerTest, PausedItStandsStillAtAnyRate) {
    audio::followClock();
    deviceRuns = false;
    patient = true;
    eachTick = [] { (void)audio::takeEnded(); }; // mixes up to now
    for (const double rate : {1.0, 0.5, 2.0}) {
        SCOPED_TRACE(rate);
        Seen& s = openReady({.rate = rate});
        s.player->setPlaying(true);
        for (const double place : {0.1, 0.4}) {
            ASSERT_TRUE(playUntil([&] { return s.player->position() >= place; }));
            s.player->setPlaying(false);
            const double at = s.player->position();
            for (int i = 0; i < 30; ++i) {
                tick();
                ASSERT_EQ(s.player->position(), at) << i;
            }
            s.player->setPlaying(true);
            EXPECT_NEAR(s.player->position(), at, 2 * step * rate) << "it goes on from there";
            EXPECT_GE(s.player->position(), at);
        }
        ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
        s.player.reset();
    }
}

TEST_F(PlayerTest, SeeksWhilePaused) {
    Seen& s = openReady();
    s.player->seek(0.5); // between the pictures at 0.48 and 0.52; the key frame is at 0.4
    EXPECT_EQ(s.player->position(), 0.5);
    ASSERT_TRUE(playUntil([&] { return s.red == lumaOf(12); }));
    play(0.4); // one frame to tell that it buffers, were the picture not there yet
    EXPECT_EQ(s.red, lumaOf(12));
    EXPECT_EQ(s.player->position(), 0.5);
    EXPECT_EQ(secondsUntilFrame(), noFrame);
    s.player->seek(0.12); // a picture's own time
    ASSERT_TRUE(playUntil([&] { return s.red == lumaOf(3); }));
    s.player->seek(100); // the end: its last picture
    EXPECT_EQ(s.player->position(), 1);
    ASSERT_TRUE(playUntil([&] { return s.red == lumaOf(24); }));
    EXPECT_FALSE(s.player->takeEnded());
    s.player->seek(-3);
    ASSERT_TRUE(playUntil([&] { return s.red == lumaOf(0); }));
}

TEST_F(PlayerTest, SeeksWhilePlaying) {
    video->seconds = video->soundSeconds = video->duration = 8;
    Seen& s = openReady();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0.2; }));
    s.player->seek(6.01);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 1; }));
    EXPECT_NEAR(heardTime(), 6.02, 0.005) << "the first sound is the place's, to the sample";
    EXPECT_NEAR(pictureTime(s), 6.0, 1e-6);
    s.player->seek(2);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0 && heardTime() < 5; }));
    EXPECT_NEAR(heardTime(), 2.01, 0.005);
    play(0.3);
    EXPECT_NEAR(pictureTime(s), heardTime(), 0.06);
}

// A live stream: a seek changes nothing, not even what waits to be heard.
TEST_F(PlayerTest, ASourceThatCantSeekPlaysOn) {
    video->seconds = video->soundSeconds = video->duration = 4;
    video->seeking = FakeVideo::Seeks::Refused;
    video->soundTracks.resize(2);
    Seen& s = openReady();
    patient = true;
    s.player->seek(2); // paused
    play(0.1);
    EXPECT_EQ(s.player->position(), 0);
    EXPECT_EQ(s.red, lumaOf(0));
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0.5; }));
    double sound = heardTime();
    eachTick = [&] {
        EXPECT_NEAR(heardTime(), sound + step, 0.002);
        EXPECT_EQ(heardTrack(), 0);
        EXPECT_NEAR(s.player->position(), heardTime(), 0.08);
        sound = heardTime();
    };
    for (const double place : {3.0, 0.0, 100.0}) {
        s.player->seek(place);
        EXPECT_NEAR(s.player->position(), sound, 0.08) << "at once";
        s.player->setSoundTrack(1);
        EXPECT_EQ(s.player->soundTrack(), 0U);
        play(0.3);
    }
    eachTick = {};
    EXPECT_FALSE(s.player->mustReopen());
    EXPECT_FALSE(s.player->seekable());
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_EQ(s.red, lumaOf(99));
    EXPECT_EQ(s.player->error(), "");
    EXPECT_TRUE(s.player->mustReopen());
    EXPECT_TRUE(video->seeksSoFar().empty());
}

// Known only by trying: what waited is lost, and the video goes on from where the decoder is.
TEST_F(PlayerTest, ASeekThatIsRefusedLeavesItPlaying) {
    video->seconds = video->soundSeconds = video->duration = 6;
    video->seeking = FakeVideo::Seeks::RefusedLate;
    Seen& s = openReady();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0.5; }));
    const double before = heardTime();
    s.player->seek(5);
    ASSERT_TRUE(playUntil([&] { return s.player->position() < 4; }, 1));
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0 && s.player->position() > before; }));
    EXPECT_NEAR(heardTime(), before, 1) << "what is decoded ahead is less";
    double sound = heardTime();
    eachTick = [&] {
        if (heardTime() < 0) return;
        EXPECT_GE(heardTime(), sound - 1e-6);
        sound = heardTime();
        EXPECT_NEAR(pictureTime(s) + 0.5 / video->rate, sound, 0.5 / video->rate + 2 * step);
        EXPECT_NEAR(s.player->position(), sound, 0.08);
    };
    play(0.5);
    s.player->seek(0); // known by now
    play(0.5);
    eachTick = {};
    EXPECT_EQ(video->seeksSoFar().size(), 1U);
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_EQ(s.player->error(), "");
}

TEST_F(PlayerTest, RefusedWhilePausedAndAtItsStart) {
    video->seconds = video->soundSeconds = video->duration = 3;
    for (const auto seeking : {FakeVideo::Seeks::Refused, FakeVideo::Seeks::RefusedLate}) {
        video->seeking = seeking;
        Seen& s = openReady({.start = 2});
        ASSERT_TRUE(playUntil([&] { return s.player->position() == 0; }));
        EXPECT_EQ(s.red, lumaOf(0));
        EXPECT_FALSE(s.player->playing());
        s.player->setPlaying(true);
        ASSERT_TRUE(playUntil([&] { return s.player->position() > 0.5; }));
        s.player->setPlaying(false);
        s.player.reset();
    }
    // All of it is decoded, and not played to its end.
    video->seconds = video->soundSeconds = video->duration = 0.12;
    Seen& s = openReady();
    play(0.1);
    s.player->seek(0.05);
    ASSERT_TRUE(playUntil([&] { return s.player->mustReopen(); }));
    EXPECT_NEAR(s.player->position(), 0.12, 0.01);
    EXPECT_FALSE(s.player->takeEnded());
    EXPECT_EQ(s.player->status(), Player::Status::Ready);
}

TEST_F(PlayerTest, AnotherSoundIsRefusedWithTheSeek) {
    video->seconds = video->soundSeconds = video->duration = 4;
    video->seeking = FakeVideo::Seeks::RefusedLate;
    video->soundTracks.resize(2);
    Seen& s = openReady();
    patient = true;
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0.5; }));
    double sound = heardTime();
    eachTick = [&] {
        EXPECT_NEAR(heardTime(), sound + step, 0.002) << "nothing is lost";
        EXPECT_EQ(heardTrack(), 0);
        sound = heardTime();
    };
    s.player->setSoundTrack(1);
    play(1);
    eachTick = {};
    EXPECT_EQ(s.player->soundTrack(), 0U);
    EXPECT_EQ(video->seeksSoFar().size(), 1U);
    EXPECT_EQ(s.player->error(), "");
    // Opened with it.
    for (const auto seeking : {FakeVideo::Seeks::Refused, FakeVideo::Seeks::RefusedLate}) {
        video->seeking = seeking;
        Seen& other = openReady({.soundTrack = 1});
        ASSERT_TRUE(playUntil([&] { return other.player->soundTrack() == 0; }));
        EXPECT_EQ(other.red, lumaOf(0));
        EXPECT_EQ(other.player->error(), "");
    }
}

// Sound alone, a file of it or in a terminal: ready as soon as there is some, and sought again and again.
TEST_F(PlayerTest, SoundAloneIsReadyAndSeeks) {
    video->seconds = video->soundSeconds = video->duration = 30;
    for (const bool file : {true, false}) {
        SCOPED_TRACE(file);
        video->hasVideo = !file;
        Seen& s = open({.pictures = file});
        ASSERT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Ready; }));
        decodeAhead();
        play(0.5);
        EXPECT_EQ(s.player->status(), Player::Status::Ready) << "paused";
        patient = true;
        s.player->setPlaying(true);
        eachTick = [&] { EXPECT_EQ(s.player->status(), Player::Status::Ready); };
        play(0.5);
        eachTick = {};
        for (const double place : {8.0, 4.0, 6.0}) {
            s.player->seek(place);
            EXPECT_TRUE(playUntil([&] { return heardTime() > place && heardTime() < place + 1; }, 3)) << place;
        }
        s.player->setPlaying(false);
        patient = false;
        for (const double place : {5.0, 3.0})
            s.player->seek(place);
        EXPECT_TRUE(playUntil([&] { return video->seeksSoFar().back() == 3; }, 3));
        EXPECT_EQ(s.player->position(), 3);
        s.player.reset();
    }
}

TEST_F(PlayerTest, ASeekThatFailsIsAnError) {
    video->seeking = FakeVideo::Seeks::Broken;
    Seen& s = openReady();
    s.player->setPlaying(true);
    s.player->seek(0.5);
    ASSERT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Error; }));
    EXPECT_FALSE(s.player->playing());
    EXPECT_EQ(s.player->error(), "can't go to another place in it");
}

// It ends while nobody sees it: the last picture is sought when somebody does, before the end, which decoders refuse.
TEST_F(PlayerTest, SeenAgainAfterItsEndItShowsTheLastPicture) {
    video->seconds = video->soundSeconds = video->duration = 1.2;
    for (const bool sound : {true, false}) {
        SCOPED_TRACE(sound);
        video->hasAudio = sound;
        Seen& s = openReady();
        s.player->setPlaying(true);
        s.rendered = false;
        ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
        play(0.1);
        s.rendered = true;
        requestFrame();
        ASSERT_TRUE(playUntil([&] { return s.red == lumaOf(29); }));
        EXPECT_EQ(s.player->position(), 1.2);
        EXPECT_FALSE(s.player->playing());
        EXPECT_FALSE(s.player->takeEnded());
        EXPECT_EQ(s.player->error(), "");
        for (const double place : video->seeksSoFar())
            EXPECT_LT(place, 1.2);
        s.player.reset();
    }
}

TEST_F(PlayerTest, HiddenASilentOneThatCantSeekWaits) {
    video->hasAudio = false;
    video->seconds = video->duration = 8;
    video->seeking = FakeVideo::Seeks::Refused;
    Seen& s = openReady();
    s.player->setPlaying(true);
    play(0.5);
    s.rendered = false;
    play(3);
    EXPECT_LT(s.player->position(), 1.5);
    const double at = s.player->position();
    s.rendered = true;
    frame();
    play(0.5);
    EXPECT_NEAR(s.player->position(), at + 0.5, 0.1);
    EXPECT_NEAR(pictureTime(s), s.player->position(), 0.08);
}

// A slider dragged: one seek at a time, and the last place wins.
TEST_F(PlayerTest, SeeksDontPileUp) {
    video->seconds = video->soundSeconds = video->duration = 8;
    Seen& s = openReady();
    video->set(&FakeVideo::stalls, true);
    s.player->seek(1);
    play(0.05);
    for (int i = 0; i < 50; ++i) {
        s.player->seek(1 + i * 0.1);
        EXPECT_DOUBLE_EQ(s.player->position(), 1 + i * 0.1);
        play(0.02);
    }
    video->set(&FakeVideo::stalls, false);
    ASSERT_TRUE(playUntil([&] { return s.red == lumaOf(147); })) << s.red; // 5.9 s
    EXPECT_LE(video->seeksSoFar().size(), 3U);
}

TEST_F(PlayerTest, SwitchesItsSoundWhileItPlays) {
    video->seconds = video->soundSeconds = video->duration = 6;
    video->keyEvery = 50; // two seconds back
    video->soundTracks.resize(2);
    Seen& s = openReady();
    patient = true;
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 1.5; }));
    EXPECT_EQ(heardTrack(), 0);
    EXPECT_EQ(s.player->soundTrack(), 0U);
    double sound = heardTime();
    double picture = pictureTime(s);
    int silent = 0;
    eachTick = [&] {
        if (heardTime() < 0) {
            ++silent;
            return;
        }
        EXPECT_NEAR(heardTime() - sound, step * (1 + std::exchange(silent, 0)), 0.005) << "goes on where it was";
        sound = heardTime();
        EXPECT_GE(pictureTime(s), picture - 1e-6) << "no picture again";
        picture = pictureTime(s);
        EXPECT_NEAR(picture + 0.5 / video->rate, sound, 0.5 / video->rate + 2 * step);
    };
    s.player->setSoundTrack(1);
    EXPECT_EQ(s.player->soundTrack(), 1U) << "at once";
    EXPECT_TRUE(playUntil([&] { return heardTrack() == 1; }, 0.5)) << "what waits of the old one is 0.3 s";
    ASSERT_TRUE(playUntil([&] { return heardTime() > 3; }));
    s.player->setSoundTrack(std::nullopt); // the file's own
    EXPECT_TRUE(playUntil([&] { return heardTrack() == 0; }, 0.5));
    EXPECT_EQ(video->seeksSoFar().size(), 2U);
    eachTick = {};
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_EQ(s.red, lumaOf(149));
}

TEST_F(PlayerTest, SwitchesItsSoundWithoutPictures) {
    video->hasVideo = false;
    video->soundSeconds = video->duration = 6;
    video->soundTracks.resize(2);
    Seen& s = open();
    patient = true;
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 2; }));
    s.player->setSoundTrack(1);
    EXPECT_TRUE(playUntil([&] { return heardTrack() == 1; }, 0.5));
    EXPECT_NEAR(heardTime(), s.player->position(), 0.1);
    ASSERT_EQ(video->seeksSoFar().size(), 1U);
    EXPECT_GT(video->seeksSoFar().front(), 2) << "where the sound goes on, not the start";
}

TEST_F(PlayerTest, SwitchesItsSoundWhilePaused) {
    video->seconds = video->soundSeconds = video->duration = 4;
    video->soundTracks.resize(2);
    video->defaultTrack = 1;
    Seen& s = openReady({.start = 1});
    EXPECT_EQ(s.player->soundTrack(), 1U);
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 1.4; }));
    EXPECT_EQ(heardTrack(), 1);
    s.player->setPlaying(false);
    play(0.05);
    const double at = s.player->position();
    const int red = s.red;
    s.player->setSoundTrack(0);
    play(0.5);
    EXPECT_NEAR(s.player->position(), at, 1e-9);
    EXPECT_EQ(s.red, red);
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() >= 0; }));
    EXPECT_EQ(heardTrack(), 0);
    EXPECT_NEAR(heardTime(), at + step, 0.01);
}

TEST_F(PlayerTest, GoesOnWithAnotherDecoder) {
    video->hasGpu = patient = true;
    video->seconds = video->soundSeconds = video->duration = 3;
    video->soundTracks.resize(2);
    Seen& s = openReady({.rate = 1.5, .soundTrack = 1});
    EXPECT_EQ(s.player->decoding(), Decoding::Gpu);
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->position() > 0.6; }));
    s.player->setDecoder(DecoderChoice::Software);
    s.player->setDecoder(DecoderChoice::Software); // once is enough
    double last = s.player->position();
    eachTick = [&] {
        EXPECT_GE(s.player->position(), last - 0.001);
        EXPECT_LE(s.player->position(), last + 0.1);
        last = s.player->position();
        EXPECT_GE(pictureTime(s), 0.5) << "the picture stays until the other decoder's";
    };
    ASSERT_TRUE(playUntil([&] { return s.player->decoding() == Decoding::Software; }));
    EXPECT_LT(s.player->position(), 0.8);
    EXPECT_TRUE(s.player->playing());
    ASSERT_TRUE(playUntil([&] { return s.player->position() > 1.2; }));
    EXPECT_NEAR(pictureTime(s), s.player->position(), 0.1);
    EXPECT_EQ(heardTrack(), 1);
    EXPECT_EQ(s.player->soundTrack(), 1U);
    EXPECT_EQ(video->made, 2);
    EXPECT_EQ(video->decoders, 1) << "the one before is closed";
    // And back; another seek afterwards changes nothing about it.
    s.player->setDecoder(DecoderChoice::Auto);
    ASSERT_TRUE(playUntil([&] { return s.player->decoding() == Decoding::Gpu; }));
    eachTick = {};
    s.player->seek(0.2);
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_EQ(video->made, 3);
}

TEST_F(PlayerTest, PausedItGetsAnotherDecodersPicture) {
    video->hasGpu = true;
    video->hasAudio = false;
    Seen& s = openReady({.start = 0.5});
    s.player->setDecoder(DecoderChoice::Software);
    ASSERT_TRUE(playUntil([&] { return s.player->decoding() == Decoding::Software; }));
    play(0.1);
    EXPECT_FALSE(s.player->playing());
    EXPECT_DOUBLE_EQ(s.player->position(), 0.5);
    EXPECT_NEAR(pictureTime(s), 0.5, 0.05);
    // At its end it stays there.
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    s.player->setDecoder(DecoderChoice::Auto);
    ASSERT_TRUE(playUntil([&] { return s.player->decoding() == Decoding::Gpu; }));
    play(0.1);
    EXPECT_DOUBLE_EQ(s.player->position(), 1);
    EXPECT_FALSE(s.player->takeEnded());
}

TEST_F(PlayerTest, AnotherDecoderBeforeItIsOpened) {
    video->hasGpu = video->stallsOpen = true;
    Seen& s = open();
    s.player->setDecoder(DecoderChoice::Software);
    play(0.05);
    video->set(&FakeVideo::stallsOpen, false);
    ASSERT_TRUE(playUntil([&] { return s.player->decoding() == Decoding::Software && s.red == lumaOf(0); }));
    EXPECT_EQ(video->made, 2);
}

TEST_F(PlayerTest, KeepsItsDecoderWhenTheOtherDoesntTakeIt) {
    video->hasGpu = true;
    video->softwareError = "no such codec";
    video->seconds = video->soundSeconds = video->duration = 2;
    Seen& s = openReady();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->position() > 0.3; }));
    s.player->setDecoder(DecoderChoice::Software);
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_EQ(s.player->decoding(), Decoding::Gpu);
    EXPECT_TRUE(s.player->error().empty()) << s.player->error();
    EXPECT_EQ(video->made, 2);
    EXPECT_EQ(video->decoders, 1);
}

TEST_F(PlayerTest, ASourceThatCantSeekKeepsItsDecoder) {
    video->hasGpu = true;
    video->seconds = video->soundSeconds = video->duration = 2;
    for (const auto seeking : {FakeVideo::Seeks::Refused, FakeVideo::Seeks::RefusedLate}) {
        video->seeking = seeking;
        video->made = 0;
        Seen& s = openReady();
        s.player->setPlaying(true);
        ASSERT_TRUE(playUntil([&] { return s.player->position() > 0.3; }));
        s.player->setDecoder(DecoderChoice::Software);
        ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
        EXPECT_EQ(s.player->decoding(), Decoding::Gpu);
        EXPECT_TRUE(s.player->error().empty()) << s.player->error();
        EXPECT_EQ(video->made, seeking == FakeVideo::Seeks::Refused ? 1 : 2);
        s.player.reset();
    }
}

TEST_F(PlayerTest, ClosesWhileAnotherDecoderOpens) {
    video->hasGpu = true;
    Seen& s = openReady();
    video->set(&FakeVideo::stallsOpen, true);
    s.player->setDecoder(DecoderChoice::Software);
    ASSERT_TRUE(playUntil([&] { return video->made == 2; }));
    s.player.reset();
    EXPECT_TRUE(eventually([&] { return closingThreadCount() == 0 && video->decoders == 0; }));
}

TEST_F(PlayerTest, WithoutPicturesNothingIsOpenedAgain) {
    video->hasGpu = true;
    Seen& s = open({.pictures = false});
    ASSERT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Ready; }));
    s.player->setDecoder(DecoderChoice::Software);
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_EQ(video->made, 1);
}

TEST_F(PlayerTest, OpensWithASoundAndKeepsItInALoop) {
    video->soundTracks.resize(3);
    video->undecodable = 2;
    Seen& s = openReady({.loop = true, .soundTrack = 1});
    EXPECT_EQ(s.player->soundTrack(), 1U);
    s.player->setPlaying(true);
    int rounds = 0;
    double before = 0;
    eachTick = [&] {
        if (heardTime() < 0.01) return;
        EXPECT_EQ(heardTrack(), 1);
        if (heardTime() < before) ++rounds;
        before = heardTime();
    };
    ASSERT_TRUE(playUntil([&] { return rounds == 2; }));
    // One that has no decoder, one that isn't there.
    s.player->setSoundTrack(2);
    ASSERT_TRUE(playUntil([&] { return s.player->soundTrack() == 1; }));
    s.player->setSoundTrack(7);
    EXPECT_EQ(s.player->soundTrack(), 1U);
    ASSERT_TRUE(playUntil([&] { return rounds == 4; }));
    EXPECT_EQ(s.player->error(), "");
}

TEST_F(PlayerTest, TellsHowMuchOfAUrlHasLoaded) {
    video->loadedUntil = 0.4;
    EXPECT_EQ(openReady().player->loadedUntil(), 1) << "a file is all there";
    kind = MediaSource::Kind::Url;
    Seen& s = open();
    EXPECT_EQ(s.player->loadedUntil(), 0);
    ASSERT_TRUE(playUntil([&] { return s.red >= 0; }));
    EXPECT_TRUE(playUntil([&] { return s.player->loadedUntil() == 0.4; }));
    // Paused, the app renders for what has come, and not when all has.
    play(1);
    int before = frames;
    video->loadedUntil = 0.7;
    ASSERT_TRUE(eventually([] { return secondsUntilFrame() <= 0; }));
    play(0.02);
    EXPECT_EQ(s.player->loadedUntil(), 0.7);
    EXPECT_LE(frames, before + 2);
    video->loadedUntil = std::numeric_limits<double>::infinity();
    EXPECT_TRUE(eventually([] { return secondsUntilFrame() <= 0; }));
    play(0.02);
    EXPECT_EQ(s.player->loadedUntil(), 1);
    before = frames;
    video->loadedUntil = 0.9; // not asked for again
    std::this_thread::sleep_for(std::chrono::milliseconds{600});
    play(0.02);
    EXPECT_EQ(frames, before);
    // Never before the place it is at.
    s.player->seek(0.95);
    ASSERT_TRUE(playUntil([&] { return s.red == lumaOf(23); }));
    EXPECT_GE(s.player->loadedUntil(), 0.95);
}

TEST_F(PlayerTest, Loops) {
    Seen& s = openReady({.loop = true});
    patient = true;
    s.player->setPlaying(true);
    int rounds = 0;
    int gaps = 0;
    double before = 0;
    eachTick = [&] {
        const double now = heardTime();
        if (now < 0) {
            if (before > 0) ++gaps;
            return;
        }
        if (now < before) ++rounds;
        before = now;
        EXPECT_NEAR(std::remainder(pictureTime(s) - now, 1.0), 0, 0.07);
        EXPECT_LE(s.player->position(), 1);
    };
    ASSERT_TRUE(playUntil([&] { return rounds == 4; }));
    EXPECT_EQ(gaps, 0) << "no silence between the rounds";
    EXPECT_FALSE(s.player->takeEnded());
    // Off in the middle of a round: it ends with this one.
    s.player->setLoop(false);
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }, 2));
    EXPECT_EQ(rounds, 4);
}

// Whatever a video has, and whatever of it is played (a terminal takes no pictures): each round lasts as long as it
// does.
TEST_F(PlayerTest, LoopsWithWhateverItHas) {
    for (const bool pictures : {true, false})
        for (const bool sound : {true, false})
            for (const double rate : {1.0, 2.0}) {
                SCOPED_TRACE(std::format("pictures {}, sound {}, rate {}", pictures, sound, rate));
                video->hasAudio = sound;
                video->seeks.clear();
                Seen& s = open({.loop = true, .rate = rate, .pictures = pictures});
                ASSERT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Ready; }));
                play(0.3); // paused, it goes nowhere
                EXPECT_EQ(s.player->position(), 0);
                patient = sound;
                s.player->setPlaying(true);
                double elapsed = 0, before = 0;
                int rounds = 0;
                eachTick = [&] {
                    elapsed += step;
                    const double now = s.player->position();
                    if (now < before) {
                        EXPECT_GT(before, 0.8);
                        ++rounds;
                    }
                    before = now;
                };
                EXPECT_TRUE(playUntil([&] { return rounds == 3; }));
                EXPECT_GT(elapsed, 3 / rate - 1.5 * step); // longer where this machine is too busy to decode
                EXPECT_LE(video->seeksSoFar().size(), 5U) << "no further ahead than it needs";
                EXPECT_FALSE(s.player->takeEnded());
                s.player->setLoop(false);
                EXPECT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
                EXPECT_EQ(rounds, 3);
                eachTick = nullptr;
                patient = false;
                s.player.reset();
                ASSERT_TRUE(eventually([] { return closingThreadCount() == 0; }));
            }
}

// A server that gives no parts of a file: the next round is another decoder's, opened while the end still plays.
TEST_F(PlayerTest, LoopsASourceThatCantSeekByOpeningItAgain) {
    for (const auto seeking : {FakeVideo::Seeks::Refused, FakeVideo::Seeks::RefusedLate})
        for (const bool sound : {true, false})
            for (const bool pictures : {true, false}) {
                SCOPED_TRACE(std::format("late {}, sound {}, pictures {}", seeking == FakeVideo::Seeks::RefusedLate,
                                         sound, pictures));
                video->seeking = seeking;
                video->hasAudio = sound;
                video->made = 0;
                Seen& s = open({.loop = true, .pictures = pictures});
                ASSERT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Ready; }));
                patient = sound;
                s.player->setPlaying(true);
                int rounds = 0;
                double before = 0;
                eachTick = [&] {
                    const double now = s.player->position();
                    if (now < before) {
                        EXPECT_GT(before, 0.8);
                        ++rounds;
                    }
                    before = now;
                    if (rounds > 0) EXPECT_FALSE(s.player->seekable()) << "known of each decoder";
                    if (sound && heardTime() > 0) EXPECT_NEAR(std::remainder(now - heardTime(), 1.0), 0, 0.08);
                };
                EXPECT_TRUE(playUntil([&] { return rounds == 3; }));
                EXPECT_FALSE(s.player->takeEnded());
                EXPECT_GE(video->made, 4);
                EXPECT_LE(video->made, 5) << "no further ahead than it needs";
                EXPECT_LE(video->decoders, 2);
                s.player->setLoop(false);
                EXPECT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
                EXPECT_EQ(rounds, 3);
                EXPECT_EQ(s.player->error(), "");
                EXPECT_TRUE(s.player->mustReopen());
                eachTick = nullptr;
                patient = false;
                s.player.reset();
                ASSERT_TRUE(eventually([] { return closingThreadCount() == 0; }));
            }
}

// When all of it is decoded already: the round that plays is the last, or isn't, as the loop says when it ends.
TEST_F(PlayerTest, ASourceThatCantSeekLoopsAsSaidAtItsEnd) {
    video->seeking = FakeVideo::Seeks::Refused;
    video->seconds = video->soundSeconds = video->duration = 0.2; // as much as waits
    Seen& s = openReady();
    decodeAhead();
    s.player->setPlaying(true);
    play(0.05);
    s.player->setLoop(true);
    int rounds = 0;
    double before = 0;
    eachTick = [&] {
        if (s.player->position() < before) ++rounds;
        before = s.player->position();
    };
    ASSERT_TRUE(playUntil([&] { return rounds == 3; }));
    EXPECT_FALSE(s.player->takeEnded());
    ASSERT_TRUE(playUntil([&] { return s.player->position() > 0.05; }));
    decodeAhead();
    s.player->setLoop(false);
    rounds = 0;
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_EQ(rounds, 0);
    EXPECT_EQ(s.player->position(), 0.2);
    EXPECT_EQ(s.player->error(), "");
}

// Its length isn't known: opened again a live stream would be another.
TEST_F(PlayerTest, ALiveStreamEndsWhereItWouldLoop) {
    video->duration = 0;
    for (const auto seeking : {FakeVideo::Seeks::Refused, FakeVideo::Seeks::RefusedLate}) {
        video->seeking = seeking;
        video->made = 0;
        test::LogCapture capture;
        Seen& s = openReady({.loop = true});
        s.player->setPlaying(true);
        EXPECT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
        play(0.3);
        const std::string log = capture.take();
        const std::size_t first = log.find("doesn't loop");
        ASSERT_NE(first, std::string::npos) << log;
        EXPECT_EQ(log.find("doesn't loop", first + 1), std::string::npos) << log;
        EXPECT_FALSE(s.player->playing());
        EXPECT_FALSE(s.player->takeEnded());
        EXPECT_EQ(s.player->error(), "");
        EXPECT_EQ(video->made, 1);
        s.player.reset();
    }
    // Asked for when all of it is decoded.
    video->seeking = FakeVideo::Seeks::Refused;
    video->seconds = video->soundSeconds = 0.2;
    Seen& s = openReady();
    decodeAhead();
    s.player->setPlaying(true);
    play(0.05);
    s.player->setLoop(true);
    EXPECT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_FALSE(s.player->playing());
    EXPECT_EQ(s.player->error(), "");
}

TEST_F(PlayerTest, ALoopThatFailsIsAnError) {
    {
        video->seeking = FakeVideo::Seeks::Broken;
        Seen& s = openReady({.loop = true});
        s.player->setPlaying(true);
        EXPECT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Error; }));
        EXPECT_EQ(s.player->error(), "can't go back to its start");
        EXPECT_FALSE(s.player->takeEnded());
        s.player.reset();
    }
    // Opened again, it is gone.
    video->seeking = FakeVideo::Seeks::Refused;
    Seen& s = openReady({.loop = true});
    video->openError = "no such file any more";
    s.player->setPlaying(true);
    EXPECT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Error; }));
    EXPECT_EQ(s.player->error(), "no such file any more");
}

TEST_F(PlayerTest, ClosedWhileItIsOpenedAgain) {
    video->seeking = FakeVideo::Seeks::Refused;
    Seen& s = openReady({.loop = true});
    video->set(&FakeVideo::stallsOpen, true);
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return video->decoders == 2; }));
    ASSERT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Buffering; }));
    s.player.reset();
    EXPECT_TRUE(eventually([&] { return video->decoders == 0; }));
}

TEST_F(PlayerTest, LoopTurnedOnNearTheEnd) {
    Seen& s = openReady();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->position() > 0.9; }));
    s.player->setLoop(true);
    ASSERT_TRUE(playUntil([&] { return s.player->position() < 0.5; }));
    EXPECT_FALSE(s.player->takeEnded());
    EXPECT_TRUE(s.player->playing());
}

// The stretched sound is up to 25 ms of the video beside the time it stands for: how far the stretcher looks for a piece
// that fits, and the piece it fades out.
TEST_F(PlayerTest, PicturesFollowTheSoundAtARate) {
    patient = true;
    for (const double rate : {0.25, 0.5, 1.5, 2.0, 4.0}) {
        SCOPED_TRACE(rate);
        video->seconds = video->soundSeconds = video->duration = 2;
        Seen& s = openReady({.rate = rate});
        s.player->setPlaying(true);
        int checks = 0;
        int ticks = 0;
        eachTick = [&] {
            if (heardTime() < 0 || !s.player->playing()) return;
            ++ticks;
            // At the start and the end the sound holds samples of silence.
            if (heardTime() < 0.1 || heardTime() > 1.9) return;
            ++checks;
            EXPECT_NEAR(pictureTime(s) + 0.5 / video->rate, heardTime(), 0.5 / video->rate + 2 * step * rate + 0.025);
            EXPECT_NEAR(s.player->position(), heardTime(), 0.08 * std::max(1.0, rate));
        };
        ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
        EXPECT_NEAR(ticks * step, 2 / rate, 0.04 + 0.01 / rate);
        EXPECT_GT(checks, 40);
        EXPECT_EQ(s.red, lumaOf(49));
        EXPECT_EQ(s.player->position(), 2);
        eachTick = {};
        s.player.reset();
    }
}

TEST_F(PlayerTest, ChangesItsRateWithoutAJump) {
    patient = true;
    video->seconds = video->soundSeconds = video->duration = 8;
    Seen& s = openReady();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0.2; }));
    double rate = 1;
    double before = heardTime();
    double position = s.player->position();
    eachTick = [&] {
        ASSERT_GT(heardTime(), 0) << "no gap";
        EXPECT_NEAR(heardTime() - before, rate * step, 0.03) << before;
        EXPECT_NEAR(s.player->position() - position, rate * step, 0.03 * std::max(1.0, rate)) << position;
        before = heardTime();
        position = s.player->position();
    };
    for (const double next : {2.0, 0.5, 1.0, 1.3, 3.0, 0.25, 1.0}) {
        rate = next;
        s.player->setRate(next);
        play(0.4);
        EXPECT_NEAR(pictureTime(s), heardTime(), 0.09) << next;
    }
    // A seek and a pause keep it.
    eachTick = {};
    s.player->setRate(2);
    s.player->seek(5);
    ASSERT_TRUE(playUntil([&] { return heardTime() >= 5; }));
    EXPECT_NEAR(heardTime(), 5.02, 0.03);
    before = heardTime();
    play(0.5);
    EXPECT_NEAR(heardTime(), before + 1, 0.05);
    s.player->setPlaying(false);
    play(0.05);
    position = s.player->position();
    play(0.3);
    EXPECT_EQ(s.player->position(), position);
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0; }));
    EXPECT_NEAR(heardTime(), position, 0.06);
}

TEST_F(PlayerTest, LoopsAtARate) {
    Seen& s = openReady({.loop = true, .rate = 2});
    patient = true;
    s.player->setPlaying(true);
    int rounds = 0;
    int gaps = 0;
    int ticks = 0;
    double before = 0;
    eachTick = [&] {
        const double now = heardTime();
        if (now < 0) {
            if (before > 0.05 && before < 0.95) ++gaps;
            return;
        }
        ++ticks;
        if (now < before - 0.5) ++rounds;
        before = now;
        EXPECT_NEAR(std::remainder(pictureTime(s) - now, 1.0), 0, 0.11);
    };
    ASSERT_TRUE(playUntil([&] { return rounds == 6; }));
    EXPECT_EQ(gaps, 0);
    EXPECT_NEAR(ticks * step, 3, 0.1) << "six rounds of half a second";
}

TEST_F(PlayerTest, WithoutSoundTheAppsClockRunsAtTheRate) {
    video->hasAudio = false;
    for (const double rate : {0.5, 2.0}) {
        SCOPED_TRACE(rate);
        Seen& s = openReady({.rate = rate});
        s.player->setPlaying(true);
        double elapsed = 0;
        eachTick = [&] { elapsed += step; };
        ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
        EXPECT_NEAR(elapsed, 1 / rate, 0.1);
        EXPECT_EQ(s.red, lumaOf(24));
        s.player.reset();
        eachTick = nullptr; // it counts into this turn's `elapsed`
    }
}

TEST_F(PlayerTest, WithoutSoundTheAppsClockLeads) {
    video->hasAudio = false;
    Seen& s = openReady();
    s.player->setPlaying(true);
    frames = 0;
    double elapsed = 0;
    eachTick = [&] { elapsed += step; };
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_NEAR(elapsed, 1, 0.1);
    EXPECT_EQ(s.red, lumaOf(24));
    EXPECT_LT(frames, 45) << "about the video's rate";
}

TEST_F(PlayerTest, PlaysOnWhenTheSoundEndsFirst) {
    video->soundSeconds = 0.3;
    video->pictureFrom = 0.1;
    Seen& s = openReady();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_EQ(s.red, lumaOf(24));
}

TEST_F(PlayerTest, PlaysASoundAlone) {
    video->hasVideo = false;
    Seen& s = open();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0.5; }));
    EXPECT_NEAR(s.player->position(), heardTime(), 0.08);
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
}

// A terminal: the sound, and not one picture.
TEST_F(PlayerTest, PlaysWithoutPictures) {
    Seen& s = open({.pictures = false});
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0.5; }));
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_EQ(video->pictures, 0);
    EXPECT_EQ(s.player->picture().texture().width(), 0);

    video->hasAudio = false;
    Seen& silent = open({.pictures = false});
    silent.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return silent.player->takeEnded(); }));
}

// The device stands still (the app in the background, an output unplugged): so does the picture.
TEST_F(PlayerTest, HoldsWithTheDevice) {
    Seen& s = openReady();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0.3; }));
    const double at = heardTime();
    deviceRuns = false;
    play(2);
    EXPECT_NEAR(pictureTime(s), at, 0.06);
    EXPECT_NEAR(s.player->position(), at, 0.02);
    EXPECT_EQ(s.player->status(), Player::Status::Buffering);
    deviceRuns = true;
    play(0.05);
    EXPECT_NEAR(heardTime(), at, 0.07);
    EXPECT_EQ(s.player->status(), Player::Status::Ready);
}

// A test's clock runs through the wait in no time, before the decode thread could give anything.
TEST_F(PlayerTest, TheDecoderHasRealTimeBeforeItIsBuffering) {
    video->hasAudio = false;
    video->seconds = video->duration = 40;
    video->set(&FakeVideo::stalls, true);
    Seen& s = open();
    ASSERT_TRUE(playUntil([&] { return s.player->status() != Player::Status::Loading; }));
    const auto hurry = [&] {
        for (int i = 0; i < 3; ++i) {
            h.advanceTime(2);
            frame();
        }
    };
    hurry();
    EXPECT_EQ(s.player->status(), Player::Status::Ready) << "its first picture";
    video->set(&FakeVideo::stalls, false);
    ASSERT_TRUE(playUntil([&] { return s.red >= 0; }));
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->position() > 0.3; }));
    video->set(&FakeVideo::stalls, true);
    hurry();
    EXPECT_EQ(s.player->status(), Player::Status::Ready) << "the next ones";
    advanceRealTime(1);
    EXPECT_EQ(s.player->status(), Player::Status::Buffering);
    video->set(&FakeVideo::stalls, false);
}

TEST_F(PlayerTest, HoldsWhileTheDecoderIsLate) {
    video->seconds = video->soundSeconds = video->duration = 4;
    for (const bool sound : {true, false}) {
        video->hasAudio = sound;
        Seen& s = openReady();
        s.player->setPlaying(true);
        ASSERT_TRUE(playUntil([&] { return s.player->position() > 0.3; }));
        video->set(&FakeVideo::stalls, true);
        play(1.5);
        EXPECT_EQ(s.player->status(), Player::Status::Buffering);
        const double at = s.player->position();
        EXPECT_LT(at, 0.9);
        EXPECT_NEAR(pictureTime(s), at, 0.1);
        video->set(&FakeVideo::stalls, false);
        ASSERT_TRUE(playUntil([&] { return s.player->position() > at + 0.2; }));
        EXPECT_LT(s.player->position(), at + 0.4) << "it goes on, it doesn't jump";
        EXPECT_EQ(s.player->status(), Player::Status::Ready);
        s.player.reset();
    }
}

// Five times slower than the video: the sound plays on, and the pictures go from key frame to key frame.
TEST_F(PlayerTest, ASlowDecoderLeavesPicturesOutAndKeepsTheSound) {
    patient = true;
    video->seconds = video->soundSeconds = video->duration = 6;
    video->keyEvery = 25; // one a second
    video->pictureTakes = 0.2;
    Seen& s = openReady();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0.05; }));
    std::set<int> shown;
    double from = clockTime();
    double last = s.player->position();
    eachTick = [&] {
        if (s.player->position() > 5.5) return; // its end is below
        EXPECT_EQ(s.player->status(), Player::Status::Ready);
        EXPECT_NEAR(heardTime(), s.player->position(), 0.05) << "no gap in the sound";
        EXPECT_LE(s.player->position(), last + 0.05);
        last = s.player->position();
        EXPECT_LE(pictureTime(s), last + 0.05);
        EXPECT_GE(pictureTime(s), last - 1.5) << "it catches up at each key frame";
        shown.insert(s.red);
    };
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_NEAR(clockTime() - from, 6, 0.6) << "in the time it takes";
    EXPECT_GE(shown.size(), 15U);
    EXPECT_LE(video->pictures, 40);
    EXPECT_TRUE(s.player->error().empty()) << s.player->error();
}

// A decoder that can't do that (Decoder::setPace()) is waited for, and every picture comes.
TEST_F(PlayerTest, ASlowDecoderIsWaitedForWhereItLeavesNothingOut) {
    video->seconds = video->soundSeconds = video->duration = 1;
    video->pictureTakes = 0.1;
    for (const bool sound : {true, false}) {
        video->followsPace = !sound; // without sound there is nothing to follow
        video->hasAudio = sound;
        video->pictures = 0;
        Seen& s = openReady();
        s.player->setPlaying(true);
        std::set<int> shown;
        eachTick = [&] { shown.insert(s.red); };
        ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
        EXPECT_EQ(video->pictures, 25);
        EXPECT_GE(shown.size(), 10U);
        eachTick = {};
        s.player.reset();
    }
}

// The app's time stands here, so a picture under way is never done: the decode thread is to leave it for the new place.
TEST_F(PlayerTest, ASeekDoesNotWaitForThePictureUnderWay) {
    video->hasGpu = true;
    video->seconds = video->soundSeconds = video->duration = 4;
    video->pictureTakes = 0.4;
    for (const bool playing : {false, true}) {
        SCOPED_TRACE(playing);
        Seen& s = openReady();
        s.player->setPlaying(playing);
        play(0.1);
        decodeAhead();
        const auto seeks = video->seeksSoFar().size();
        s.player->seek(2);
        EXPECT_TRUE(eventually([&] { return video->seeksSoFar().size() > seeks; }));
        ASSERT_TRUE(playUntil([&] { return pictureTime(s) >= 2; }));
        decodeAhead();
        const int made = video->made;
        s.player->setDecoder(DecoderChoice::Software);
        frame(); // whose update starts it
        EXPECT_TRUE(eventually([&] { return video->made > made; }));
        s.player.reset();
    }
}

// Far behind the place it was to go on from (a key frame long before it): the sound goes on there, and something is
// seen.
TEST_F(PlayerTest, ASlowDecoderAfterASwitchShowsWhatItHas) {
    video->hasGpu = true;
    video->seconds = video->soundSeconds = video->duration = 12;
    video->keyEvery = 100; // every 4 seconds
    Seen& s = openReady();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->position() > 2; }));
    video->pictureTakes = 0.4; // 50 pictures to the place: 20 seconds
    patient = true;            // the sound waits a second of real time
    const double at = clockTime();
    const auto before = s.player->picture().shownGeneration();
    s.player->setDecoder(DecoderChoice::Software);
    ASSERT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Buffering; }, 1)) << "told meanwhile";
    ASSERT_TRUE(playUntil([&] { return s.player->picture().shownGeneration() != before; }, 1.5));
    EXPECT_LT(pictureTime(s), 1) << "one from before the place, rather than none";
    ASSERT_TRUE(playUntil([&] { return s.player->position() > 5; }));
    EXPECT_LT(clockTime() - at, 4.5) << "the sound isn't held";
    EXPECT_GE(pictureTime(s), 4) << "from the key frame on it is there again";
    EXPECT_EQ(s.player->status(), Player::Status::Ready);
}

TEST_F(PlayerTest, PausedItTellsThatAPictureTakesLong) {
    video->pictureTakes = 0.5;
    Seen& s = open();
    ASSERT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Buffering; }, 1));
    ASSERT_TRUE(playUntil([&] { return s.red == lumaOf(0); }));
    play(0.4);
    EXPECT_EQ(s.player->status(), Player::Status::Ready);
    EXPECT_EQ(secondsUntilFrame(), noFrame);
}

// Never sound over a black picture without a word: a codec may take everything and give nothing.
TEST_F(PlayerTest, AVideoWithoutAnyOfItsPicturesIsAnError) {
    video->swallows = true;
    for (const bool sound : {true, false}) {
        video->hasAudio = sound;
        Seen& s = open();
        s.player->setPlaying(true);
        ASSERT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Error; }));
        EXPECT_EQ(s.player->error(), "none of its pictures could be decoded");
        EXPECT_FALSE(s.player->playing());
        s.player.reset();
    }
}

TEST_F(PlayerTest, APictureTheRendererCantHoldIsAnError) {
    maxTextureSize = 2048; // the least that is asked about
    video->width = 2050;
    video->height = 2;
    Seen& s = open();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Error; }));
    EXPECT_TRUE(s.player->error().starts_with("its picture can't be shown: ")) << s.player->error();
    EXPECT_FALSE(s.player->playing());
}

TEST_F(PlayerTest, HiddenTheSoundGoesOn) {
    video->seconds = video->soundSeconds = video->duration = 4;
    Seen& s = openReady();
    patient = true;
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return heardTime() > 0.3; }));
    s.rendered = false;
    play(noticesHidden);
    frames = 0;
    const std::uint64_t kept = s.player->picture().texture().texture().GetTexID();
    play(1);
    EXPECT_LE(frames, 1) << "nothing to render";
    EXPECT_GT(heardTime(), 1.5);
    EXPECT_EQ(s.player->picture().texture().texture().GetTexID(), kept);
    s.rendered = true;
    requestFrame();
    ASSERT_TRUE(playUntil([&] { return pictureTime(s) > 1; }));
    EXPECT_GT(pictureTime(s), heardTime() - 0.1) << "at once where the sound is";
    play(0.4);
    EXPECT_NEAR(pictureTime(s), heardTime(), 0.06);
    // Hidden to its end: the one frame that says so.
    s.rendered = false;
    play(0.3);
    frames = 0;
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }));
    EXPECT_LE(frames, 15); // one or two, more when this machine keeps the threads waiting; not 25 a second
    s.rendered = true;
    requestFrame();
    ASSERT_TRUE(playUntil([&] { return s.red == lumaOf(99); }));
    EXPECT_EQ(s.player->position(), 4);
}

TEST_F(PlayerTest, HiddenASilentOneCatchesUp) {
    video->seconds = video->duration = 4;
    video->hasAudio = false;
    Seen& s = openReady();
    s.player->setPlaying(true);
    // Its clock stands at the place it is shown again at until the picture there has come, however long that takes.
    const auto seenAgain = [&] {
        requestFrame();
        play(step);
        return playUntil([&] { return std::abs(pictureTime(s) - s.player->position()) < 0.05; });
    };
    ASSERT_TRUE(playUntil([&] { return s.player->position() > 0.3; }));
    s.rendered = false;
    play(noticesHidden);
    const int made = video->pictures;
    frames = 0;
    play(2);
    EXPECT_LE(frames, 1);
    EXPECT_LE(video->pictures, made + 1) << "nothing is decoded for nobody";
    s.rendered = true;
    ASSERT_TRUE(seenAgain());
    EXPECT_NEAR(s.player->position(), 2.8, 0.1);
    s.rendered = false;
    ASSERT_TRUE(playUntil([&] { return s.player->takeEnded(); }, 3));
    EXPECT_EQ(s.player->position(), 4);

    // One that loops: somewhere in the video still.
    s.rendered = true;
    s.player->setLoop(true);
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->position() > 0.3 && s.player->position() < 1; }));
    s.rendered = false;
    play(9);
    s.rendered = true;
    ASSERT_TRUE(seenAgain());
    EXPECT_NEAR(s.player->position(), 1.3, 0.1);
}

// Without sound the app's clock drives it, which goes on while the app renders nothing: no such time is played.
TEST_F(PlayerTest, ASilentOneGoesOnFromWhereItStood) {
    constexpr double looks = 0.03; // a frame or two later
    video->hasAudio = false;
    video->seconds = video->duration = 4;
    for (const bool pictures : {true, false}) {
        SCOPED_TRACE(pictures);
        // It opens long after it was told to play, and has decoded something by the first look at it.
        video->set(&FakeVideo::stallsOpen, true);
        Seen& s = open({.pictures = pictures});
        s.player->setPlaying(true);
        play(3);
        ASSERT_EQ(s.player->status(), Player::Status::Loading);
        video->set(&FakeVideo::stallsOpen, false);
        decodeAhead();
        play(0.02);
        EXPECT_LE(s.player->position(), looks);

        // Paused for long.
        ASSERT_TRUE(playUntil([&] { return s.player->position() > 0.3; }));
        s.player->setPlaying(false);
        play(0.5);
        decodeAhead();
        const double paused = s.player->position();
        play(3);
        EXPECT_EQ(s.player->position(), paused);
        s.player->setPlaying(true);
        play(0.02);
        EXPECT_LE(s.player->position(), paused + looks);
        s.player.reset();
    }
}

TEST_F(PlayerTest, AHiddenSilentOneIsWhereItsTimeIs) {
    video->hasAudio = false;
    video->seconds = video->duration = 20;
    Seen& s = openReady();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->position() > 0.1; }));
    s.rendered = false;
    play(1); // no frames any more
    const auto look = [&] {
        requestFrame();
        play(step);
        return s.player->position();
    };
    s.player->seek(5);
    EXPECT_NEAR(look(), 5, 0.02) << "what passed before the seek isn't played after it";
    play(2);
    s.player->setRate(2);
    EXPECT_NEAR(look(), 7, 0.05) << "what passed at the old rate stays";
    play(1);
    s.player->setPlaying(false);
    EXPECT_NEAR(look(), 9, 0.1) << "it played until the pause";
    play(3);
    s.player->setPlaying(true);
    EXPECT_NEAR(look(), 9, 0.15);
}

TEST_F(PlayerTest, SoughtWhileHiddenAndPaused) {
    Seen& s = openReady();
    s.rendered = false;
    for (int i = 0; i < 4; ++i) frame();
    s.player->seek(0.6);
    play(0.2);
    s.rendered = true;
    frame();
    ASSERT_TRUE(playUntil([&] { return s.red == lumaOf(15); }));
    EXPECT_EQ(s.player->position(), 0.6);
}

// What a phone did: the output device stopped for good while the app was in the background, and every video showed its
// first picture and "buffering" until the app was started again. In real time, on miniaudio's null backend.
TEST_F(PlayerTest, PlaysOnWhateverHappensToTheOutputDevice) {
    const auto live = [&](const std::function<bool()>& done) {
        double last = steadySeconds();
        for (const double until = last + 10; last < until;) {
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds{5});
            const double now = steadySeconds();
            h.advanceTime(now - std::exchange(last, now));
            video->tell(clockTime());
            runPosted();
            (void)audio::takeDevicesChanged(); // as every frame of an app does
            frame();
        }
        return done();
    };
    const auto goesOn = [&](const Seen& s) {
        const double before = s.player->position();
        return live([&] {
            return s.player->status() == Player::Status::Ready && std::abs(s.player->position() - before) > 0.1;
        });
    };
    audio::useNullBackend(true);
    audio::setOffline(false);
    using audio::DeadDevices;
    struct Case {
        const char* name;
        DeadDevices dead;
        bool background;
        bool sound;   ///< there is some after
        int fail = 0; ///< devices that don't start at first
    };
    for (const Case& c : {Case{"while the app was away", DeadDevices::OpenOne, true, true},
                          Case{"and the first ones after don't start", DeadDevices::OpenOne, true, true, 2},
                          Case{"while it plays", DeadDevices::OpenOne, false, true},
                          Case{"none works any more", DeadDevices::All, false, false},
                          Case{"none works after the background", DeadDevices::All, true, false}}) {
        SCOPED_TRACE(c.name);
        Seen& first = open({.loop = true});
        first.player->setPlaying(true);
        EXPECT_TRUE(goesOn(first));
        EXPECT_GT(first.player->soundAhead(), 0) << "the sound leads";
        audio::setDeadDevices(c.dead);
        audio::failToOpen(c.fail);
        if (c.background) {
            audio::enterBackground();
            std::this_thread::sleep_for(std::chrono::milliseconds{50});
            audio::enterForeground();
        }
        EXPECT_TRUE(goesOn(first));
        EXPECT_TRUE(goesOn(first));
        EXPECT_EQ(first.player->soundAhead() > 0, c.sound);
        Seen& other = open({.loop = true}); // another file
        other.player->setPlaying(true);
        EXPECT_TRUE(goesOn(other));
        EXPECT_EQ(other.player->soundAhead() > 0, c.sound);
        audio::setDeadDevices(DeadDevices::None);
        other.player->setPlaying(false);
        other.player->setPlaying(true);
        EXPECT_TRUE(goesOn(other));
        EXPECT_GT(other.player->soundAhead(), 0) << "played again, it has sound again";
        for (const auto& s : seen) s->player.reset();
        seen.clear();
    }
    audio::newState();
    audio::shutdown();
    audio::useNullBackend(false);
    audio::setOffline(true);
}

TEST_F(PlayerTest, SaysWhatWentWrong) {
    video->openError = "not a video";
    Seen& s = open();
    s.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return s.player->status() == Player::Status::Error; }));
    EXPECT_EQ(s.player->error(), "not a video");
    EXPECT_FALSE(s.player->playing());

    video->openError.clear();
    video->failsAt = 0.5;
    Seen& broken = openReady();
    broken.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return broken.player->status() == Player::Status::Error; }));
    EXPECT_EQ(broken.player->error(), "broken data");
    EXPECT_GE(broken.red, lumaOf(0)) << "its last picture stays";
    broken.player->seek(0);
    broken.player->setPlaying(true);
    play(0.5);
    EXPECT_EQ(secondsUntilFrame(), noFrame);
}

TEST_F(PlayerTest, ClosesAStalledDecoderWithoutWaiting) {
    video->set(&FakeVideo::stallsOpen, true);
    Seen& s = open();
    ASSERT_TRUE(eventually([&] { return video->decoders == 1; }));
    s.player.reset(); // would hang here
    EXPECT_TRUE(eventually([] { return closingThreadCount() == 0; }));
    EXPECT_EQ(video->decoders, 0);

    // One that doesn't hear the cancel: the player is gone, its thread goes when it returns.
    video->set(&FakeVideo::deaf, true);
    Seen& deaf = open();
    ASSERT_TRUE(eventually([&] { return video->decoders == 1; }));
    deaf.player.reset();
    play(0.1);
    EXPECT_EQ(closingThreadCount(), 1U);
    video->set(&FakeVideo::stallsOpen, false);
    EXPECT_TRUE(eventually([] { return closingThreadCount() == 0; }));
}

TEST_F(PlayerTest, TheProgramEndsWithAStalledDecoder) {
    video->set(&FakeVideo::stallsOpen, true);
    video->set(&FakeVideo::deaf, true);
    Seen& s = open();
    ASSERT_TRUE(eventually([&] { return video->decoders == 1; }));
    shutdownPlayers(); // a second at most
    EXPECT_EQ(closingThreadCount(), 0U);
    s.player.reset();
    video->set(&FakeVideo::stallsOpen, false);
    EXPECT_TRUE(eventually([&] { return video->decoders == 0; }));
}

TEST_F(PlayerTest, TwoAtOnce) {
    video->seconds = video->soundSeconds = video->duration = 3;
    Seen& first = openReady({.gain = 0});
    Seen& second = openReady({.start = 1});
    EXPECT_EQ(second.red, lumaOf(25));
    first.player->setPlaying(true);
    second.player->setPlaying(true);
    ASSERT_TRUE(playUntil([&] { return second.player->position() > 1.5; }));
    EXPECT_NEAR(first.player->position(), 0.5, 0.15);
    EXPECT_NEAR(pictureTime(first), first.player->position(), 0.1);
    EXPECT_NEAR(pictureTime(second), second.player->position(), 0.1);
    first.player->setPlaying(false);
    play(0.5);
    EXPECT_NEAR(first.player->position(), 0.5, 0.15);
    EXPECT_GT(second.player->position(), 1.9);
}

TEST_F(PlayerTest, ComesAndGoes) {
    for (int i = 0; i < 60; ++i) {
        Seen& s = open({.loop = i % 2 == 0});
        s.player->setPlaying(i % 3 != 0);
        if (i % 4 == 1) s.player->seek(0.5);
        play(0.01 * (i % 7));
        s.player.reset();
        EXPECT_LE(closingThreadCount(), 60U);
    }
    EXPECT_TRUE(eventually([] { return closingThreadCount() == 0; }));
    EXPECT_EQ(video->decoders, 0);
}
