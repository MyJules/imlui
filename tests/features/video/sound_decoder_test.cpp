// Tests for the video feature's own decoder of sound (imlui.features.video.sound_decoder): what it opens behind a
// platform's that refuses a file, times, seeks, the messages, a cancel; and a Video that plays an Ogg, with this
// platform's decoder and without any. Offline sound.
#include <gtest/gtest.h>

import std;

import imlui.features.audio.mixer;
import imlui.features.audio.service;
import imlui.features.video.decode_threads;
import imlui.features.video.decoder;
import imlui.features.video.decoder_maker;
import imlui.features.video.platform;
import imlui.features.video.player;
import imlui.features.video.sound_decoder;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.testing.headless_frame;

using namespace imlui;
using namespace imlui::video;

namespace {

const std::filesystem::path videoData{IMLUI_VIDEO_TEST_DATA};
constexpr const char* refusal = "the platform can't read it";

/// A platform's decoder that opens nothing.
class Refusing final : public Decoder {
public:
    std::expected<MediaInfo, std::string> open(const MediaSource&) override {
        return std::unexpected{std::string{refusal}};
    }
    std::expected<MediaItem, std::string> next() override { return std::unexpected{std::string{"not opened"}}; }
    bool seek(double) override { return false; }
    bool chooseSound(std::size_t) override { return false; }
    double loadedUntil() override { return 0; }
    void dropPictures() override {}
    void cancel() override {}
};

std::unique_ptr<Decoder> behindARefusal() { return withOwnSound(std::make_unique<Refusing>()); }

MediaSource fileSource(const std::string& name) {
    return {.kind = MediaSource::Kind::File, .name = name, .path = videoData / name};
}

std::string errorOf(const MediaSource& source) {
    const auto opened = behindARefusal()->open(source);
    return opened ? std::string{} : opened.error();
}

/// The sound until the end: where it starts, each chunk checked to go on from the one before, and how long it is.
struct Heard {
    double from = -1;
    double seconds = 0;
    float peak = 0;
};

Heard readAll(Decoder& decoder) {
    Heard h;
    for (int i = 0; i < 10000; ++i) {
        const auto item = decoder.next();
        if (!item) {
            ADD_FAILURE() << item.error();
            return h;
        }
        if (std::holds_alternative<MediaEnd>(*item)) return h;
        const auto& chunk = std::get<SoundChunk>(*item);
        if (h.from < 0) h.from = chunk.time;
        EXPECT_NEAR(chunk.time, h.from + h.seconds, 1e-9);
        h.seconds += static_cast<double>(chunk.samples.size()) / audio::mixChannels / audio::mixRate;
        for (const float s : chunk.samples) h.peak = std::max(h.peak, std::abs(s));
    }
    ADD_FAILURE() << "no end";
    return h;
}

} // namespace

TEST(VideoSoundDecoder, OpensTheSoundAPlatformRefuses) {
    const auto decoder = behindARefusal();
    const auto info = decoder->open(fileSource("tone.ogg"));
    ASSERT_TRUE(info) << info.error();
    EXPECT_TRUE(info->hasAudio && !info->hasVideo);
    EXPECT_NEAR(info->duration, 1, 0.01);
    Heard h = readAll(*decoder);
    EXPECT_EQ(h.from, 0);
    EXPECT_NEAR(h.seconds, info->duration, 0.001);
    EXPECT_GT(h.peak, 0.05F);
    EXPECT_LT(h.peak, 0.3F);

    ASSERT_TRUE(decoder->seek(0.75));
    h = readAll(*decoder);
    EXPECT_LE(h.from, 0.75);
    EXPECT_NEAR(h.from, 0.75, 0.01);
    EXPECT_NEAR(h.from + h.seconds, info->duration, 0.001);
    // After the end, back to the start: a loop.
    ASSERT_TRUE(decoder->seek(0));
    h = readAll(*decoder);
    EXPECT_EQ(h.from, 0);
    EXPECT_NEAR(h.seconds, info->duration, 0.001);
}

TEST(VideoSoundDecoder, ReadsBytes) {
    std::ifstream in{videoData / "tone.ogg", std::ios::binary};
    const std::vector<char> chars{std::istreambuf_iterator<char>{in}, {}};
    const auto decoder = behindARefusal();
    const auto info = decoder->open(
        {.kind = MediaSource::Kind::Memory, .name = "app:/tone.ogg", .bytes = std::as_bytes(std::span{chars})});
    ASSERT_TRUE(info) << info.error();
    EXPECT_NEAR(readAll(*decoder).seconds, 1, 0.01);
}

TEST(VideoSoundDecoder, SaysWhyItCantOpen) {
    // No sound that it knows: the platform's word alone.
    EXPECT_EQ(errorOf(fileSource("plain.mp4")), refusal);
    EXPECT_EQ(errorOf(fileSource("nothing.ogg")), refusal);
    EXPECT_EQ(errorOf({.kind = MediaSource::Kind::Url, .name = "https://example.org/a.ogg"}), refusal);
    // A sound that nothing here decodes.
    EXPECT_EQ(errorOf(fileSource("tone.opus")),
              std::string{refusal} + "; an Ogg Opus file: imlui has no decoder for Opus");
    const auto none = withOwnSound(std::unexpected{std::string{"no video here"}});
    const auto opened = none->open(fileSource("plain.mp4"));
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.error(), "no video here");
}

TEST(VideoSoundDecoder, StopsWhenItIsCancelled) {
    auto decoder = behindARefusal();
    decoder->cancel();
    EXPECT_FALSE(decoder->open(fileSource("tone.ogg")));

    decoder = behindARefusal();
    ASSERT_TRUE(decoder->open(fileSource("tone.ogg")));
    ASSERT_TRUE(decoder->next());
    decoder->cancel();
    EXPECT_FALSE(decoder->next());
    EXPECT_FALSE(decoder->seek(0));
}

// The whole way, with this platform's decoder (which may play it itself), then where there is none.
TEST(VideoSoundDecoder, AVideoPlaysAnOgg) {
    audio::newState();
    audio::setOffline(true);
    luaui::clearErrors();
    for (const bool platform : {true, false}) {
        SCOPED_TRACE(platform);
        setDecoderFactory(platform ? DecoderFactory{} : DecoderFactory{[](bool) { return std::make_unique<Refusing>(); }});
        imlui::testing::HeadlessFrame h{imlui::testing::HeadlessFrame::Options{.builtins = true}};
        float peak = 0;
        const auto until = [&](const std::string& condition) {
            const auto holds = [&] { return h.run("assert(" + condition + ")").empty(); };
            for (int i = 0; i < 3000 && !holds(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                peak = std::max(peak, std::ranges::max(audio::renderOffline(800)));
                runPosted();
                h.renderFrame("root");
            }
            return holds();
        };
        EXPECT_EQ(h.run(std::format("ended = 0; v = Video {{ [[{}]], onEnded = function() ended = ended + 1 end }}; "
                                    "root = Column {{ v }}",
                                    (videoData / "tone.ogg").generic_string())),
                  "");
        EXPECT_TRUE(until("v.status == 'ready'"));
        EXPECT_EQ(h.run("assert(v.videoWidth == 0 and math.abs(v.duration - 1) < 0.05); v:play()"), "");
        EXPECT_TRUE(until("v.position > 0.3"));
        EXPECT_GT(peak, 0.05F);
        EXPECT_EQ(h.run("v.position = 0.8"), "");
        EXPECT_TRUE(until("ended == 1 and not v.playing"));
        EXPECT_EQ(h.run("v.loop = true; v:play()"), "");
        EXPECT_TRUE(until("v.position > 0.7"));
        EXPECT_TRUE(until("v.position < 0.3"));
        EXPECT_EQ(h.run("assert(ended == 1); v:stop()"), "");
    }
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    luaui::clearErrors();
    shutdownPlayers();
    setDecoderFactory({});
    audio::setOffline(false);
    runPosted();
    clearFrameRequests();
}
