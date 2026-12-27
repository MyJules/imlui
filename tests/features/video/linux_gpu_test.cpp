// Tests for decoding on the GPU on Linux (platform/linux.cpp): the same pictures, times and sound as in software,
// whatever fails on the way. Most run without a GPU: a made-up device, and a codec that decodes in software where
// FFmpeg thinks it does so there; its pictures come back as NV12, as a GPU's do. RealGpu runs on what this machine has:
//   IMLUI_TEST_GPU=vaapi (or cuda)   it must be decoded by that, else what is found is printed
//   IMLUI_TEST_GPU_NODE=<node>       the device to open for VA-API, whatever the decoder asks for
//   IMLUI_TEST_GPU_CLIPS=<folder>    videos to play too, short ones: every picture is held
// Skipped without FFmpeg.
#include <gtest/gtest.h>

#include <errno.h>
#include <stdlib.h>

import std;

import imlui.features.audio.mixer;
import imlui.features.video.convert;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.linux_gpu;
import imlui.features.video.planes;
import imlui.features.video.platform;
import imlui.features.video.queue;
import imlui.runtime.main_thread;
import imlui.test.linux_ffmpeg;

using namespace imlui;
using namespace imlui::video;
using imlui::test::deviceType;
using imlui::test::ffmpeg;

namespace {

struct Shown {
    double time = 0;
    int width = 0;
    int height = 0;
    Rotation rotation = Rotation::None;
    ColorSpec color{};
    std::vector<std::uint8_t> rgba{};
};

struct Played {
    std::vector<Shown> pictures{};
    double soundFrom = -1;
    std::vector<float> sound{};
    bool ended = false;
    bool inOrder = true;
    std::string error{};
};

Played play(Decoder& decoder, int most = 100000) {
    Played p;
    double last = -1;
    for (int i = 0; i < most && !p.ended; ++i) {
        const auto item = decoder.next();
        if (!item) {
            p.error = item.error();
            break;
        }
        double time = last;
        if (const auto* frame = std::get_if<Frame>(&*item)) {
            time = frame->time;
            Shown s{.time = time,
                    .width = frame->width,
                    .height = frame->height,
                    .rotation = frame->rotation,
                    .color = frame->color,
                    .rgba = std::vector<std::uint8_t>(rgbaBytes(frame->width, frame->height))};
            EXPECT_TRUE(convertToRgba(*frame, s.rgba));
            p.pictures.push_back(std::move(s));
        } else if (const auto* sound = std::get_if<SoundChunk>(&*item)) {
            time = sound->time;
            if (p.soundFrom < 0) p.soundFrom = time;
            p.sound.insert(p.sound.end(), sound->samples.begin(), sound->samples.end());
        } else {
            p.ended = true;
        }
        if (time < last) p.inOrder = false;
        last = time;
    }
    return p;
}

void expectTheSame(const Played& got, const Played& wanted, int tolerance = 0) {
    EXPECT_EQ(got.error, wanted.error);
    EXPECT_EQ(got.ended, wanted.ended);
    EXPECT_EQ(got.inOrder, wanted.inOrder);
    EXPECT_EQ(got.soundFrom, wanted.soundFrom);
    EXPECT_TRUE(got.sound == wanted.sound);
    ASSERT_EQ(got.pictures.size(), wanted.pictures.size());
    int furthest = 0;
    for (std::size_t i = 0; i < got.pictures.size(); ++i) {
        SCOPED_TRACE(i);
        const Shown& a = got.pictures[i];
        const Shown& b = wanted.pictures[i];
        EXPECT_EQ(a.time, b.time);
        ASSERT_EQ(std::pair(a.width, a.height), std::pair(b.width, b.height));
        EXPECT_EQ(a.rotation, b.rotation);
        EXPECT_TRUE(a.color == b.color);
        for (std::size_t k = 0; k < a.rgba.size(); ++k)
            furthest = std::max(furthest, std::abs(a.rgba[k] - b.rgba[k]));
    }
    EXPECT_LE(furthest, tolerance);
}

/// What the made-up GPU does, and what was asked of it.
struct Made {
    std::string_view noDevice{}; ///< the type of device there is none of; "all"
    bool noCodec = false;        ///< the codec has no way to decode there
    bool refuses = false;        ///< the pictures come in another format than the GPU's
    int transferFails = -1;      ///< from this picture on
    int transferError = -EIO;
    const char* format = "nv12"; ///< of the pictures brought back
    int devices = 0;
    int transfers = 0;
};
Made made;

int makeDevice(void** device, int type, const char* /*name*/, void* /*options*/, int /*flags*/) {
    ++made.devices;
    if (made.noDevice == "all" || (!made.noDevice.empty() && type == deviceType(std::string{made.noDevice}.c_str())))
        return -EIO;
    constexpr std::size_t enough = 4096; // for the context FFmpeg reads there: of no type
    *device = ffmpeg<void*(std::size_t)>("av_buffer_allocz")(enough);
    return 0;
}

const HwConfig* waysOf(const void* /*codec*/, int index) {
    static std::array<HwConfig, 2> configs{};
    constexpr int yuv420p = 0;
    configs[0] = {.pixelFormat = made.refuses ? yuv420p + 1 : yuv420p, .methods = 1, .deviceType = deviceType("vaapi")};
    configs[1] = {.pixelFormat = configs[0].pixelFormat, .methods = 1, .deviceType = deviceType("cuda")};
    return !made.noCodec && index < std::ssize(configs) ? &configs[static_cast<std::size_t>(index)] : nullptr;
}

/// AVFrame's first fields, the same in every version.
struct FrameHead {
    std::uint8_t* data[8];
    int strides[8];
    void* allData;
    int width, height, samples, format;
};
static_assert(offsetof(FrameHead, format) == 116);

int bringBack(void* to, const void* from, int /*flags*/) {
    if (made.transferFails >= 0 && made.transfers++ >= made.transferFails) return made.transferError;
    auto* const out = static_cast<FrameHead*>(to);
    const auto* const in = static_cast<const FrameHead*>(from);
    out->width = in->width;
    out->height = in->height;
    out->format = ffmpeg<int(const char*)>("av_get_pix_fmt")(made.format);
    if (const int result = ffmpeg<int(void*, int)>("av_frame_get_buffer")(to, 0); result < 0) return result;
    if (made.format != std::string_view{"nv12"}) { // of one plane: any color
        std::fill_n(out->data[0], std::ptrdiff_t{out->strides[0]} * out->height, std::uint8_t{100});
        return 0;
    }
    for (int y = 0; y < in->height; ++y)
        std::copy_n(in->data[0] + std::ptrdiff_t{y} * in->strides[0], in->width,
                    out->data[0] + std::ptrdiff_t{y} * out->strides[0]);
    for (int y = 0; y < (in->height + 1) / 2; ++y)
        for (int x = 0; x < (in->width + 1) / 2; ++x)
            for (int c = 0; c < 2; ++c)
                out->data[1][y * out->strides[1] + x * 2 + c] = in->data[c + 1][y * in->strides[c + 1] + x];
    return 0;
}

std::vector<std::uint8_t> toRgba(const Frame& frame) {
    std::vector<std::uint8_t> rgba(rgbaBytes(frame.width, frame.height));
    EXPECT_TRUE(convertToRgba(frame, rgba));
    return rgba;
}

/// A clip's first picture on the way to a renderer with the shader.
struct OnItsWay {
    PixelLayout from{}; ///< the decoder's
    int bits = 0;
    bool padded = false; ///< its rows
    StoredFrame queued{};
    bool same = false; ///< as the decoder's own, converted
};
/// nullopt when this system has no decoder for it.
std::optional<OnItsWay> firstPicture(const MediaSource& source, bool gpu = true) {
    const auto decoder = platformDecoder({.gpu = gpu}).value();
    const auto info = decoder->open(source);
    if (!info) return std::nullopt;
    EXPECT_TRUE(info->planes);
    for (;;) {
        const auto item = decoder->next();
        if (!item && test::isWithoutSoftware(item.error())) return std::nullopt;
        if (!item || std::holds_alternative<MediaEnd>(*item)) {
            ADD_FAILURE() << (item ? "no picture" : item.error());
            return std::nullopt;
        }
        const auto* const frame = std::get_if<Frame>(&*item);
        if (!frame) continue;
        FrameQueue queue;
        queue.setTakesPlanes(true);
        EXPECT_EQ(queue.pushConverted(*frame, queue.generation(), info->planes), FrameQueue::Push::Queued);
        OnItsWay p{.from = frame->layout,
                   .bits = frame->bits,
                   .padded = frame->planes[0].stride > frame->width * (frame->bits > 8 ? 2 : 1),
                   .queued = std::get<StoredFrame>(queue.takeNext().value())};
        EXPECT_EQ(p.queued.rotation, frame->rotation);
        const bool planar = p.queued.layout != PixelLayout::Rgba;
        if (planar) EXPECT_TRUE(p.queued.color == frame->color);
        p.same = (planar ? toRgba(planesOf(p.queued)) : p.queued.pixels) == toRgba(*frame);
        runPosted();
        return p;
    }
}

class LinuxGpuTest : public ::testing::Test {
protected:
    void SetUp() override {
        const auto opened = platformDecoder({.gpu = false}).value()->open(source("plain.mp4"));
        if (!opened) GTEST_SKIP() << opened.error();
        made = {};
        gpuSeam() = {.createDevice = &makeDevice, .codecConfig = &waysOf, .transfer = &bringBack, .decided = told()};
    }
    void TearDown() override { gpuSeam() = {}; }

    static MediaSource source(const std::string& name) {
        return {
            .kind = MediaSource::Kind::File, .name = name, .path = std::filesystem::path{IMLUI_VIDEO_TEST_DATA} / name};
    }
    std::function<void(bool, std::string_view)> told() {
        return [this](bool gpu, std::string_view how) { said.emplace_back(gpu, how); };
    }

    /// The clip from its start, from a place in it, and from the start again, as a loop does.
    static std::vector<Played> whole(const std::string& name, bool gpu = true) {
        const auto decoder = platformDecoder({.gpu = gpu}).value();
        std::vector<Played> parts;
        if (const auto opened = decoder->open(source(name)); !opened) {
            parts.push_back({.error = opened.error()});
            return parts;
        }
        parts.push_back(play(*decoder));
        for (const double place : {0.45, 0.0}) {
            EXPECT_TRUE(decoder->seek(place));
            parts.push_back(play(*decoder));
        }
        return parts;
    }
    static std::vector<Played> inSoftware(const std::string& name) {
        const GpuSeam before = std::exchange(gpuSeam(), GpuSeam{});
        auto parts = whole(name, false);
        gpuSeam() = before;
        return parts;
    }
    static void expectParts(const std::vector<Played>& got, const std::vector<Played>& wanted, int tolerance = 0) {
        ASSERT_EQ(got.size(), wanted.size());
        for (std::size_t i = 0; i < got.size(); ++i) {
            SCOPED_TRACE(std::format("part {}", i));
            expectTheSame(got[i], wanted[i], tolerance);
        }
    }
    /// It plays as in software, and says once that this is what it is, for this reason.
    void expectSoftware(std::string_view why) {
        said.clear();
        expectParts(whole("bframes.mp4"), inSoftware("bframes.mp4"));
        ASSERT_EQ(said.size(), 1U);
        EXPECT_FALSE(said[0].first);
        EXPECT_TRUE(said[0].second.contains(why)) << said[0].second;
    }

    std::vector<std::pair<bool, std::string>> said;
};

TEST_F(LinuxGpuTest, GivesWhatSoftwareGives) {
    for (const char* const name : {"plain.mp4", "bframes.mp4", "cut.mp4", "wide.mp4", "turned.mp4", "tracks.mp4"}) {
        SCOPED_TRACE(name);
        said.clear();
        expectParts(whole(name), inSoftware(name));
        ASSERT_EQ(said.size(), 1U);
        EXPECT_TRUE(said[0].first) << said[0].second;
        EXPECT_TRUE(said[0].second.starts_with("vaapi")) << said[0].second;
    }
}

TEST_F(LinuxGpuTest, SoftwareWhenItIsAskedFor) {
    static int looked = 0; // for a way of the GPU's
    looked = 0;
    gpuSeam().codecConfig = [](const void* codec, int index) {
        ++looked;
        return waysOf(codec, index);
    };
    const auto parts = whole("bframes.mp4", false);
    ASSERT_EQ(said.size(), 1U);
    EXPECT_FALSE(said[0].first);
    EXPECT_TRUE(said[0].second.contains("asked for")) << said[0].second;
    EXPECT_EQ(made.devices, 0);
    EXPECT_EQ(looked, 0);
    expectParts(parts, inSoftware("bframes.mp4"));
}

TEST_F(LinuxGpuTest, SoftwareWithoutADevice) {
    made.noDevice = "all";
    expectSoftware("no such device, or no driver");
}

TEST_F(LinuxGpuTest, SoftwareWhenFFmpegHasNoWay) {
    made.noCodec = true;
    expectSoftware("FFmpeg can't do that with h264");
    EXPECT_EQ(made.devices, 0);
}

TEST_F(LinuxGpuTest, SoftwareWhenThePicturesAreRefused) {
    made.refuses = true;
    expectSoftware("doesn't decode this kind of picture");
}

TEST_F(LinuxGpuTest, SoftwareWhenAPictureCantBeHad) {
    made.transferFails = 0;
    expectSoftware("its picture can't be had");
}

TEST_F(LinuxGpuTest, SoftwareWhenItsPicturesCantBeShown) {
    made.format = "gray";
    expectSoftware("the format gray");
}

// 10 bits a color, where the GPU has 8 only; 4:4:4.
TEST_F(LinuxGpuTest, SoftwareForAnotherKindOfPicture) {
    for (const char* const name : {"deep.mp4", "full444.mp4"}) {
        SCOPED_TRACE(name);
        said.clear();
        expectParts(whole(name), inSoftware(name));
        ASSERT_EQ(said.size(), 1U);
        EXPECT_FALSE(said[0].first);
    }
}

TEST_F(LinuxGpuTest, TakesTheNextWay) {
    made.noDevice = "vaapi";
    expectParts(whole("bframes.mp4"), inSoftware("bframes.mp4"));
    ASSERT_EQ(said.size(), 1U);
    EXPECT_TRUE(said[0].first);
    EXPECT_EQ(said[0].second, "cuda");
}

// A driver that is reset: at any picture, those that wait in the decoder included, none is missing and none comes
// twice.
TEST_F(LinuxGpuTest, GoesOnInSoftwareAtAnyPicture) {
    for (const char* const name : {"bframes.mp4", "tracks.mp4"}) {
        const auto wanted = inSoftware(name);
        const int pictures = static_cast<int>(wanted[0].pictures.size() + wanted[1].pictures.size());
        for (int at = 1; at < pictures; ++at) {
            SCOPED_TRACE(std::format("{} at {}", name, at));
            made = {.transferFails = at};
            said.clear();
            expectParts(whole(name), wanted);
            ASSERT_EQ(said.size(), 2U);
            EXPECT_TRUE(said[0].first);
            EXPECT_FALSE(said[1].first);
            if (HasFailure()) return;
        }
    }
}

TEST_F(LinuxGpuTest, FailsWhileTheSoundIsAnother) {
    const auto run = [](bool gpu) {
        const auto decoder = platformDecoder({.gpu = gpu}).value();
        EXPECT_TRUE(decoder->open(source("tracks.mp4")).has_value());
        (void)play(*decoder, 10);
        EXPECT_TRUE(decoder->chooseSound(0));
        EXPECT_TRUE(decoder->seek(1.8));
        return play(*decoder);
    };
    made.transferFails = 12;
    const Played got = run(true);
    ASSERT_EQ(said.size(), 2U);
    expectTheSame(got, run(false));
}

TEST_F(LinuxGpuTest, StopsInTheMiddle) {
    for (int round = 0; round < 20; ++round) {
        made = {.transferFails = round % 2 == 0 ? -1 : round};
        const auto decoder = platformDecoder().value();
        ASSERT_TRUE(decoder->open(source("plain.mp4")).has_value());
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
        EXPECT_FALSE(decoder->next().has_value());
        EXPECT_FALSE(decoder->seek(0));
    }
}

// What a renderer with the shader gets: the planes as FFmpeg has them, but for its padding.
TEST_F(LinuxGpuTest, TheShaderGetsThePlanes) {
    const auto expectPlanes = [](const std::string& name, PixelLayout layout, int bits, bool gpu = false) {
        SCOPED_TRACE(name);
        const auto p = firstPicture(source(name), gpu);
        if (!p) {
            std::println("not looked at: {}", name); // no codec for it here
            return false;
        }
        EXPECT_EQ(p->from, layout);
        EXPECT_EQ(p->bits, bits);
        EXPECT_EQ(p->queued.layout, layout);
        EXPECT_EQ(p->queued.bits, bits);
        EXPECT_TRUE(p->same);
        return p->padded;
    };
    EXPECT_TRUE(expectPlanes("wide.mp4", PixelLayout::Nv12, 8, true)) << "the made-up GPU's rows are padded";
    EXPECT_TRUE(expectPlanes("bframes.mp4", PixelLayout::I420, 8)) << "so are software's";
    (void)expectPlanes("turned.mp4", PixelLayout::I420, 8);
    (void)expectPlanes("odd.mp4", PixelLayout::I420, 8);
    (void)expectPlanes("deep.mp4", PixelLayout::I420, 10);
    (void)expectPlanes("deep422.mp4", PixelLayout::I422, 10);
    (void)expectPlanes("full444.mp4", PixelLayout::I444, 8);
    for (const char* const hdr : {"hdr10.mp4", "hdr10-av1.mp4", "hlg.mp4", "hlg-av1.mp4"})
        (void)expectPlanes(hdr, PixelLayout::I420, 10);
}

// Everything in one plane: the shader doesn't take it, whoever decoded it.
TEST_F(LinuxGpuTest, WhatTheShaderDoesntTakeIsConverted) {
    for (const auto& [format, layout] : {std::pair{"yuyv422", PixelLayout::Yuy2}, std::pair{"bgra", PixelLayout::Bgra},
                                         std::pair{"rgba", PixelLayout::Rgba}}) {
        SCOPED_TRACE(format);
        made.format = format;
        const auto p = firstPicture(source("plain.mp4"));
        ASSERT_TRUE(p);
        EXPECT_EQ(p->from, layout);
        EXPECT_EQ(p->queued.layout, PixelLayout::Rgba);
        EXPECT_TRUE(p->same);
    }
}

TEST_F(LinuxGpuTest, WithoutPicturesTheSoundPlays) {
    const auto decoder = platformDecoder().value();
    ASSERT_TRUE(decoder->open(source("plain.mp4")).has_value());
    decoder->dropPictures();
    ASSERT_TRUE(decoder->seek(0));
    const Played p = play(*decoder);
    EXPECT_TRUE(p.ended) << p.error;
    EXPECT_TRUE(p.pictures.empty());
    EXPECT_FALSE(p.sound.empty());
}

TEST_F(LinuxGpuTest, RealGpu) {
    const auto real = [this] {
        said.clear();
        gpuSeam() = test::realGpu();
        gpuSeam().decided = told();
    };
    const char* const wanted = getenv("IMLUI_TEST_GPU");
    std::vector<std::string> names{"plain.mp4",  "bframes.mp4",   "cut.mp4",  "wide.mp4",    "turned.mp4",
                                   "tracks.mp4", "vp9.mp4",       "deep.mp4", "deep422.mp4", "full444.mp4",
                                   "hdr10.mp4",  "hdr10-av1.mp4", "hlg.mp4",  "hlg-av1.mp4"};
    names.append_range(test::clipsOfTheUsers());
    for (const std::string& name : names) {
        SCOPED_TRACE(name);
        real();
        const auto got = whole(name);
        for (const auto& [gpu, how] : said)
            std::println("{}: {}, {}", name, gpu ? "gpu" : "software", how);
        // 10 bits come as 16, which round otherwise on their way to 8, in HDR by a few; MPEG-2 and MJPEG leave a
        // decoder some freedom.
        const bool bundled = !std::filesystem::path{name}.is_absolute();
        expectParts(got, inSoftware(name), bundled ? 1 : 16);
        if (!wanted || name != "plain.mp4") continue;
        ASSERT_EQ(said.size(), 1U);
        EXPECT_TRUE(said[0].first && said[0].second.starts_with(wanted)) << said[0].second;
    }
    // It works, then it doesn't.
    real();
    made = {.transferFails = 17};
    gpuSeam().transfer = [](void* to, const void* from, int flags) {
        if (made.transfers++ >= made.transferFails) return made.transferError;
        return ffmpeg<int(void*, const void*, int)>("av_hwframe_transfer_data")(to, from, flags);
    };
    expectParts(whole("bframes.mp4"), inSoftware("bframes.mp4"));
}

} // namespace
