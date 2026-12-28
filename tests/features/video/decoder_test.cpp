// Tests for the platform's own decoder (imlui.features.video.platform) on tiny files (data/, README.md there): what
// they hold, each picture's color and time, seeks, sound, a turned video, bytes instead of a file, errors; and a Video
// that plays one. Offline sound. Skipped where the platform has no decoder. All of it twice, on the GPU (where
// it can, else what is there instead: gpu_decoder_test.cpp has what is the GPU's own) and in software.
#include <gtest/gtest.h>

#if defined(__ANDROID__)
#include <android/api-level.h>
#include <dlfcn.h>
#endif

import std;

import imgui;
import imlui.features.audio.mixer;
import imlui.features.audio.service;
import imlui.features.video.convert;
import imlui.features.video.decode_threads;
import imlui.features.video.decoder;
import imlui.features.video.decoder_maker;
import imlui.features.video.frame;
import imlui.features.video.language;
import imlui.features.video.platform;
import imlui.features.video.player;
import imlui.lua.errors;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
#if defined(__ANDROID__)
import imlui.test.http_server;
import imlui.test.log_capture;
#endif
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
            for (const float s : sound->samples)
                h.peak = std::max(h.peak, std::abs(s));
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

/// The middles of a picture's quarters: the top left, the top right, the bottom left, the bottom right.
void expectQuarters(const Picture& p, const std::array<std::array<int, 3>, 4>& colors, int tolerance) {
    for (std::size_t q = 0; q < 4; ++q) {
        const std::size_t x = static_cast<std::size_t>(p.width) * (q % 2 * 2 + 1) / 4;
        const std::size_t y = static_cast<std::size_t>(p.height) * (q / 2 * 2 + 1) / 4;
        for (std::size_t c = 0; c < 3; ++c)
            EXPECT_NEAR(p.rgba[(y * static_cast<std::size_t>(p.width) + x) * 4 + c], colors[q][c], tolerance)
                << "quarter " << q << ", channel " << c;
    }
}

/// Linux looks for FFmpeg when a video opens: what it says without it, empty when it is there.
std::string missingLibraries() {
#if defined(__linux__) && !defined(__ANDROID__)
    const auto opened = platformDecoder().value()->open(fileSource("plain.mp4"));
    if (!opened && opened.error().starts_with("video needs FFmpeg's libraries")) return opened.error();
#endif
    return {};
}

#if defined(__ANDROID__)
/// Threads that answer the system's calls back into this process, which an app has and a program run in a shell
/// doesn't: Android 10's extractor service waits for an answer when a file is closed.
void answerTheSystem() {
    void* const binder = dlopen("libbinder_ndk.so", RTLD_NOW);
    if (void* const start = binder ? dlsym(binder, "ABinderProcess_startThreadPool") : nullptr)
        reinterpret_cast<void (*)()>(start)();
}
/// Android 10 enters a cut a picture early and doesn't know VP9 in an MP4.
bool isAndroid10() { return android_get_device_api_level() < 30; }
#else
bool isAndroid10() { return false; }
#endif

/// The parameter: DecoderOptions::gpu.
class DecoderTest : public ::testing::TestWithParam<bool> {
protected:
#if defined(__ANDROID__)
    static void SetUpTestSuite() { answerTheSystem(); }
#endif
    void SetUp() override {
        auto made = platformDecoder({.gpu = GetParam()});
        if (!made) GTEST_SKIP() << made.error();
        decoder = std::move(*made);
        if (const std::string missing = missingLibraries(); !missing.empty()) GTEST_SKIP() << missing;
    }
    void TearDown() override { decoder.reset(); }
    static std::unique_ptr<Decoder> another() { return platformDecoder({.gpu = GetParam()}).value(); }
    /// False when the test is to be skipped: a system without an H.264 decoder.
    bool open(const MediaSource& source) {
        auto opened = decoder->open(source);
        if (opened) {
            info = *opened;
            return true;
        }
        const bool lacks = opened.error().contains("has no decoder") || opened.error().contains("doesn't take it");
        if (!lacks) ADD_FAILURE() << opened.error();
        why = opened.error();
        return false;
    }

    /// Android's decoders say that they don't take a file at its first picture, not when it is opened.
    static bool refusedLate([[maybe_unused]] const Heard& h) {
#if defined(__ANDROID__)
        if (h.pictures.empty() && !h.error.empty()) {
            std::println("{}", h.error);
            return true;
        }
#endif
        return false;
    }

    std::unique_ptr<Decoder> decoder;
    MediaInfo info;
    std::string why;
};

INSTANTIATE_TEST_SUITE_P(Platform, DecoderTest, ::testing::Bool(),
                         [](const auto& param) { return param.param ? "Gpu" : "Software"; });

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

TEST_P(DecoderTest, GivesEachPictureAndTheSound) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    EXPECT_EQ(info.width, 160);
    EXPECT_EQ(info.height, 96);
    EXPECT_NEAR(info.duration, 1, 0.05);
    EXPECT_TRUE(decoder->seekable());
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
    if (!GetParam()) EXPECT_EQ(decoder->decoding(), Decoding::Software);
}

// 90 rows, stored as 96: the padding isn't shown, and U and V are found after it. The first picture is stored two
// pictures late, which the file's edit list takes back: it comes with the sound.
TEST_P(DecoderTest, TakesBFramesAndPaddedRows) {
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
        EXPECT_NEAR(p.time, i / 30.0, 1e-3);
        for (const int y : {0, 45, 89}) {
            EXPECT_NEAR(p.red(80, y), redOf(16 + 7 * i), 5) << i << " at " << y;
            // Gray: another plane read as U and V would tint it.
            EXPECT_NEAR(p.rgba[static_cast<std::size_t>(y) * 160 * 4 + 1], p.red(0, y), 3);
        }
    }
    EXPECT_NEAR(h.soundFrom, 0, 0.025);
    EXPECT_NEAR(static_cast<double>(h.soundFrames), audio::mixRate, audio::mixRate * 0.06) << "mono, 44.1 kHz";

    // A seek counts the same times.
    ASSERT_TRUE(decoder->seek(0.7));
    const Heard later = readAll(*decoder);
    ASSERT_FALSE(later.pictures.empty()) << later.error;
    EXPECT_NEAR(later.pictures.front().time, 19 / 30.0, 1e-3) << "the key frame before";
    EXPECT_NEAR(later.pictures.front().red(80, 45), redOf(16 + 7 * 19), 5);
    EXPECT_LE(later.soundFrom, 0.7 + 0.025) << "within a packet of it";
}

// A cut that starts between two key frames, as phones' and editors' do: what is before it is decoded, not shown.
TEST_P(DecoderTest, StartsWhereACutDoes) {
    if (isAndroid10()) GTEST_SKIP() << "Android 10 takes a cut only roughly";
    if (!open(fileSource("cut.mp4"))) GTEST_SKIP() << why;
    EXPECT_NEAR(info.duration, 0.8, 0.01);
    const Heard h = readAll(*decoder);
    EXPECT_TRUE(h.ended) << h.error;
    EXPECT_TRUE(h.inOrder);
    ASSERT_GE(h.pictures.size(), 24U);
    const auto first = std::ranges::find_if(h.pictures, [](const Picture& p) { return p.time > -1e-3; });
    ASSERT_NE(first, h.pictures.end());
#if !defined(__ANDROID__) // gives them, by times before 0
    EXPECT_EQ(first, h.pictures.begin());
#endif
    EXPECT_NEAR(first->time, 0, 1e-3);
    EXPECT_NEAR(first->red(80, 45), redOf(16 + 7 * 6), 5) << "picture 6 of the whole";
    EXPECT_NEAR(h.soundFrom, 0, 0.11);
}

// VP9 in 8 bits: Windows' decoder also takes a wish for 10, and then never answers.
TEST_P(DecoderTest, TakesVp9) {
    if (isAndroid10()) GTEST_SKIP() << "Android 10 doesn't find VP9 in an MP4";
    if (!open(fileSource("vp9.mp4"))) GTEST_SKIP() << why;
    const Heard h = readAll(*decoder);
    EXPECT_TRUE(h.ended) << h.error;
    ASSERT_EQ(h.pictures.size(), 10U);
    EXPECT_NEAR(h.pictures[5].red(120, 70), redOf(116), 5);
    EXPECT_NEAR(h.pictures[5].red(40, 24), 255, 5);
}

// More than 8 bits a color, or colors for each pixel: the quarters white, half gray, dark gray and red.
TEST_P(DecoderTest, TakesDeepAndFinePictures) {
    for (const char* const name : {"deep.mp4", "deep422.mp4", "full444.mp4"}) {
        SCOPED_TRACE(name);
        decoder = another();
#if defined(__linux__) && !defined(__ANDROID__)
        ASSERT_TRUE(open(fileSource(name))) << why;
#else
        if (!open(fileSource(name))) continue; // few devices have a decoder, Windows none
#endif
        const Heard h = readAll(*decoder);
        if (refusedLate(h)) continue;
        EXPECT_TRUE(h.ended) << h.error;
        ASSERT_EQ(h.pictures.size(), 5U);
        expectQuarters(h.pictures[2], {{{255, 255, 255}, {128, 128, 128}, {255, 0, 0}, {0, 0, 0}}}, 4);
    }
}

// HDR10 and HLG on a screen without HDR: paper white, a gray card, a dark red and the brightest there is, the same in
// both. In HEVC and in AV1: a system may have a decoder for one of them.
TEST_P(DecoderTest, ShowsHdrOnAnyScreen) {
    int shown = 0;
    for (const char* const name : {"hdr10.mp4", "hdr10-av1.mp4", "hlg.mp4", "hlg-av1.mp4"}) {
        SCOPED_TRACE(name);
        decoder = another();
        if (!open(fileSource(name))) {
            std::println("{}", why);
            continue;
        }
        const Heard h = readAll(*decoder);
        if (refusedLate(h)) continue;
        ++shown;
        EXPECT_EQ(info.width, 160);
        EXPECT_TRUE(h.ended) << h.error;
        ASSERT_EQ(h.pictures.size(), 5U);
        expectQuarters(h.pictures[2], {{{229, 229, 229}, {100, 100, 100}, {135, 65, 65}, {255, 255, 255}}}, 5);
    }
    if (shown == 0) GTEST_SKIP() << "no decoder for any of them";
}

// Pixels a third wider than they are high: stored 120 x 90, shown 160 x 90.
TEST_P(DecoderTest, TellsTheShapeOfThePixels) {
    if (!open(fileSource("wide.mp4"))) GTEST_SKIP() << why;
    EXPECT_EQ(info.width, 160);
    EXPECT_EQ(info.height, 90);
    const Heard h = readAll(*decoder, 3);
    ASSERT_FALSE(h.pictures.empty()) << h.error;
    EXPECT_EQ(h.pictures[0].width, 120);
    EXPECT_EQ(h.pictures[0].height, 90);
}

TEST_P(DecoderTest, SeeksToTheKeyFrameBefore) {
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

TEST_P(DecoderTest, ListsTheSoundsAndTakesAnother) {
    if (!open(fileSource("tracks.mp4"))) GTEST_SKIP() << why;
    ASSERT_EQ(info.soundTracks.size(), 2U);
    EXPECT_EQ(languageTag(info.soundTracks[0].language), "en");
    EXPECT_EQ(languageTag(info.soundTracks[1].language), "de");
    EXPECT_EQ(info.soundTracks[0].channels, 1);
    EXPECT_EQ(info.soundTracks[1].channels, 2);
#if defined(_WIN32) // the others don't tell an MP4's
    EXPECT_EQ(info.soundTracks[0].label, "Commentary");
#endif
    EXPECT_EQ(info.soundTracks[1].label, "");
    ASSERT_EQ(info.soundTrack, 1U) << "the file's default";
    constexpr float between = 0.3F; // the first is quiet, the second loud
    const auto whole = [](const Heard& h) {
        EXPECT_TRUE(h.ended) << h.error;
        EXPECT_TRUE(h.inOrder);
        EXPECT_EQ(h.pictures.size(), 30U);
        EXPECT_NEAR(h.soundFrom, 0, 0.025);
        EXPECT_NEAR(static_cast<double>(h.soundFrames) / audio::mixRate, 3, 0.06);
    };
    Heard h = readAll(*decoder);
    whole(h);
    EXPECT_GT(h.peak, between);

    EXPECT_FALSE(decoder->chooseSound(2));
    ASSERT_TRUE(decoder->chooseSound(0));
    ASSERT_TRUE(decoder->seek(0));
    h = readAll(*decoder);
    whole(h);
    EXPECT_LT(h.peak, between);
    EXPECT_GT(h.peak, 0.05F);

    // In the middle, as a player does: back to the key frame for the pictures, both sounds from the place on.
    ASSERT_TRUE(decoder->seek(0));
    (void)readAll(*decoder, 40);
    ASSERT_TRUE(decoder->chooseSound(1));
    ASSERT_TRUE(decoder->seek(1.8));
    h = readAll(*decoder);
    EXPECT_TRUE(h.ended) << h.error;
    ASSERT_EQ(h.pictures.size(), 15U);
    EXPECT_NEAR(h.pictures.front().time, 1.5, 1e-3);
    EXPECT_NEAR(h.pictures.back().red(120, 70), redOf(16 + 7 * 29), 5);
    EXPECT_LE(h.soundFrom, 1.8);
    EXPECT_GT(h.peak, between);
    ASSERT_TRUE(decoder->chooseSound(1)) << "the same again";
    ASSERT_TRUE(decoder->seek(2.5));
    EXPECT_GT(readAll(*decoder).peak, between);
}

#if defined(__linux__) && !defined(__ANDROID__)
namespace {
/// FFmpeg may be built without HLS.
bool lacksHls(const std::string& error) { return error.contains("not a video or sound FFmpeg can read"); }
} // namespace

// HLS in two qualities: one plays (FFmpeg's choice), with its own sounds alone.
TEST_P(DecoderTest, ListsTheChosenQualitysSounds) {
    auto opened = decoder->open(fileSource("hls/qualities.m3u8"));
    if (!opened && lacksHls(opened.error())) GTEST_SKIP() << opened.error();
    ASSERT_TRUE(opened) << opened.error();
    EXPECT_EQ(opened->soundTracks.size(), 1U);
    EXPECT_EQ(opened->soundTrack, 0U);
    EXPECT_TRUE(decoder->seekable());
    const Heard h = readAll(*decoder);
    EXPECT_TRUE(h.ended) << h.error;
    EXPECT_EQ(h.pictures.size(), 10U);
    EXPECT_GT(h.peak, 0.05F);

    // Two languages for each quality, in lists of their own.
    decoder = another();
    opened = decoder->open(fileSource("hls/sounds.m3u8"));
    ASSERT_TRUE(opened) << opened.error();
    ASSERT_EQ(opened->soundTracks.size(), 2U);
    EXPECT_EQ(opened->soundTracks[0].language, "en");
    EXPECT_EQ(opened->soundTracks[1].language, "de");
    ASSERT_TRUE(decoder->chooseSound(1 - opened->soundTrack));
    ASSERT_TRUE(decoder->seek(0));
    const Heard other = readAll(*decoder);
    EXPECT_TRUE(other.ended) << other.error;
    EXPECT_GT(other.peak, 0.05F);
}

// A list without an end is a live stream's.
TEST_P(DecoderTest, ALiveStreamGoesOnAfterASeek) {
    const auto opened = decoder->open(fileSource("hls/live.m3u8"));
    if (!opened && lacksHls(opened.error())) GTEST_SKIP() << opened.error();
    ASSERT_TRUE(opened) << opened.error();
    EXPECT_EQ(opened->duration, 0);
    EXPECT_FALSE(decoder->seekable());
    double last = -1;
    for (int i = 0; i < 12; ++i) {
        EXPECT_FALSE(decoder->seek(i % 2 * 0.5));
        const auto item = decoder->next();
        ASSERT_TRUE(item) << item.error();
        const auto* const frame = std::get_if<Frame>(&*item);
        const auto* const sound = std::get_if<SoundChunk>(&*item);
        ASSERT_TRUE(frame || sound);
        const double time = frame ? frame->time : sound->time;
        EXPECT_GE(time, last);
        last = time;
    }
    EXPECT_GT(last, 0);
}
#endif

TEST_P(DecoderTest, AFileIsLoaded) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    EXPECT_EQ(decoder->loadedUntil(), std::numeric_limits<double>::infinity());
}

TEST_P(DecoderTest, TellsAPhonesRotation) {
    if (!open(fileSource("turned.mp4"))) GTEST_SKIP() << why;
    EXPECT_EQ(info.rotation, Rotation::Clockwise270);
    const Heard h = readAll(*decoder, 3);
    ASSERT_FALSE(h.pictures.empty());
    EXPECT_EQ(h.pictures[0].rotation, Rotation::Clockwise270);
    EXPECT_NEAR(h.pictures[0].red(40, 24), 255, 4) << "as it is stored";
}

TEST_P(DecoderTest, ReadsBytes) {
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

TEST_P(DecoderTest, LeavesPicturesOut) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    decoder->dropPictures();
    ASSERT_TRUE(decoder->seek(0));
    const Heard h = readAll(*decoder);
    EXPECT_TRUE(h.ended);
    EXPECT_TRUE(h.pictures.empty());
    EXPECT_GT(h.soundFrames, 40000U);
}

// A silent video in a terminal: nothing comes, and it goes anywhere, as a loop and a slider ask.
TEST_P(DecoderTest, WithoutPicturesASilentOneGoesAnywhere) {
    if (!open(fileSource("wide.mp4"))) GTEST_SKIP() << why;
    ASSERT_FALSE(info.hasAudio);
    decoder->dropPictures();
    for (const double place : {0.0, 0.3, 0.0}) {
        const Heard h = readAll(*decoder);
        EXPECT_TRUE(h.ended) << h.error;
        EXPECT_TRUE(h.pictures.empty());
        EXPECT_TRUE(decoder->seek(place)) << place;
    }
    decoder->cancel();
    EXPECT_FALSE(decoder->seek(0));
}

TEST_P(DecoderTest, SaysWhyItCantOpen) {
    const auto missing = decoder->open(fileSource("nothing.mp4"));
    ASSERT_FALSE(missing.has_value());
    EXPECT_TRUE(missing.error().contains("no such file")) << missing.error();

    decoder = another();
    const auto text = decoder->open(fileSource("README.md"));
    ASSERT_FALSE(text.has_value());
    EXPECT_TRUE(text.error().contains("README.md")) << text.error();

    decoder = another();
    decoder->cancel();
    EXPECT_FALSE(decoder->open(fileSource("plain.mp4")).has_value());
}

TEST_P(DecoderTest, StopsWhenItIsCancelled) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    (void)readAll(*decoder, 2);
    decoder->cancel();
    const Heard h = readAll(*decoder, 100);
    EXPECT_FALSE(h.ended && h.pictures.size() == 10U);
}

// As a player closes: from another thread, whatever the decoder is at.
TEST_P(DecoderTest, StopsInTheMiddleOfARead) {
    for (int round = 0; round < 20; ++round) {
        decoder = another();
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
        while (!reading)
            std::this_thread::yield();
        std::this_thread::sleep_for(std::chrono::microseconds{round * 50});
        decoder->cancel();
        reader.join();
        EXPECT_FALSE(end.empty());
        EXPECT_FALSE(decoder->next().has_value());
        EXPECT_FALSE(decoder->seek(0));
    }
}

// A decoder that takes every packet and gives neither a picture nor an error, as Android's do with what they can't
// decode: no way leads to a picture, and what is said is an error, not the sound alone.
TEST_P(DecoderTest, AFileWithoutAnyPictureIsAnError) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    for (const char* name : {"no-pictures.mp4", "no-pictures-long.mp4"}) {
        SCOPED_TRACE(name);
#if defined(__ANDROID__)
        decoder = another();
        ASSERT_TRUE(open(fileSource(name))) << why;
        const Heard h = readAll(*decoder);
        EXPECT_TRUE(h.pictures.empty());
        EXPECT_TRUE(h.error.contains("Android's decoder")) << h.error;
#endif
        setDecoderFactory([](bool) { return another(); });
        audio::newState();
        audio::setOffline(true);
        {
            Player player{fileSource(name), Player::Options{}};
            player.setPlaying(true);
            // Each decoder that doesn't answer is waited for a few seconds.
            const auto last = std::chrono::steady_clock::now() + std::chrono::seconds{60};
            for (int i = 0; std::chrono::steady_clock::now() < last && player.status() != Player::Status::Error; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                (void)audio::renderOffline(800);
                runPosted();
                player.update(i / 60.0);
            }
            EXPECT_EQ(player.status(), Player::Status::Error);
            EXPECT_FALSE(player.error().empty());
        }
        shutdownPlayers();
        audio::setOffline(false);
        setDecoderFactory({});
        runPosted();
        clearFrameRequests();
    }
}

// The last moment is a place like any other, also where the file's own times are later than the video's (B-frames).
TEST_P(DecoderTest, SeeksToTheLastMoment) {
    for (const char* const name : {"plain.mp4", "bframes.mp4", "cut.mp4", "wide.mp4"}) {
        SCOPED_TRACE(name);
        decoder = another();
        if (!open(fileSource(name))) GTEST_SKIP() << why;
        const Heard whole = readAll(*decoder);
        ASSERT_FALSE(whole.pictures.empty()) << whole.error;
        ASSERT_TRUE(decoder->seek(info.duration - 0.001));
        const Heard last = readAll(*decoder);
        EXPECT_TRUE(last.ended) << last.error;
        ASSERT_FALSE(last.pictures.empty());
        EXPECT_NEAR(last.pictures.back().time, whole.pictures.back().time, 1e-3);
    }
}

// Played to its end, there and not rendered meanwhile, and sought to it: it stays there with its last picture.
TEST_P(DecoderTest, EndsAndShowsTheEndAgain) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    setDecoderFactory([](bool) { return another(); });
    audio::newState();
    audio::setOffline(true);
    for (const char* const name : {"bframes.mp4", "wide.mp4"}) { // with sound, and silent
        SCOPED_TRACE(name);
        Player player{fileSource(name), Player::Options{}};
        bool rendered = true;
        int updates = 0;
        imlui::testing::HeadlessFrame h{imlui::testing::HeadlessFrame::Options{
            .width = 60, .height = 40, .textureBackend = true, .keepTextures = true, .afterTree = [&] {
                player.update(++updates / 60.0);
                if (rendered) player.present();
            }}};
        const auto until = [&](const std::function<bool()>& done) {
            for (int i = 0; i < 5000 && player.error().empty(); ++i) {
                if (done()) return true;
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                (void)audio::renderOffline(800);
                runPosted();
                h.renderFrame("nothing");
            }
            return false;
        };
        const auto updated = [&](int times) { return until([&, last = updates + times] { return updates >= last; }); };
        const auto shown = [&] {
            return player.picture().shownGeneration() != 0 && player.status() == Player::Status::Ready;
        };
        player.setPlaying(true);
        EXPECT_TRUE(until([&] { return player.takeEnded(); })) << "seen: " << player.error();
        EXPECT_TRUE(updated(30)) << "at its end: " << player.error();
        player.seek(player.duration());
        EXPECT_TRUE(updated(30) && until(shown)) << "sought: " << player.error();
        player.setPlaying(true);
        EXPECT_TRUE(updated(5)) << "again: " << player.error();
        rendered = false;
        EXPECT_TRUE(until([&] { return player.takeEnded(); })) << "hidden: " << player.error();
        rendered = true;
        EXPECT_TRUE(updated(30) && until(shown)) << "shown again: " << player.error();
        EXPECT_EQ(player.position(), player.duration());
    }
    shutdownPlayers();
    audio::setOffline(false);
    setDecoderFactory({});
    runPosted();
    clearFrameRequests();
}

#if defined(__ANDROID__)
// cancel() at any step of an open, a seek, a change of the sound or of the decoder: it fails, and no other step is
// taken. How long the one under way takes is up to the device, so no time is measured.
TEST_P(DecoderTest, CancelledItTakesNoOtherStep) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    int steps = 0;
    int cancelAt = 0; // 0: never
    const auto stepsOf = [&](const std::string& name, const std::function<bool()>& prepare,
                             const std::function<bool()>& work) {
        const auto start = [&] {
            decoder = platformDecoder({.gpu = GetParam(),
                                       .step =
                                           [&] {
                                               if (++steps == cancelAt) decoder->cancel();
                                           }})
                          .value();
            cancelAt = 0;
            return prepare();
        };
        for (int at = 1;; ++at) { // up to a round that is through before it
            SCOPED_TRACE(std::format("{}, step {}", name, at));
            if (!start()) {
                ADD_FAILURE() << why;
                return 0;
            }
            steps = 0;
            cancelAt = at;
            const bool worked = work();
            if (steps < at) return steps;
            EXPECT_FALSE(worked);
            EXPECT_EQ(steps, at);
            EXPECT_TRUE(decoder->seekable()) << "a cancelled seek says nothing about the source";
            const auto after = decoder->next();
            EXPECT_EQ(after.error_or(""), "cancelled");
            EXPECT_EQ(steps, at);
            if (::testing::Test::HasFailure()) return 0;
        }
    };
    const auto opens = [&](const char* name) {
        return [&, name] {
            const auto opened = decoder->open(fileSource(name));
            if (!opened) why = opened.error();
            if (cancelAt != 0 && steps >= cancelAt) EXPECT_EQ(opened.error_or(""), "cancelled");
            return opened.has_value();
        };
    };
    const auto nothing = [] { return true; };
    EXPECT_GE(stepsOf("an open", nothing, opens("plain.mp4")), 7)
        << "the file, two codecs made and started, two streams";
    (void)stepsOf("an open of 10 bits", nothing, opens("deep.mp4")); // more ways to its pictures
    const auto plays = [&] { return opens("plain.mp4")() && readAll(*decoder).ended; };
    EXPECT_GE(stepsOf("a seek", plays, [&] { return decoder->seek(0.7); }), 3) << "the file, two codecs";
    EXPECT_GE(stepsOf("a seek to the start", plays, [&] { return decoder->seek(0); }), 3);
    EXPECT_GE(stepsOf("another sound", opens("tracks.mp4"), [&] { return decoder->chooseSound(0); }), 3)
        << "its codec made and started, the stream";
    // No decoder gives a picture of it: each makes way for the next.
    EXPECT_GE(stepsOf("a change of decoder", opens("no-pictures.mp4"),
                      [&] {
                          const Heard h = readAll(*decoder);
                          if (steps >= cancelAt) EXPECT_EQ(h.error, "cancelled");
                          return h.ended;
                      }),
              6);
}

// The extractor's own way to the start leaves an Ogg where it was: a loop over one ended at once.
TEST_P(DecoderTest, GoesBackToTheStartOfAnOgg) {
    for (const char* const name : {"tone.ogg", "tone.opus"}) {
        SCOPED_TRACE(name);
        decoder = another();
        ASSERT_TRUE(open(fileSource(name))) << why;
        const Heard first = readAll(*decoder);
        ASSERT_TRUE(first.ended) << first.error;
        ASSERT_TRUE(decoder->seek(0));
        const Heard again = readAll(*decoder);
        EXPECT_NEAR(again.soundFrom, first.soundFrom, 1e-3) << again.error;
        EXPECT_NEAR(static_cast<double>(again.soundFrames), static_cast<double>(first.soundFrames),
                    audio::mixRate * 0.02);
    }
}

MediaSource urlSource(const test::HttpServer& server, std::string_view file, test::HttpServer::Answers answers) {
    return {.kind = MediaSource::Kind::Url, .name = server.url(file, answers)};
}

/// Android reads a URL with Java, which an app has and a program run in a shell doesn't.
bool readsUrls(const test::HttpServer& server) {
    const auto opened =
        platformDecoder().value()->open(urlSource(server, "plain.mp4", test::HttpServer::Answers::Whole));
    if (!opened) std::println("{}", opened.error());
    return opened || !opened.error().contains("there is no Java VM");
}

using Answers = test::HttpServer::Answers;

// A server that gives no parts of a file: known from the start, and what is refused changes nothing.
TEST_P(DecoderTest, AServerWithoutRangesCantBeSought) {
    const test::HttpServer server{videoData};
    if (!readsUrls(server)) GTEST_SKIP() << "no app";
    for (const Answers answers : {Answers::Whole, Answers::Endless}) {
        SCOPED_TRACE(static_cast<int>(answers));
        decoder = another();
        ASSERT_TRUE(open(urlSource(server, "plain.mp4", answers))) << why;
        EXPECT_FALSE(decoder->seekable());
        EXPECT_NEAR(info.duration, 1, 0.05);
        const Heard before = readAll(*decoder, 8);
        const int requests = server.requests();
        EXPECT_FALSE(decoder->seek(0.7));
        EXPECT_FALSE(decoder->seek(0));
        EXPECT_FALSE(decoder->seekable());
        EXPECT_EQ(server.requests(), requests);
        const Heard after = readAll(*decoder);
        EXPECT_TRUE(after.ended) << after.error;
        EXPECT_EQ(before.pictures.size() + after.pictures.size(), 10U);
        EXPECT_FALSE(decoder->seek(0)) << "for a loop";
    }
    decoder = another();
    ASSERT_TRUE(open(urlSource(server, "plain.mp4", Answers::Parts))) << why;
    EXPECT_TRUE(decoder->seekable());
    ASSERT_TRUE(decoder->seek(0.7));
    const Heard later = readAll(*decoder);
    ASSERT_FALSE(later.pictures.empty()) << later.error;
    EXPECT_NEAR(later.pictures.front().time, 0.5, 1e-3) << "the key frame before";
    ASSERT_TRUE(decoder->seek(0));
    EXPECT_EQ(readAll(*decoder).pictures.size(), 10U);
}

// Another way to the pictures begins at the start again, which such a server gives: as with a file.
TEST_P(DecoderTest, AServerWithoutRangesLeavesTheOtherDecoders) {
    const test::HttpServer server{videoData};
    if (!readsUrls(server)) GTEST_SKIP() << "no app";
    for (const char* const name : {"plain.mp4", "deep.mp4", "hdr10.mp4", "no-pictures-long.mp4"}) {
        SCOPED_TRACE(name);
        std::array<Heard, 2> heard;
        for (std::size_t i = 0; i < heard.size(); ++i) {
            decoder = another();
            if (open(i == 0 ? fileSource(name) : urlSource(server, name, Answers::Whole)))
                heard[i] = readAll(*decoder);
            else
                heard[i].error = "not opened";
        }
        EXPECT_EQ(heard[0].pictures.size(), heard[1].pictures.size());
        EXPECT_EQ(heard[0].error, heard[1].error);
    }
}

// A loop over it: opened again for each round when its length is known, else it ends and the log says why.
TEST_P(DecoderTest, LoopsOverAServerWithoutRanges) {
    const test::HttpServer server{videoData};
    if (!readsUrls(server)) GTEST_SKIP() << "no app";
    setDecoderFactory([](bool) { return another(); });
    audio::newState();
    audio::setOffline(true);
    const auto until = [](Player& player, const std::function<bool()>& done) {
        for (int i = 0; i < 10000 && player.error().empty(); ++i) {
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
            (void)audio::renderOffline(800);
            runPosted();
            player.update(i / 60.0);
        }
        return false;
    };
    {
        Player player{urlSource(server, "plain.mp4", Answers::Whole), Player::Options{.loop = true}};
        ASSERT_TRUE(until(player, [&] { return player.status() == Player::Status::Ready; })) << player.error();
        EXPECT_FALSE(player.seekable()) << "before anything asked for a place";
        const int requests = server.requests();
        player.setPlaying(true);
        for (int round = 1; round <= 2; ++round) {
            EXPECT_TRUE(until(player, [&] { return player.position() > 0.6; })) << round << player.error();
            EXPECT_TRUE(until(player, [&] { return player.position() < 0.4; })) << round << player.error();
        }
        EXPECT_GE(server.requests(), requests + 2);
        EXPECT_FALSE(player.takeEnded());
        EXPECT_EQ(player.error(), "");
    }
    {
        test::LogCapture capture;
        Player player{urlSource(server, "live.mp4", Answers::Endless), Player::Options{.loop = true}};
        player.setPlaying(true);
        EXPECT_TRUE(until(player, [&] { return player.takeEnded(); })) << player.error();
        EXPECT_FALSE(player.playing());
        const std::string log = capture.take();
        EXPECT_TRUE(log.contains("doesn't loop: it can't go back to its start, and its length isn't known")) << log;
    }
    shutdownPlayers();
    audio::setOffline(false);
    setDecoderFactory({});
    runPosted();
    clearFrameRequests();
}

// What Android's own decoder doesn't do, or breaks off at, and the device's does, plays when software was asked for.
TEST(VideoDecoderChoice, SoftwareMakesWayForTheDevicesDecoder) {
    answerTheSystem();
    for (const char* const name : {"plain.mp4", "deep.mp4", "deep422.mp4", "full444.mp4", "hdr10.mp4", "hlg.mp4"}) {
        SCOPED_TRACE(name);
        std::array<std::size_t, 2> pictures{}; // of the software one, the device's
        for (const bool gpu : {false, true}) {
            const auto decoder = platformDecoder({.gpu = gpu}).value();
            if (!decoder->open(fileSource(name))) continue;
            const Heard h = readAll(*decoder);
            EXPECT_TRUE(!h.pictures.empty() || !h.error.empty());
            pictures[gpu] = h.pictures.size();
        }
        EXPECT_EQ(pictures[0], pictures[1]);
    }
}
#endif

// A script's Video that plays, given the platform's other decoder and back.
TEST(VideoDecoderChoice, ChangesWhileItPlays) {
    if (const auto made = platformDecoder(); !made) GTEST_SKIP() << made.error();
    if (const std::string missing = missingLibraries(); !missing.empty()) GTEST_SKIP() << missing;
#if defined(__ANDROID__)
    answerTheSystem();
#endif
    if (auto opened = platformDecoder().value()->open(fileSource("plain.mp4")); !opened) GTEST_SKIP() << opened.error();
    audio::newState();
    audio::setOffline(true);
    luaui::clearErrors();
    {
        imlui::testing::HeadlessFrame h{imlui::testing::HeadlessFrame::Options{
            .width = 300, .height = 300, .builtins = true, .textureBackend = true, .keepTextures = true}};
        h.resources().mount("app:/", std::make_shared<DirectoryMount>(videoData));
        const auto until = [&](const std::string& condition) {
            for (int i = 0; i < 5000; ++i) {
                if (h.run("assert(" + condition + ")").empty()) return true;
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                (void)audio::renderOffline(800);
                runPosted();
                h.renderFrame("root");
            }
            return false;
        };
        EXPECT_EQ(h.run("v = Video { 'plain.mp4', playing = true, loop = true, "
                        "onError = function(_, m) problem = m end }; root = Column { v }"),
                  "");
        EXPECT_TRUE(until("v.position > 0.2"));
        EXPECT_EQ(h.run("first = v.decoding; v.decoder = 'software'"), "");
        EXPECT_TRUE(until("v.decoding == 'software' and v.position > 0.2"));
        EXPECT_EQ(h.run("v.decoder = 'auto'"), "");
        EXPECT_TRUE(until("v.decoding == first"));
        EXPECT_EQ(h.run("at = v.position"), "");
        EXPECT_TRUE(until("v.position ~= at"));
        EXPECT_EQ(h.run("assert(v.playing and not problem, problem)"), "");
    }
    EXPECT_TRUE(luaui::errors().empty());
    shutdownPlayers();
    EXPECT_EQ(closingThreadCount(), 0U);
    audio::setOffline(false);
    runPosted();
    clearFrameRequests();
}

// The whole way: a script's Video, this platform's decoder, the pixels on screen.
TEST_P(DecoderTest, AVideoPlays) {
    if (!open(fileSource("plain.mp4"))) GTEST_SKIP() << why;
    setDecoderFactory([](bool) { return another(); });
    audio::newState();
    audio::setOffline(true);
    luaui::clearErrors();
    imlui::testing::RasterImage shot;
    std::string compared;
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
            return int{
                shot.rgba[(static_cast<std::size_t>(y + origin.y) * 300 + static_cast<std::size_t>(x + origin.x)) * 4]};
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
        // Drawn as wide as its pixels say, gray to the right edge and no further.
        EXPECT_EQ(h.run("v = Video { 'wide.mp4' }; root = Column { v }"), "");
        EXPECT_TRUE(until("v.videoWidth == 160 and v.videoHeight == 90"));
        framesUntil([&] { return red(155, 45) > 100; });
        EXPECT_NEAR(red(155, 45), 128, 6);
        EXPECT_LT(red(165, 45), 100);
        // A picture taken of each, in an Image of the same size: the same, corner by corner.
        for (const std::string clip : {"plain.mp4", "turned.mp4", "wide.mp4", "hdr10.mp4", "deep.mp4"}) {
            SCOPED_TRACE(clip);
            EXPECT_EQ(h.run("got, problem, i = nil, nil, nil; v = Video { '" + clip +
                            "', width = 160, height = 160, "
                            "fillMode = 'stretch', onError = function(_, m) problem = m end }; root = Column { v }"),
                      "");
            EXPECT_TRUE(until("problem or v.videoWidth > 0"));
            framesUntil([&] { // the picture is there when it can be taken
                EXPECT_EQ(h.run("if not problem then v:capture():next(function(p) got = p end, function() end) end"),
                          "");
                return holds("got or problem");
            });
            if (holds("problem")) continue; // this system has no decoder for it
            h.renderFrame("root");
            const imlui::testing::RasterImage drawn = shot;
            EXPECT_TRUE(holds("got.width == v.videoWidth and got.height == v.videoHeight"));
            EXPECT_EQ(h.run("i = Image { got.source, width = 160, height = 160, fillMode = 'stretch' }; "
                            "root = Column { i }"),
                      "");
            EXPECT_TRUE(until("i.status == 'ready'"));
            h.renderFrame("root");
            for (const int y : {10, 40, 60, 100, 120, 150})
                for (const int x : {10, 40, 60, 100, 120, 150})
                    for (std::size_t c = 0; c < 3; ++c) {
                        const auto at = static_cast<std::size_t>((y + 8) * 300 + x + 8) * 4 + c;
                        EXPECT_NEAR(shot.rgba[at], drawn.rgba[at], 3) << x << ", " << y << ", channel " << c;
                    }
            compared += clip + " ";
        }
        std::println("compared: {}", compared);
        EXPECT_TRUE(compared.starts_with("plain.mp4 turned.mp4 wide.mp4 "));
    }
    EXPECT_TRUE(luaui::errors().empty());
    shutdownPlayers();
    EXPECT_EQ(closingThreadCount(), 0U);
    audio::setOffline(false);
    setDecoderFactory({});
    runPosted();
    clearFrameRequests();
}
