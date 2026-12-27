// Tests for the video decoder of Windows on the GPU (imlui.features.video.platform): the same pictures and sound as in
// software, and software instead, by itself, wherever the GPU can't: none there, one that isn't one, a video it has no
// decoder for, one lost while a video plays. What needs a GPU that decodes H.264 is skipped without one, saying so; the
// rest runs everywhere. decoder_test.cpp has what both ways share.
#include <gtest/gtest.h>

import std;

import imlui.features.audio.mixer;
import imlui.features.audio.service;
import imlui.features.video.convert;
import imlui.features.video.decode_threads;
import imlui.features.video.decoder;
import imlui.features.video.decoder_maker;
import imlui.features.video.frame;
import imlui.features.video.platform;
import imlui.features.video.player;
import imlui.lua.errors;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.test.gpu_device;
import imlui.test.scoped_env;
import imlui.testing.headless_frame;

using namespace imlui;
using namespace imlui::video;

namespace {

const std::filesystem::path clips{IMLUI_VIDEO_TEST_DATA};

MediaSource clip(const std::string& name) {
    return {.kind = MediaSource::Kind::File, .name = name, .path = clips / name};
}

struct SeenPicture {
    double time = 0;
    int width = 0;
    int height = 0;
    int bits = 0;
    ColorSpec color{};
    Rotation rotation = Rotation::None;
    std::vector<std::uint8_t> rgba{};
};

/// All a decoder gave, in one piece.
struct Played {
    std::vector<SeenPicture> pictures{};
    double soundFrom = -1;
    std::vector<float> sound{};
    bool ended = false;
    std::string error{};
};

/// Adds up to `most` items to `played`.
void play(Decoder& decoder, Played& played, int most = 100000) {
    for (int i = 0; i < most && !played.ended; ++i) {
        const auto item = decoder.next();
        if (!item) {
            played.error = item.error();
            return;
        }
        if (const auto* frame = std::get_if<Frame>(&*item)) {
            SeenPicture seen{.time = frame->time,
                             .width = frame->width,
                             .height = frame->height,
                             .bits = frame->bits,
                             .color = frame->color,
                             .rotation = frame->rotation,
                             .rgba = std::vector<std::uint8_t>(rgbaBytes(frame->width, frame->height))};
            EXPECT_TRUE(convertToRgba(*frame, seen.rgba));
            played.pictures.push_back(std::move(seen));
        } else if (const auto* sound = std::get_if<SoundChunk>(&*item)) {
            if (played.soundFrom < 0) played.soundFrom = sound->time;
            played.sound.append_range(sound->samples);
        } else {
            played.ended = true;
        }
    }
}

int farthestApart(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    if (a == b) return 0; // nearly always, and much faster in a debug build
    int most = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
        most = std::max(most, std::abs(a[i] - b[i]));
    return most;
}

/// Decoding is exact by its standards, so the two give the same but for what a GPU does its own way.
constexpr int tolerance = 2;

void expectSamePictures(const std::vector<SeenPicture>& got, const std::vector<SeenPicture>& wanted) {
    ASSERT_EQ(got.size(), wanted.size());
    for (std::size_t i = 0; i < got.size(); ++i) {
        SCOPED_TRACE(i);
        EXPECT_NEAR(got[i].time, wanted[i].time, 1e-6);
        EXPECT_EQ(got[i].width, wanted[i].width);
        EXPECT_EQ(got[i].height, wanted[i].height);
        EXPECT_EQ(got[i].bits, wanted[i].bits);
        EXPECT_EQ(got[i].rotation, wanted[i].rotation);
        EXPECT_TRUE(got[i].color == wanted[i].color);
        ASSERT_EQ(got[i].rgba.size(), wanted[i].rgba.size());
        EXPECT_LE(farthestApart(got[i].rgba, wanted[i].rgba), tolerance);
    }
}

void expectSame(const Played& got, const Played& wanted) {
    EXPECT_TRUE(got.ended) << got.error;
    expectSamePictures(got.pictures, wanted.pictures);
    EXPECT_NEAR(got.soundFrom, wanted.soundFrom, 1e-6);
    // A decoder of sound entered on the way gives its first packet a little differently.
    ASSERT_NEAR(static_cast<double>(got.sound.size()), static_cast<double>(wanted.sound.size()), 8);
}

struct Opened {
    std::unique_ptr<Decoder> decoder;
    MediaInfo info;
};

/// Nothing when this Windows has no decoder for it.
std::optional<Opened> openClip(const std::string& name, DecoderOptions options) {
    auto made = platformDecoder(std::move(options));
    if (!made) return std::nullopt;
    auto info = (*made)->open(clip(name));
    if (!info) return std::nullopt;
    return Opened{.decoder = std::move(*made), .info = std::move(*info)};
}

Played inSoftware(const std::string& name) {
    Played all;
    if (const auto opened = openClip(name, {.gpu = false})) {
        play(*opened->decoder, all);
        EXPECT_EQ(opened->decoder->decoding(), Decoding::Software) << name;
    }
    return all;
}

/// Empty when the GPU of this PC decodes H.264, as nearly all do; else what to skip with.
std::string noGpuHere() {
    static const std::string why = [] {
        const auto opened = openClip("moving.mp4", {});
        if (!opened) return std::string{"this Windows plays no H.264"};
        Played first;
        play(*opened->decoder, first, 3);
        return opened->decoder->decoding() == Decoding::Gpu ? std::string{}
                                                            : std::string{"no GPU here decodes H.264: nothing to test"};
    }();
    return why;
}

const std::string moving = "moving.mp4"; // 60 pictures in 2 s, a key frame every 15, B-frames, a sound

} // namespace

TEST(GpuDecoder, GivesWhatSoftwareGives) {
    std::string onGpu;
    std::string notOnGpu;
    for (const char* const name :
         {"moving.mp4", "moving-vp9.mp4", "moving-av1.mp4", "moving-hdr.mp4", "moving-hevc.mp4", "plain.mp4",
          "bframes.mp4", "cut.mp4", "turned.mp4", "wide.mp4", "vp9.mp4", "tracks.mp4", "hdr10.mp4", "hdr10-av1.mp4",
          "hlg.mp4", "hlg-av1.mp4", "deep.mp4"}) {
        SCOPED_TRACE(name);
        const auto software = openClip(name, {.gpu = false});
        const auto gpu = openClip(name, {});
        ASSERT_EQ(software.has_value(), gpu.has_value());
        if (!software) continue; // Windows has no decoder for it
        EXPECT_EQ(gpu->info.width, software->info.width);
        EXPECT_EQ(gpu->info.height, software->info.height);
        EXPECT_EQ(gpu->info.rotation, software->info.rotation);
        EXPECT_EQ(gpu->info.duration, software->info.duration);
        EXPECT_EQ(gpu->info.frameInterval, software->info.frameInterval);
        EXPECT_EQ(gpu->info.soundTrack, software->info.soundTrack);
        Played wanted;
        play(*software->decoder, wanted);
        ASSERT_TRUE(wanted.ended) << wanted.error;
        Played got;
        play(*gpu->decoder, got);
        expectSame(got, wanted);
        EXPECT_EQ(got.sound, wanted.sound);
        (gpu->decoder->decoding() == Decoding::Gpu ? onGpu : notOnGpu) += std::string{name} + " ";
        // And from a place in the middle.
        ASSERT_TRUE(software->decoder->seek(software->info.duration / 2));
        ASSERT_TRUE(gpu->decoder->seek(gpu->info.duration / 2));
        wanted = {};
        got = {};
        play(*software->decoder, wanted);
        play(*gpu->decoder, got);
        expectSame(got, wanted);
    }
    std::println("on the GPU: {}\nin software after all: {}", onGpu, notOnGpu);
    if (const std::string why = noGpuHere(); !why.empty()) GTEST_SKIP() << why;
    EXPECT_TRUE(onGpu.contains(moving));
}

TEST(GpuDecoder, SaysWhatDecodes) {
    if (const std::string why = noGpuHere(); !why.empty()) GTEST_SKIP() << why;
    const auto opened = openClip(moving, {});
    ASSERT_TRUE(opened);
    Played some;
    play(*opened->decoder, some, 5);
    EXPECT_EQ(opened->decoder->decoding(), Decoding::Gpu);
    ASSERT_TRUE(opened->decoder->seek(1));
    play(*opened->decoder, some, 5);
    EXPECT_EQ(opened->decoder->decoding(), Decoding::Gpu);
    opened->decoder->dropPictures();
    EXPECT_EQ(opened->decoder->decoding(), Decoding::Unknown);
}

// No GPU, Windows' own driver in its place, a device that isn't made for video: from the first picture on in software.
TEST(GpuDecoder, WithoutAGpuItIsSoftware) {
    const Played wanted = inSoftware(moving);
    if (!wanted.ended) GTEST_SKIP() << "this Windows plays no H.264";
    const std::array<std::pair<const char*, std::function<void*()>>, 2> devices{
        {{"none", [] { return nullptr; }}, {"the basic driver", &test::basicDriverDevice}}};
    for (const auto& [what, device] : devices) {
        SCOPED_TRACE(what);
        const auto opened = openClip(moving, {.gpuDevice = device});
        ASSERT_TRUE(opened);
        Played got;
        play(*opened->decoder, got);
        expectSame(got, wanted);
        EXPECT_EQ(opened->decoder->decoding(), Decoding::Software);
    }
    // Whether such a device decodes is the driver's matter; that the video plays isn't.
    const auto opened = openClip(moving, {.gpuDevice = &test::plainDevice});
    ASSERT_TRUE(opened);
    Played got;
    play(*opened->decoder, got);
    expectSame(got, wanted);
    std::println("a device not made for video: {}", opened->decoder->decoding() == Decoding::Gpu ? "GPU" : "software");
}

// Lost after any item: what comes is what would have come, nothing twice and nothing missing.
TEST(GpuDecoder, ALostGpuIsntNoticed) {
    const Played wanted = inSoftware(moving);
    if (!wanted.ended) GTEST_SKIP() << "this Windows plays no H.264";
    if (!test::LosableDevice{}.made()) GTEST_SKIP() << "no device here that can be lost";
    for (const int after : {0, 1, 2, 7, 40, 90, 150}) {
        SCOPED_TRACE(after);
        test::LosableDevice gpu;
        ASSERT_TRUE(gpu.made());
        const auto opened = openClip(moving, {.gpuDevice = [&] { return gpu.device(); }});
        ASSERT_TRUE(opened);
        Played got;
        play(*opened->decoder, got, after);
        if (after > 1 && opened->decoder->decoding() != Decoding::Gpu)
            GTEST_SKIP() << "the device that can be lost doesn't decode here";
        ASSERT_FALSE(got.ended);
        gpu.lose();
        play(*opened->decoder, got);
        expectSame(got, wanted);
        EXPECT_EQ(opened->decoder->decoding(), Decoding::Software);
        // From then on as any.
        ASSERT_TRUE(opened->decoder->seek(0));
        got = {};
        play(*opened->decoder, got);
        expectSame(got, wanted);
    }
}

TEST(GpuDecoder, LostAfterASeekItGoesOnThere) {
    const auto software = openClip("tracks.mp4", {.gpu = false});
    if (!software) GTEST_SKIP() << "this Windows plays no H.264";
    ASSERT_TRUE(software->decoder->chooseSound(0));
    ASSERT_TRUE(software->decoder->seek(1.8));
    Played wanted;
    play(*software->decoder, wanted);
    if (!test::LosableDevice{}.made()) GTEST_SKIP() << "no device here that can be lost";
    for (const int after : {0, 1, 12}) {
        SCOPED_TRACE(after);
        test::LosableDevice gpu;
        ASSERT_TRUE(gpu.made());
        const auto opened = openClip("tracks.mp4", {.gpuDevice = [&] { return gpu.device(); }});
        ASSERT_TRUE(opened);
        Played got;
        play(*opened->decoder, got, 20);
        ASSERT_TRUE(opened->decoder->chooseSound(0)) << "not the file's default";
        ASSERT_TRUE(opened->decoder->seek(1.8));
        got = {};
        play(*opened->decoder, got, after);
        gpu.lose();
        play(*opened->decoder, got);
        EXPECT_TRUE(got.ended) << got.error;
        expectSamePictures(got.pictures, wanted.pictures);
        // Entered at another packet, the sound may begin a little earlier, not before the first picture.
        EXPECT_LE(got.soundFrom, wanted.soundFrom + 1e-6);
        EXPECT_GE(got.soundFrom, wanted.pictures.front().time - 1e-6);
        const auto endOf = [](const Played& p) {
            return p.soundFrom + static_cast<double>(p.sound.size()) / audio::mixChannels / audio::mixRate;
        };
        EXPECT_NEAR(endOf(got), endOf(wanted), 1e-3);
        // The same sound: the other is four times as loud.
        EXPECT_NEAR(std::ranges::max(got.sound), std::ranges::max(wanted.sound), 0.02F);
    }
}

// A frame is good for as long as it is held, whatever becomes of its decoder and the GPU; then all of it goes.
TEST(GpuDecoder, FramesOutliveIt) {
    if (!test::LosableDevice{}.made()) GTEST_SKIP() << "no device here that can be lost";
    const Played wanted = inSoftware(moving);
    test::LosableDevice gpu;
    const unsigned long before = gpu.otherReferences();
    std::vector<Frame> held;
    {
        const auto opened = openClip(moving, {.gpuDevice = [&] { return gpu.device(); }});
        if (!opened) GTEST_SKIP() << "this Windows plays no H.264";
        while (held.size() < 6) {
            auto item = opened->decoder->next();
            ASSERT_TRUE(item);
            if (auto* frame = std::get_if<Frame>(&*item)) held.push_back(std::move(*frame));
        }
        if (opened->decoder->decoding() != Decoding::Gpu) GTEST_SKIP() << "it doesn't decode here";
    }
    std::thread{[&] {
        for (const auto& [frame, picture] : std::views::zip(held, wanted.pictures)) {
            std::vector<std::uint8_t> rgba(rgbaBytes(frame.width, frame.height));
            EXPECT_TRUE(convertToRgba(frame, rgba));
            EXPECT_LE(farthestApart(rgba, picture.rgba), tolerance) << frame.time;
        }
        held.clear();
    }}.join();
    // Media Foundation lets go of some on threads of its own.
    for (int i = 0; i < 2000 && gpu.otherReferences() > before; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    EXPECT_EQ(gpu.otherReferences(), before);
}

// cancel() at any step of an open or a fallback: no other step is taken. How long the one under way takes is up to
// Windows and to how busy the PC is, so no time is measured.
TEST(GpuDecoder, CancelledItTakesNoOtherStep) {
    if (inSoftware(moving).pictures.empty()) GTEST_SKIP() << "this Windows plays no H.264";
    int steps = 0;
    int cancelAt = 0; // 0: never
    std::unique_ptr<Decoder> decoder;
    const auto step = [&] {
        if (++steps == cancelAt) decoder->cancel();
    };
    const auto make = [&](DecoderOptions options) {
        options.step = step;
        steps = 0;
        decoder = platformDecoder(std::move(options)).value();
    };

    make({.gpu = false});
    ASSERT_TRUE(decoder->open(clip(moving)));
    const int toOpen = steps;
    EXPECT_GE(toOpen, 6) << "the source, the reader, its two decoders, the first of each";
    for (cancelAt = 1; cancelAt <= toOpen; ++cancelAt) {
        SCOPED_TRACE(cancelAt);
        make({.gpu = false});
        EXPECT_FALSE(decoder->open(clip(moving)).has_value());
        EXPECT_EQ(steps, cancelAt);
    }

    if (!test::LosableDevice{}.made()) GTEST_SKIP() << "no device here that can be lost";
    int toFallBack = 1;
    for (int at = 0; at <= toFallBack; ++at) { // the first round counts
        SCOPED_TRACE(at);
        decoder.reset(); // it holds the device that was lost
        test::LosableDevice gpu;
        ASSERT_TRUE(gpu.made());
        cancelAt = 0;
        make({.gpuDevice = [&] { return gpu.device(); }});
        ASSERT_TRUE(decoder->open(clip(moving)));
        Played some;
        play(*decoder, some, 2);
        if (decoder->decoding() != Decoding::Gpu) GTEST_SKIP() << "the device that can be lost doesn't decode here";
        gpu.lose();
        steps = 0;
        cancelAt = at;
        while (decoder->next() && decoder->decoding() != Decoding::Software) {}
        if (at == 0) {
            ASSERT_EQ(decoder->decoding(), Decoding::Software);
            toFallBack = steps;
            EXPECT_GE(toFallBack, 6);
            continue;
        }
        EXPECT_EQ(steps, at);
        EXPECT_FALSE(decoder->next().has_value());
        EXPECT_EQ(steps, at);
    }
}

// From another thread, at any moment of a fallback: the call under way returns, and every later one says so.
TEST(GpuDecoder, CancelledWhileItFallsBack) {
    if (!test::LosableDevice{}.made()) GTEST_SKIP() << "no device here that can be lost";
    if (inSoftware(moving).pictures.empty()) GTEST_SKIP() << "this Windows plays no H.264";
    for (int round = 0; round < 12; ++round) {
        test::LosableDevice gpu;
        ASSERT_TRUE(gpu.made());
        const auto opened = openClip(moving, {.gpuDevice = [&] { return gpu.device(); }});
        ASSERT_TRUE(opened);
        Played some;
        play(*opened->decoder, some, 10);
        gpu.lose();
        std::atomic<bool> reading = false;
        std::atomic<bool> cancelled = false;
        int givenAfter = 0;
        std::thread reader{[&] {
            reading = true;
            for (bool after = false; opened->decoder->next(); after = cancelled) { // the end comes again and again
                if (after) ++givenAfter;
                std::this_thread::yield();
            }
        }};
        while (!reading)
            std::this_thread::yield();
        std::this_thread::sleep_for(std::chrono::microseconds{round * 1000});
        opened->decoder->cancel();
        cancelled = true;
        reader.join(); // a call that doesn't return hangs here
        EXPECT_EQ(givenAfter, 0);
        EXPECT_FALSE(opened->decoder->next().has_value());
        EXPECT_FALSE(opened->decoder->seek(0));
    }
}

namespace {

/// A script's Video of the clips, the sound offline.
class GpuVideoTest : public ::testing::Test {
protected:
    GpuVideoTest() {
        audio::newState();
        audio::setOffline(true);
        luaui::clearErrors();
        m_frame.emplace(imlui::testing::HeadlessFrame::Options{
            .width = 400, .height = 300, .builtins = true, .textureBackend = true, .keepTextures = true});
        m_frame->resources().mount("app:/", std::make_shared<DirectoryMount>(clips));
    }
    ~GpuVideoTest() override {
        m_frame.reset();
        EXPECT_TRUE(luaui::errors().empty());
        shutdownPlayers();
        setDecoderFactory({});
        audio::setOffline(false);
        runPosted();
        clearFrameRequests();
    }
    void play(const std::string& name) {
        ASSERT_EQ(m_frame->run(std::format(
                      "ended = 0; ways = {{}}; v = Video {{ '{}', playing = true, onError = function(_, m) problem = m "
                      "end, onEnded = function() ended = ended + 1 end, onDecodingChanged = function(_, d) "
                      "ways[#ways + 1] = d end }}; root = Column {{ v }}", name)),
                  "");
    }
    [[nodiscard]] bool holds(const std::string& condition) {
        return m_frame->run("assert(" + condition + ")").empty();
    }
    [[nodiscard]] bool until(const std::string& condition) {
        for (int i = 0; i < 5000 && !holds(condition); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
            (void)audio::renderOffline(480);
            runPosted();
            m_frame->renderFrame("root");
        }
        return holds(condition);
    }

    std::optional<imlui::testing::HeadlessFrame> m_frame;
};

} // namespace

// The whole way: a Video whose GPU goes plays to its end, without an error, and says what decodes it.
TEST_F(GpuVideoTest, GoesOnWithoutItsGpu) {
    test::LosableDevice gpu;
    if (!gpu.made()) GTEST_SKIP() << "no device here that can be lost";
    if (inSoftware(moving).pictures.empty()) GTEST_SKIP() << "this Windows plays no H.264";
    setDecoderFactory([&gpu](bool) { return platformDecoder({.gpuDevice = [&gpu] { return gpu.device(); }}).value(); });
    play(moving);
    EXPECT_TRUE(until("v.position > 0.5"));
    const bool onGpu = holds("v.decoding == 'gpu'"); // where such a device decodes
    gpu.lose();
    EXPECT_TRUE(until("ended == 1"));
    EXPECT_TRUE(holds("problem == nil and v.status == 'ready' and v.position > 1.9"));
    EXPECT_TRUE(holds("v.decoding == 'software'"));
    if (onGpu) EXPECT_TRUE(holds("table.concat(ways, ' ') == 'gpu software'"));
}

TEST_F(GpuVideoTest, SaysThatTheGpuDecodesIt) {
    if (const std::string why = noGpuHere(); !why.empty()) GTEST_SKIP() << why;
    play(moving);
    EXPECT_TRUE(until("ended == 1"));
    EXPECT_TRUE(holds("table.concat(ways, ' ') == 'gpu'"));
}

TEST_F(GpuVideoTest, LeavesTheGpuWhenItIsToldTo) {
    if (const std::string why = noGpuHere(); !why.empty()) GTEST_SKIP() << why;
    play(moving);
    ASSERT_TRUE(until("v.decoding == 'gpu' and v.position > 0.3"));
    ASSERT_EQ(m_frame->run("v.decoder = 'software'"), "");
    EXPECT_TRUE(until("v.decoding == 'software'"));
    EXPECT_TRUE(holds("v.playing and v.position > 0.3"));
    EXPECT_TRUE(until("ended == 1"));
    EXPECT_TRUE(holds("table.concat(ways, ' ') == 'gpu software'"));
    // Opened with it, the GPU never comes.
    ASSERT_EQ(m_frame->run("ways = {}; v.source = ''"), "");
    m_frame->renderFrame("root");
    ASSERT_EQ(m_frame->run(std::format("v.source = '{}'; v.playing = true", moving)), "");
    EXPECT_TRUE(until("ended == 2"));
    EXPECT_TRUE(holds("table.concat(ways, ' ') == 'unknown software'"));
}

TEST_F(GpuVideoTest, KeptFromTheGpuItSaysSoftware) {
    if (inSoftware(moving).pictures.empty()) GTEST_SKIP() << "this Windows plays no H.264";
    const test::ScopedEnv asked{"IMLUI_VIDEO_DECODING", "software"};
    play(moving);
    EXPECT_TRUE(until("ended == 1"));
    EXPECT_TRUE(holds("table.concat(ways, ' ') == 'software'"));
}
