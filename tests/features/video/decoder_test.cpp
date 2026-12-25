// Tests for the platform's own decoder (imlui.features.video.platform) on tiny files (data/, README.md there): what
// they hold, each picture's color and time, seeks, sound, a turned video, bytes instead of a file, errors; and a Video
// that plays one. Offline sound. Skipped where the platform has no decoder.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.audio.mixer;
import imlui.features.audio.service;
import imlui.features.video.convert;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.platform;
import imlui.features.video.player;
import imlui.lua.errors;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;

using namespace imlui;
using namespace imlui::video;

namespace {

const std::filesystem::path videoData{IMLUI_VIDEO_TEST_DATA};

MediaSource fileSource(const std::string& name) {
    return {.kind = MediaSource::Kind::File, .name = name, .path = videoData / name};
}

struct Picture {
    double time = 0;
    int width = 0;
    int height = 0;
    Rotation rotation = Rotation::None;
    std::vector<std::uint8_t> rgba{};
    [[nodiscard]] int red(int x, int y) const {
        return rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4];
    }
};

/// What comes until the end, or `most` items.
struct Heard {
    std::vector<Picture> pictures{};
    double soundFrom = -1;
    std::size_t soundFrames = 0;
    float peak = 0;
    bool ended = false;
    std::string error{};
    bool inOrder = true;
};

Heard readAll(Decoder& decoder, int most = 100000) {
    Heard h;
    double last = -1;
    for (int i = 0; i < most && !h.ended; ++i) {
        auto item = decoder.next();
        if (!item) {
            h.error = item.error();
            return h;
        }
        double time = last;
        if (const auto* frame = std::get_if<Frame>(&*item)) {
            time = frame->time;
            Picture p{.time = frame->time,
                      .width = frame->width,
                      .height = frame->height,
                      .rotation = frame->rotation,
                      .rgba = std::vector<std::uint8_t>(rgbaBytes(frame->width, frame->height))};
            EXPECT_TRUE(convertToRgba(*frame, p.rgba));
            h.pictures.push_back(std::move(p));
        } else if (const auto* sound = std::get_if<SoundChunk>(&*item)) {
            time = sound->time;
            if (h.soundFrom < 0) h.soundFrom = time;
            h.soundFrames += sound->samples.size() / static_cast<std::size_t>(audio::mixChannels);
            for (const float s : sound->samples) h.peak = std::max(h.peak, std::abs(s));
        } else {
            h.ended = true;
        }
        if (time < last) h.inOrder = false;
        last = time;
    }
    return h;
}

/// What a gray picture of this luma, in limited range, is on screen.
int redOf(int luma) { return static_cast<int>(std::lround((luma - 16) * 255.0 / 219.0)); }

/// Linux looks for FFmpeg when a video opens: what it says without it, empty when it is there.
std::string missingLibraries() {
#if defined(__linux__) && !defined(__ANDROID__)
    const auto opened = platformDecoder().value()->open(fileSource("plain.mp4"));
    if (!opened && opened.error().starts_with("video needs FFmpeg's libraries")) return opened.error();
#endif
    return {};
}

class DecoderTest : public ::testing::Test {
protected:
    void SetUp() override {
        auto made = platformDecoder();
        if (!made) GTEST_SKIP() << made.error();
        decoder = std::move(*made);
        if (const std::string missing = missingLibraries(); !missing.empty()) GTEST_SKIP() << missing;
    }
    void TearDown() override { decoder.reset(); }
    /// False when the test is to be skipped: a system without an H.264 decoder.
    bool open(const MediaSource& source) {
        auto opened = decoder->open(source);
        if (opened) {
            info = *opened;
            return true;
        }
        if (!opened.error().contains("has no decoder")) ADD_FAILURE() << opened.error();
        why = opened.error();
        return false;
    }

    std::unique_ptr<Decoder> decoder;
    MediaInfo info;
    std::string why;
};

} // namespace

#if defined(__linux__) && !defined(__ANDROID__)
TEST(PlatformDecoder, SaysWhatToInstall) {
    const std::string why = missingLibraries();
    if (why.empty()) GTEST_SKIP() << "FFmpeg is here";
    EXPECT_TRUE(why.contains("install ffmpeg") || why.contains("has a newer one")) << why;
}
#elif !defined(_WIN32) && !defined(__ANDROID__)
TEST(PlatformDecoder, SaysThatThereIsNone) {
    const auto made = platformDecoder();
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error(), "video isn't supported on this platform yet");
}
#endif

TEST_F(DecoderTest, GivesEachPictureAndTheSound) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    EXPECT_EQ(info.width, 160);
    EXPECT_EQ(info.height, 96);
    EXPECT_NEAR(info.duration, 1, 0.05);
    EXPECT_NEAR(info.frameInterval, 0.1, 1e-3);
    EXPECT_TRUE(info.hasVideo && info.hasAudio);
    EXPECT_EQ(info.rotation, Rotation::None);

    const Heard h = readAll(*decoder);
    EXPECT_TRUE(h.ended) << h.error;
    EXPECT_TRUE(h.inOrder);
    ASSERT_EQ(h.pictures.size(), 10U);
    for (int i = 0; i < 10; ++i) {
        const Picture& p = h.pictures[static_cast<std::size_t>(i)];
        EXPECT_NEAR(p.time, i * 0.1, 1e-3);
        EXPECT_NEAR(p.red(120, 70), redOf(16 + 20 * i), 4) << i;
        EXPECT_NEAR(p.red(40, 24), 255, 4) << i;
    }
    EXPECT_NEAR(h.soundFrom, 0, 0.05);
    EXPECT_NEAR(static_cast<double>(h.soundFrames), audio::mixRate, audio::mixRate * 0.06);
    EXPECT_GT(h.peak, 0.05F);
    EXPECT_LT(h.peak, 0.3F);
}

// 90 rows, stored as 96: the padding isn't shown, and U and V are found after it. (The pictures' times start at two
// pictures' length: Media Foundation doesn't apply the file's edit list to B-frames.)
TEST_F(DecoderTest, TakesBFramesAndPaddedRows) {
    if (!open(fileSource("bframes.mp4"))) GTEST_SKIP() << why;
    EXPECT_EQ(info.width, 160);
    EXPECT_EQ(info.height, 90);
    const Heard h = readAll(*decoder);
    EXPECT_TRUE(h.ended) << h.error;
    EXPECT_TRUE(h.inOrder);
    ASSERT_EQ(h.pictures.size(), 30U);
    for (int i = 0; i < 30; ++i) {
        const Picture& p = h.pictures[static_cast<std::size_t>(i)];
        EXPECT_EQ(p.height, 90);
        EXPECT_NEAR(p.time - h.pictures[0].time, i / 30.0, 1e-3);
        for (const int y : {0, 45, 89}) {
            EXPECT_NEAR(p.red(80, y), redOf(16 + 7 * i), 5) << i << " at " << y;
            // Gray: another plane read as U and V would tint it.
            EXPECT_NEAR(p.rgba[static_cast<std::size_t>(y) * 160 * 4 + 1], p.red(0, y), 3);
        }
    }
    EXPECT_NEAR(static_cast<double>(h.soundFrames), audio::mixRate, audio::mixRate * 0.06) << "mono, 44.1 kHz";
}

TEST_F(DecoderTest, SeeksToTheKeyFrameBefore) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    (void)readAll(*decoder, 5);
    ASSERT_TRUE(decoder->seek(0.75));
    Heard h = readAll(*decoder);
    ASSERT_FALSE(h.pictures.empty()) << h.error;
    EXPECT_NEAR(h.pictures.front().time, 0.5, 1e-3);
    EXPECT_NEAR(h.pictures.front().red(120, 70), redOf(116), 4);
    EXPECT_LE(h.soundFrom, 0.75);
    EXPECT_NEAR(h.pictures.back().time, 0.9, 1e-3);
    // After the end, back to the start: a loop.
    ASSERT_TRUE(h.ended);
    ASSERT_TRUE(decoder->seek(0));
    h = readAll(*decoder);
    EXPECT_EQ(h.pictures.size(), 10U);
    EXPECT_NEAR(h.pictures.front().time, 0, 1e-3);
}

TEST_F(DecoderTest, TellsAPhonesRotation) {
    if (!open(fileSource("turned.mp4"))) GTEST_SKIP() << why;
    EXPECT_EQ(info.rotation, Rotation::Clockwise270);
    const Heard h = readAll(*decoder, 3);
    ASSERT_FALSE(h.pictures.empty());
    EXPECT_EQ(h.pictures[0].rotation, Rotation::Clockwise270);
    EXPECT_NEAR(h.pictures[0].red(40, 24), 255, 4) << "as it is stored";
}

TEST_F(DecoderTest, ReadsBytes) {
    std::ifstream in{videoData / "plain.mp4", std::ios::binary};
    const std::vector<char> chars{std::istreambuf_iterator<char>{in}, {}};
    if (!open({.kind = MediaSource::Kind::Memory,
               .name = "app:/clips/plain.mp4",
               .bytes = std::as_bytes(std::span{chars})}))
        GTEST_SKIP() << why;
    EXPECT_NEAR(info.duration, 1, 0.05);
    ASSERT_TRUE(decoder->seek(0.6));
    const Heard h = readAll(*decoder);
    EXPECT_EQ(h.pictures.size(), 5U);
    EXPECT_TRUE(h.ended);
}

TEST_F(DecoderTest, LeavesPicturesOut) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    decoder->dropPictures();
    ASSERT_TRUE(decoder->seek(0));
    const Heard h = readAll(*decoder);
    EXPECT_TRUE(h.ended);
    EXPECT_TRUE(h.pictures.empty());
    EXPECT_GT(h.soundFrames, 40000U);
}

TEST_F(DecoderTest, SaysWhyItCantOpen) {
    const auto missing = decoder->open(fileSource("nothing.mp4"));
    ASSERT_FALSE(missing.has_value());
    EXPECT_TRUE(missing.error().contains("no such file")) << missing.error();

    decoder = platformDecoder().value();
    const auto text = decoder->open(fileSource("README.md"));
    ASSERT_FALSE(text.has_value());
    EXPECT_TRUE(text.error().contains("README.md")) << text.error();

    decoder = platformDecoder().value();
    decoder->cancel();
    EXPECT_FALSE(decoder->open(fileSource("plain.mp4")).has_value());
}

TEST_F(DecoderTest, StopsWhenItIsCancelled) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    (void)readAll(*decoder, 2);
    decoder->cancel();
    const Heard h = readAll(*decoder, 100);
    EXPECT_FALSE(h.ended && h.pictures.size() == 10U);
}

// As a player closes: from another thread, whatever the decoder is at.
TEST_F(DecoderTest, StopsInTheMiddleOfARead) {
    for (int round = 0; round < 20; ++round) {
        decoder = platformDecoder().value();
        if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
        std::atomic<bool> reading = false;
        std::string end;
        std::thread reader{[&] {
            while (end.empty()) {
                const auto item = decoder->next();
                reading = true;
                if (!item)
                    end = item.error();
                else if (std::holds_alternative<MediaEnd>(*item) && !decoder->seek(0))
                    end = "no seek";
            }
        }};
        while (!reading) std::this_thread::yield();
        std::this_thread::sleep_for(std::chrono::microseconds{round * 50});
        decoder->cancel();
        reader.join();
        EXPECT_FALSE(end.empty());
        EXPECT_FALSE(decoder->next().has_value());
        EXPECT_FALSE(decoder->seek(0));
    }
}

// The whole way: a script's Video, this platform's decoder, the pixels on screen.
TEST_F(DecoderTest, AVideoPlays) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    audio::newState();
    audio::setOffline(true);
    luaui::clearErrors();
    imlui::testing::RasterImage shot;
    {
        imlui::testing::HeadlessFrame h{imlui::testing::HeadlessFrame::Options{
            .width = 300,
            .height = 300,
            .builtins = true,
            .textureBackend = true,
            .keepTextures = true,
            .afterRender = [&] { shot = imlui::testing::rasterize(*ImGui::GetDrawData(), h.textures()); }}};
        h.resources().mount("app:/", std::make_shared<DirectoryMount>(videoData));
        const auto holds = [&](const std::string& condition) { return h.run("assert(" + condition + ")").empty(); };
        const auto until = [&](const std::string& condition) {
            for (int i = 0; i < 3000 && !holds(condition); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                (void)audio::renderOffline(800);
                runPosted();
                h.renderFrame("root");
            }
            return holds(condition);
        };
        const auto framesUntil = [&](const std::function<bool()>& done) { // time for its decoder, none for its clock
            for (int i = 0; i < 1000 && !done(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                runPosted();
                h.renderFrame("root");
            }
        };
        const auto red = [&](float x, float y) {
            const ImVec2 origin = ImGui::GetStyle().WindowPadding;
            return int{shot.rgba[(static_cast<std::size_t>(y + origin.y) * 300 + static_cast<std::size_t>(x + origin.x)) *
                                 4]};
        };
        EXPECT_EQ(h.run("ended = 0; v = Video { 'plain.mp4', position = 0.35, "
                        "onEnded = function() ended = ended + 1 end }; root = Column { v }"),
                  "");
        EXPECT_TRUE(until("v.status == 'ready' and v.videoWidth == 160"));
        framesUntil([&] { return std::abs(red(120, 70) - redOf(76)) <= 4; });
        EXPECT_NEAR(red(120, 70), redOf(76), 4) << "the picture at 0.3 s";
        EXPECT_EQ(h.run("v:play()"), "");
        EXPECT_TRUE(until("ended == 1"));
        EXPECT_NEAR(red(120, 70), redOf(196), 4) << "the last";
        // On its side: the marked quarter is seen at the bottom left.
        EXPECT_EQ(h.run("v = Video { 'turned.mp4' }; root = Column { v }"), "");
        EXPECT_TRUE(until("v.videoWidth == 96 and v.videoHeight == 160"));
        framesUntil([&] { return std::abs(red(24, 120) - 255) <= 4; });
        EXPECT_NEAR(red(24, 120), 255, 4);
        EXPECT_NEAR(red(24, 40), 0, 4);
        EXPECT_NEAR(red(72, 120), 0, 4);
    }
    EXPECT_TRUE(luaui::errors().empty());
    shutdownPlayers();
    EXPECT_EQ(closingThreadCount(), 0U);
    audio::setOffline(false);
    runPosted();
    clearFrameRequests();
}
