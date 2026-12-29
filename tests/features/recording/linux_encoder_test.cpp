// Tests for the encoder on Linux (platform/linux_encoder.cpp): what no H.264 encoder of the GPU's is needed for: one
// that fails, a disk that is full, an FFmpeg without what a recording needs. The files themselves:
// platform_encoder_test.cpp. All of this program's run by VA-API on a device of one's own choice with
//   IMLUI_TEST_GPU_NODE=<node>
// Skipped without FFmpeg.
#include <gtest/gtest.h>

#include <errno.h>

import std;

import imlui.features.recording.encoder;
import imlui.features.recording.platform_encoder;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.linux_gpu;
import imlui.features.video.platform;
import imlui.test.linux_ffmpeg;
import imlui.test.temp_dir;

using namespace imlui;
using namespace imlui::recording;

namespace {

/// For the whole program. With a device of one's own choice it is held open to the end: WSL's Direct3D, which Mesa's
/// VA-API driver goes through there, crashes a thread that used it and ends after the driver was unloaded.
class RealGpu final : public ::testing::Environment {
public:
    void SetUp() override {
        video::gpuSeam() = test::realGpu();
        void* held = nullptr;
        if (const auto create = video::gpuSeam().createDevice; create && platformEncoder())
            (void)create(&held, test::deviceType("vaapi"), nullptr, nullptr, 0);
    }
};
const ::testing::Environment* const realGpuSet = ::testing::AddGlobalTestEnvironment(new RealGpu);

constexpr int side = 320;
constexpr int pictures = 60;
constexpr double rate = 30;

class LinuxEncoderTest : public ::testing::Test {
protected:
    void SetUp() override {
        if (const auto made = platformEncoder(); !made) GTEST_SKIP() << made.error();
        video::gpuSeam().decided = [this](bool gpu, std::string_view how) { m_by = std::format("{} {}", gpu, how); };
    }
    void TearDown() override { video::gpuSeam() = test::realGpu(); }

    static EncoderPlan planOf(std::filesystem::path path) {
        return {.path = std::move(path),
                .width = side,
                .height = side,
                .frameRate = rate,
                .videoBits = 20'000'000,
                .channels = 1,
                .soundBits = 96'000};
    }

    /// Noise, so that the file is large; not of all colors, which OpenH264 has no buffer for. The first message there
    /// is, "" for a whole file.
    static std::string record(Encoder& encoder, const EncoderPlan& plan) {
        if (const auto opened = encoder.open(plan); !opened) return opened.error();
        std::mt19937 random{1};
        std::vector<std::uint8_t> bytes(std::size_t{side} * side * 3 / 2);
        const std::vector<std::int16_t> silence(48000 / static_cast<std::size_t>(rate));
        for (int i = 0; i < pictures; ++i) {
            for (std::uint8_t& byte : bytes)
                byte = static_cast<std::uint8_t>(100 + random() % 40);
            const video::Frame picture{.time = i / rate,
                                       .width = side,
                                       .height = side,
                                       .planes = {{{.data = bytes.data(), .stride = side},
                                                   {.data = bytes.data() + std::size_t{side} * side, .stride = side}}}};
            if (const auto written = encoder.picture(picture); !written) return written.error();
            if (const auto given = encoder.sound(silence); !given) return given.error();
        }
        const auto finished = encoder.finish(pictures / rate);
        return finished ? std::string{} : finished.error();
    }

    static int picturesIn(const std::filesystem::path& path) {
        auto decoder = video::platformDecoder({.gpu = false}).value();
        if (const auto info = decoder->open({.kind = video::MediaSource::Kind::File, .name = "it", .path = path});
            !info) {
            ADD_FAILURE() << info.error();
            return 0;
        }
        for (int count = 0;;) {
            const auto item = decoder->next();
            if (!item) {
                ADD_FAILURE() << item.error();
                return count;
            }
            if (std::holds_alternative<video::MediaEnd>(*item)) return count;
            count += std::holds_alternative<video::Frame>(*item) ? 1 : 0;
        }
    }

    std::string m_by; ///< whether the GPU encoded, and how
    test::TempDir m_dir;
};

int refusePicture(void* /*codec*/, const void* /*frame*/) { return -EIO; }

} // namespace

TEST_F(LinuxEncoderTest, AGpuThatFailsWithPicturesLeavesThemToSoftware) {
    video::gpuSeam().encode = &refusePicture;
    const std::filesystem::path path = m_dir.path() / "a.partial";
    const auto encoder = platformEncoder().value();
    EXPECT_EQ(record(*encoder, planOf(path)), "");
    EXPECT_TRUE(m_by.starts_with("false lib")) << m_by;
    EXPECT_EQ(picturesIn(path), pictures);
}

TEST_F(LinuxEncoderTest, TheFileIsAboutAsLargeAsItsBits) {
    for (const bool gpu : {true, false}) {
        EncoderPlan plan = planOf(m_dir.path() / "bits.partial");
        plan.videoBits = 4'000'000;
        const auto encoder = platformEncoder({.gpu = gpu}).value();
        ASSERT_EQ(record(*encoder, plan), "");
        const double bits = static_cast<double>(std::filesystem::file_size(plan.path)) * 8 / (pictures / rate);
        std::println("{}: {:.0f} kbit/s", m_by, bits / 1000);
        EXPECT_GT(bits, plan.videoBits * 0.7);
        EXPECT_LT(bits, plan.videoBits * 1.7); // they take a moment to find the rate of noise
    }
}

TEST_F(LinuxEncoderTest, AFullDiskIsSaid) {
    if (!std::filesystem::exists("/dev/full")) GTEST_SKIP() << "no /dev/full";
    const auto encoder = platformEncoder().value();
    const std::string said = record(*encoder, planOf("/dev/full"));
    EXPECT_TRUE(said.ends_with("the disk is full")) << said;
}

TEST_F(LinuxEncoderTest, AFolderOneMayNotWriteToIsSaid) {
    const auto encoder = platformEncoder().value();
    const auto opened = encoder->open(planOf("/proc/a.partial"));
    ASSERT_FALSE(opened);
    EXPECT_TRUE(opened.error().starts_with("the file can't be written: ")) << opened.error();
}

/// An encoder that is dropped in the middle: nothing hangs, nothing leaks.
TEST_F(LinuxEncoderTest, WithoutAFinish) {
    const auto plan = planOf(m_dir.path() / "b.partial");
    auto encoder = platformEncoder().value();
    ASSERT_TRUE(encoder->open(plan));
    encoder.reset();
    EXPECT_TRUE(std::filesystem::exists(plan.path));
}
