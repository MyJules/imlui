// Tests for the platform's own encoders (imlui.features.recording.platform_encoder) through the recorder: pictures and
// sound the test makes go into a file, which imlui's own decoder reads again, without a camera, a microphone or a
// loudspeaker: how long it is, its size, its rate, its colors, its tone, whether a click is heard as it is seen, which
// way it is turned. Skipped, saying why, where there is no encoder. Twice: on the GPU where it can, and in software.
#include <gtest/gtest.h>

import std;

import imlui.features.audio.mix_format;
import imlui.features.camera.raw_picture;
import imlui.features.camera.recording;
import imlui.features.recording.encoder;
import imlui.features.recording.platform_encoder;
import imlui.features.recording.recorder;
import imlui.features.recording.whole_mp4;
import imlui.features.video.convert;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.platform;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.test.camera_pictures;
import imlui.test.log_capture;
import imlui.test.recorder_fakes;
import imlui.test.temp_dir;

using namespace imlui;
using namespace imlui::camera;
using namespace imlui::recording;
using imlui::test::FakeSound;

namespace {

using Outcome = std::expected<RecordedVideo, std::string>;

constexpr int encodedWidth = 640;
constexpr int encodedHeight = 480;
constexpr double encodedRate = 30;

/// What is in a file.
struct Watched {
    video::MediaInfo info{};
    std::vector<double> times{};
    std::vector<int> brightness{};   ///< the green in the picture's middle
    std::vector<int> firstCorners{}; ///< red, green, blue at the left and at the right of the picture in the middle
    double soundFrom = -1;
    std::vector<float> sound{}; ///< its left side
};

/// The encoders a recording had, and the pictures the last of them got.
struct Counted {
    std::atomic<int> encoders = 0;
    std::atomic<int> pictures = 0;
};

/// The platform's, whose pictures are counted.
class CountedEncoder final : public Encoder {
public:
    CountedEncoder(std::unique_ptr<Encoder> encoder, Counted& counted)
        : m_encoder{std::move(encoder)}, m_counted{counted} {
        m_counted.pictures = 0;
        ++m_counted.encoders;
    }
    std::expected<void, std::string> open(const EncoderPlan& plan) override { return m_encoder->open(plan); }
    std::expected<void, std::string> picture(const video::Frame& picture) override {
        auto done = m_encoder->picture(picture);
        if (done) ++m_counted.pictures;
        return done;
    }
    std::expected<void, std::string> sound(std::span<const std::int16_t> samples) override {
        return m_encoder->sound(samples);
    }
    std::expected<void, std::string> finish(double duration) override { return m_encoder->finish(duration); }
    std::expected<void, std::string> rescue() override { return m_encoder->rescue(); }
    [[nodiscard]] bool onGpu() const override { return m_encoder->onGpu(); }
    [[nodiscard]] bool full() const override { return m_encoder->full(); }

private:
    std::unique_ptr<Encoder> m_encoder;
    Counted& m_counted;
};

class PlatformEncoderTest : public ::testing::TestWithParam<bool> {
protected:
    void SetUp() override {
        if (const auto made = platformEncoder({.gpu = GetParam()}); !made) GTEST_SKIP() << made.error();
        setEncoderMaker([this](PlatformEncoderOptions options) -> MadeEncoder {
            options.gpu = options.gpu && GetParam();
            options.breaksAt = m_breaksAt.exchange(0);
            auto made = platformEncoder(options);
            if (!made) return made;
            return std::make_unique<CountedEncoder>(std::move(*made), m_counted);
        });
    }
    void TearDown() override {
        m_recording.reset();
        m_tap.reset();
        waitForRecordings(std::chrono::seconds{10});
        EXPECT_EQ(recordingThreads(), 0u);
        setEncoderMaker({});
        runPosted();
        clearFrameRequests();
    }

    struct Scene {
        int width = encodedWidth;
        int height = encodedHeight;
        double seconds = 2; ///< from the first picture that is recorded
        double click = -1;  ///< from then on it is bright and loud, before it dark and quiet
        bool sound = true;
        int channels = 1;
        bool silent = false; ///< the microphone gives nothing
        video::Rotation rotation = video::Rotation::None;
        bool mirrored = false;
        double bits = 0;
        bool noise = false; ///< which makes a large file
    };

    [[nodiscard]] std::string path() const {
        const std::u8string text = (m_dir.path() / "recorded.mp4").generic_u8string();
        return {text.begin(), text.end()};
    }

    /// Pictures at their rate on a clock of the test's, as fast as they are encoded.
    void record(const Scene& scene, std::optional<Outcome>& outcome) {
        const auto sound = std::make_shared<FakeSound>();
        const bool gray = scene.click >= 0;
        const test::Picture colors = test::twoColors(RawLayout::Yuy2, scene.width, scene.height, 0);
        auto started =
            startRecording({.path = path(),
                            .mirrored = scene.mirrored,
                            .quality = scene.bits > 0 ? QualityChoice{scene.bits} : QualityChoice{Quality::High},
                            .sound = scene.sound ? FakeSound::capture(sound, scene.channels) : nullptr,
                            .finished =
                                [this](Outcome made) {
                                    const std::scoped_lock lock{m_mutex};
                                    m_made = std::move(made);
                                }},
                           encodedRate);
        ASSERT_TRUE(started) << started.error();
        m_recording = started->recording;
        m_tap = started->tap;

        constexpr double clock = 7000;
        constexpr double step = 1 / encodedRate;
        double time = 0.5; // there is sound before the first picture
        double begun = -1; // the time of the first one in the file
        int encoder = m_counted.encoders;
        int heard = 0; // blocks
        std::mt19937 random{1};
        // Until the encoder has one, all are of the same moment, of which a recording has one picture: so its time is
        // known, whichever it took.
        for (int i = 0; i < 100000 && m_recording->going(); ++i, time += begun < 0 ? 0 : step) {
            const double at = begun < 0 ? -1 : time - begun;
            if (at > scene.seconds) break;
            const bool on = gray && at >= scene.click - 1e-6;
            for (; scene.sound && !scene.silent && heard * 0.01 <= time; ++heard) {
                const double when = heard * 0.01;
                const bool loud = !gray || (begun >= 0 && when - begun >= scene.click - 1e-6);
                std::vector<std::int16_t> samples;
                for (int n = 0; n < 480; ++n)
                    samples.insert(samples.end(), static_cast<std::size_t>(scene.channels),
                                   loud ? tone(heard * 480 + n) : 0);
                sound->add(clock + when, samples);
            }
            std::vector<std::uint8_t> bytes = colors.bytes;
            if (gray)
                for (std::size_t p = 0; p < bytes.size(); p += 2) {
                    bytes[p] = on ? 220 : 30;
                    bytes[p + 1] = 128;
                }
            if (scene.noise)
                for (std::uint8_t& byte : bytes)
                    byte = static_cast<std::uint8_t>(100 + random() % 40);
            auto frame = frameOf({.time = time,
                                  .width = scene.width,
                                  .height = scene.height,
                                  .layout = RawLayout::Yuy2,
                                  .bytes = std::as_bytes(std::span{bytes}),
                                  .color = {.matrix = video::ColorMatrix::Bt601, .fullRange = true}});
            ASSERT_TRUE(frame) << frame.error();
            frame->rotation = scene.rotation;
            // As fast as the encoder: none is to be left out here, so one that found too many waiting comes again. One
            // that is there already isn't taken twice.
            for (int wait = 0; wait < (begun < 0 ? 20 : 5000) && m_recording->going(); ++wait) {
                if (wait % 100 == 0) {
                    frame->time = time += 1e-9;
                    (void)m_tap->frame(*frame, clock + time);
                }
                if (const int now = m_counted.encoders; now != encoder) { // another began it anew
                    encoder = now;
                    begun = -1;
                }
                if (begun < 0 && m_counted.pictures > 0) begun = time;
                if (begun >= 0 && m_recording->time() > time - begun - step / 2) break;
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
        }
        m_recording->end(EndedBy::Stopped, {});
        for (int i = 0; i < 20000 && !outcome; ++i) {
            {
                const std::scoped_lock lock{m_mutex};
                outcome = m_made;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        ASSERT_TRUE(outcome) << "the encoder doesn't end";
    }

    /// 440 Hz.
    static std::int16_t tone(int sample) {
        return static_cast<std::int16_t>(std::lround(12000 * std::sin(2 * std::numbers::pi * 440 * sample / 48000.0)));
    }

    void watch(Watched& w) const {
        auto decoder = video::platformDecoder({.gpu = false});
        ASSERT_TRUE(decoder) << decoder.error();
        const auto info = (*decoder)->open(
            {.kind = video::MediaSource::Kind::File, .name = "recorded.mp4", .path = m_dir.path() / "recorded.mp4"});
        ASSERT_TRUE(info) << info.error();
        w.info = *info;
        for (;;) {
            auto item = (*decoder)->next();
            ASSERT_TRUE(item) << item.error();
            if (std::holds_alternative<video::MediaEnd>(*item)) return;
            if (const auto* chunk = std::get_if<video::SoundChunk>(&*item)) {
                if (w.soundFrom < 0) w.soundFrom = chunk->time;
                for (std::size_t i = 0; i < chunk->samples.size(); i += 2)
                    w.sound.push_back(chunk->samples[i]);
                continue;
            }
            const auto& frame = std::get<video::Frame>(*item);
            std::vector<std::uint8_t> rgba(video::rgbaBytes(frame.width, frame.height));
            ASSERT_TRUE(video::convertToRgba(frame, rgba));
            const auto at = [&](int x) {
                return (static_cast<std::size_t>(frame.height / 2 * frame.width) + static_cast<std::size_t>(x)) * 4;
            };
            w.times.push_back(frame.time);
            w.brightness.push_back(rgba[at(frame.width / 4) + 1]);
            if (w.firstCorners.empty() && frame.time > 0.5)
                for (const int x : {frame.width / 4, frame.width * 3 / 4})
                    for (std::size_t c = 0; c < 3; ++c)
                        w.firstCorners.push_back(rgba[at(x) + c]);
        }
    }

    /// What the file says of its picture's turn: a, b, c, d of the video track's matrix.
    [[nodiscard]] std::array<int, 4> matrix() const {
        std::ifstream in{m_dir.path() / "recorded.mp4", std::ios::binary};
        const std::string bytes{std::istreambuf_iterator<char>{in}, {}};
        const auto word = [&](std::size_t at) {
            std::uint32_t value = 0;
            for (std::size_t i = 0; i < 4; ++i)
                value = value << 8U | static_cast<std::uint8_t>(bytes.at(at + i));
            return static_cast<std::int32_t>(value);
        };
        for (std::size_t at = bytes.find("tkhd"); at != std::string::npos; at = bytes.find("tkhd", at + 4)) {
            const std::size_t m = at + 4 + (bytes.at(at + 4) == 1 ? 52 : 40);
            if (word(m + 36) == 0) continue; // no width: the sound's
            return {word(m) / 65536, word(m + 4) / 65536, word(m + 12) / 65536, word(m + 16) / 65536};
        }
        return {};
    }

    test::TempDir m_dir;
    std::shared_ptr<Recording> m_recording;
    std::shared_ptr<FrameTap> m_tap;
    std::mutex m_mutex;
    std::optional<Outcome> m_made;
    std::atomic<int> m_breaksAt = 0; ///< the next encoder's
    Counted m_counted;
};

INSTANTIATE_TEST_SUITE_P(By, PlatformEncoderTest, ::testing::Bool(),
                         [](const auto& test) { return test.param ? "TheGpuWhereItCan" : "Software"; });

} // namespace

TEST_P(PlatformEncoderTest, AFileIsWhatWasRecorded) {
    test::LogCapture log;
    std::optional<Outcome> made;
    record({}, made);
    if (HasFatalFailure()) return;
    ASSERT_TRUE(*made) << made->error();
    const RecordedVideo& r = **made;
    Watched w;
    watch(w);
    if (HasFatalFailure()) return;
    std::println("{}", log.take());
    std::println("{} pictures, {:.4f} s said, {:.4f} s in the file, sound {:.4f} s from {:.4f}, {} bytes",
                 w.times.size(), r.duration, w.info.duration, static_cast<double>(w.sound.size()) / 48000, w.soundFrom,
                 r.size);
    EXPECT_EQ(static_cast<std::int64_t>(std::filesystem::file_size(m_dir.path() / "recorded.mp4")), r.size);
    EXPECT_EQ(w.info.width, encodedWidth);
    EXPECT_EQ(w.info.height, encodedHeight);
    EXPECT_NEAR(w.info.duration, r.duration, 0.05);
    EXPECT_NEAR(r.duration, 2, 0.1);
    EXPECT_NEAR(w.info.frameInterval, 1 / encodedRate, 0.002);
    ASSERT_NEAR(static_cast<double>(w.times.size()), r.duration * encodedRate, 1);
    EXPECT_NEAR(w.times.front(), 0, 0.001);
    for (std::size_t i = 1; i < w.times.size(); ++i)
        EXPECT_NEAR(w.times[i] - w.times[i - 1], 1 / encodedRate, 0.002) << i;
    // Orange and blue.
    ASSERT_EQ(w.firstCorners.size(), 6u);
    std::println("colors {}", w.firstCorners);
    for (const auto& [got, expected] : std::views::zip(w.firstCorners, std::array{255, 139, 0, 21, 29, 236}))
        EXPECT_NEAR(got, expected, 8);
    // The tone.
    ASSERT_TRUE(w.info.hasAudio);
    EXPECT_NEAR(static_cast<double>(w.sound.size()) / 48000, r.duration, 0.05);
    int crossings = 0;
    float peak = 0;
    const std::size_t from = 24000;
    for (std::size_t i = from; i < from + 48000 && i < w.sound.size(); ++i) {
        crossings += w.sound[i - 1] < 0 && w.sound[i] >= 0 ? 1 : 0;
        peak = std::max(peak, std::abs(w.sound[i]));
    }
    std::println("tone {} Hz, peak {:.3f}", crossings, peak);
    EXPECT_NEAR(crossings, 440, 4);
    EXPECT_NEAR(peak, 12000 / 32768.0F, 0.04F);
}

TEST_P(PlatformEncoderTest, AClickIsHeardAsItIsSeen) {
    std::optional<Outcome> made;
    record({.click = 1}, made);
    if (HasFatalFailure()) return;
    ASSERT_TRUE(*made) << made->error();
    Watched w;
    watch(w);
    if (HasFatalFailure()) return;
    const auto seen = std::ranges::find_if(w.brightness, [](int b) { return b > 128; }) - w.brightness.begin();
    const auto heard = std::ranges::find_if(w.sound, [](float s) { return std::abs(s) > 0.1F; }) - w.sound.begin();
    ASSERT_LT(static_cast<std::size_t>(seen), w.times.size());
    ASSERT_LT(static_cast<std::size_t>(heard), w.sound.size());
    const double seenAt = w.times[static_cast<std::size_t>(seen)];
    const double heardAt = w.soundFrom + static_cast<double>(heard) / 48000;
    std::println("seen at {:.4f}, heard at {:.4f}", seenAt, heardAt);
    EXPECT_NEAR(seenAt, 1, 0.05);
    EXPECT_NEAR(heardAt, seenAt, 0.025);
}

TEST_P(PlatformEncoderTest, ASilentMicrophoneHoldsNothingUp) {
    std::optional<Outcome> made;
    record({.seconds = 4, .silent = true}, made);
    if (HasFatalFailure()) return;
    ASSERT_TRUE(*made) << made->error();
    Watched w;
    watch(w);
    if (HasFatalFailure()) return;
    EXPECT_NEAR(static_cast<double>(w.times.size()), (*made)->duration * encodedRate, 1);
    EXPECT_NEAR(static_cast<double>(w.sound.size()) / 48000, (*made)->duration, 0.05);
}

/// The system's own encoder with its types taken away, stopped, or as if it had said so (PlatformEncoderOptions).
TEST_P(PlatformEncoderTest, WhatWasRecordedBeforeTheEncoderBrokeIsAFile) {
    constexpr int breaksAt = 90;
    for (const bool sound : {true, false}) {
        SCOPED_TRACE(sound);
        test::LogCapture log;
        std::optional<Outcome> made;
        m_made.reset();
        m_breaksAt = breaksAt;
        record({.seconds = 8, .click = 1, .sound = sound}, made);
        std::println("{}", log.take());
        if (HasFatalFailure()) return;
        ASSERT_TRUE(*made) << made->error();
        Watched w;
        watch(w);
        if (HasFatalFailure()) return;
        std::println("{} pictures, the last at {:.4f}, {:.4f} s said, {:.4f} s in the file, sound {:.4f} s: {}",
                     w.times.size(), w.times.empty() ? 0 : w.times.back(), (*made)->duration, w.info.duration,
                     static_cast<double>(w.sound.size()) / 48000, (*made)->message);
        EXPECT_EQ((*made)->ended, EndedBy::Failed);
        EXPECT_NE((*made)->message, "");
        EXPECT_NEAR((*made)->duration, w.info.duration, 0.05);
        // But for what the encoder still held, which is more in software.
        EXPECT_LT(w.times.size(), std::size_t{breaksAt});
        EXPECT_GT(w.times.size(), std::size_t{breaksAt / 2});
        for (std::size_t i = 1; i < w.times.size(); ++i)
            EXPECT_NEAR(w.times[i] - w.times[i - 1], 1 / encodedRate, 0.002) << i;
        const auto seen = std::ranges::find_if(w.brightness, [](int b) { return b > 128; }) - w.brightness.begin();
        ASSERT_LT(static_cast<std::size_t>(seen), w.times.size());
        const double seenAt = w.times[static_cast<std::size_t>(seen)];
        EXPECT_NEAR(seenAt, 1, 0.05);
        EXPECT_EQ(w.info.hasAudio, sound);
        if (sound) {
            const auto heard =
                std::ranges::find_if(w.sound, [](float s) { return std::abs(s) > 0.1F; }) - w.sound.begin();
            EXPECT_NEAR(w.soundFrom + static_cast<double>(heard) / 48000, seenAt, 0.025);
        }
        EXPECT_FALSE(std::filesystem::exists(m_dir.path() / "recorded.mp4.partial"));
        waitForRecordings(std::chrono::seconds{5});
    }
}

TEST_P(PlatformEncoderTest, AnEncoderThatBreaksAtOnce) {
    test::LogCapture log;
    std::optional<Outcome> made;
    m_breaksAt = 5;
    record({.seconds = 3}, made);
    const std::string said = log.take();
    std::println("{}", said);
    if (HasFatalFailure()) return;
    if (!said.contains("encoded by the GPU")) { // there is no other encoder then
        if (*made) EXPECT_EQ((*made)->ended, EndedBy::Failed);
        return;
    }
    ASSERT_TRUE(*made) << made->error();
    EXPECT_EQ((*made)->ended, EndedBy::Stopped);
    EXPECT_EQ((*made)->message, "");
    EXPECT_TRUE(said.contains("encoded by software")) << said;
    Watched w;
    watch(w);
    if (HasFatalFailure()) return;
    std::println("{} pictures, {:.4f} s, sound {:.4f} s", w.times.size(), w.info.duration,
                 static_cast<double>(w.sound.size()) / 48000);
    EXPECT_NEAR(w.info.duration, (*made)->duration, 0.05);
    EXPECT_NEAR(static_cast<double>(w.times.size()), (*made)->duration * encodedRate, 2);
    EXPECT_NEAR(static_cast<double>(w.sound.size()) / 48000, (*made)->duration, 0.05);
    // It is heard from the start: the sound of its first pictures wasn't gone with the first file.
    ASSERT_GT(w.sound.size(), 9600u);
    EXPECT_GT(std::ranges::max(std::span{w.sound}.first(4800)), 0.2F);
}

/// Without the recorder: at the last picture, which finish() finds out.
TEST_P(PlatformEncoderTest, AnEncoderThatBreaksAtTheEnd) {
    constexpr int pictures = 60;
    const std::filesystem::path file = m_dir.path() / "end.partial";
    const auto encoder = platformEncoder({.gpu = GetParam(), .breaksAt = pictures}).value();
    ASSERT_TRUE(encoder->open({.path = file,
                               .width = encodedWidth,
                               .height = encodedHeight,
                               .frameRate = encodedRate,
                               .videoBits = 1000000,
                               .channels = 1,
                               .soundBits = 96000}));
    const std::vector<std::uint8_t> gray(std::size_t{encodedWidth} * encodedHeight, 128);
    const std::vector<std::int16_t> sound(1600, 100);
    std::expected<void, std::string> done;
    for (int i = 0; i < pictures && done; ++i) {
        done = encoder->picture({.time = i / encodedRate,
                                 .width = encodedWidth,
                                 .height = encodedHeight,
                                 .planes = {{{gray.data(), encodedWidth}, {gray.data(), encodedWidth}}}});
        if (done) done = encoder->sound(sound);
        std::this_thread::sleep_for(std::chrono::milliseconds{20}); // faster than a camera, slower than the encoder
    }
    if (done) done = encoder->finish(pictures / encodedRate);
    ASSERT_FALSE(done);
    const auto kept = encoder->rescue();
    if (!kept && kept.error().ends_with("nothing is in it yet"))
        GTEST_SKIP() << "the machine is too busy: nothing was encoded";
    ASSERT_TRUE(kept) << kept.error();
    const std::optional<double> length = lengthOfMp4(file);
    ASSERT_TRUE(length);
    std::println("{}: {:.4f} s", done.error(), *length);
    EXPECT_GT(*length, 1);
    EXPECT_LT(*length, 2.1);
}

/// With the temporary folder on a small disk that is there for this (docs/development.md).
TEST_P(PlatformEncoderTest, AFullDiskEndsItWithAFileThatPlays) {
    constexpr std::uintmax_t small = 100'000'000;
    if (std::filesystem::space(m_dir.path()).capacity > small) GTEST_SKIP() << "the temporary folder's disk is large";
    std::optional<Outcome> made;
    record({.seconds = 300, .bits = 40e6, .noise = true}, made);
    if (HasFatalFailure()) return;
    ASSERT_TRUE(*made) << made->error();
    EXPECT_EQ((*made)->ended, EndedBy::Failed);
    EXPECT_EQ((*made)->message, "the disk is full");
    Watched w;
    watch(w);
    if (HasFatalFailure()) return;
    std::println("{} pictures, {:.4f} s, {} bytes, {} free", w.times.size(), w.info.duration, (*made)->size,
                 std::filesystem::space(m_dir.path()).available);
    EXPECT_NEAR(static_cast<double>(w.times.size()), (*made)->duration * encodedRate, 1);
    waitForRecordings(std::chrono::seconds{5});
    std::filesystem::remove(m_dir.path() / "recorded.mp4");

    // Filled by others before the recorder saw it: there is no room for the index.
    setFreeSpace([] { return ~std::uintmax_t{0}; });
    made.reset();
    m_made.reset();
    record({.seconds = 25, .bits = 40e6, .noise = true}, made);
    setFreeSpace({});
    if (HasFatalFailure()) return;
    ASSERT_FALSE(*made);
    std::println("{}", made->error());
    EXPECT_TRUE(made->error().contains("the disk is full")) << made->error();
    waitForRecordings(std::chrono::seconds{5});
    EXPECT_TRUE(std::filesystem::is_empty(m_dir.path()));
}

TEST_P(PlatformEncoderTest, StereoAndNoSound) {
    for (const bool sound : {true, false}) {
        SCOPED_TRACE(sound);
        std::optional<Outcome> made;
        m_made.reset();
        record({.seconds = 1, .sound = sound, .channels = 2}, made);
        if (HasFatalFailure()) return;
        ASSERT_TRUE(*made) << made->error();
        Watched w;
        watch(w);
        if (HasFatalFailure()) return;
        EXPECT_EQ(w.info.hasAudio, sound);
        if (sound) EXPECT_EQ(w.info.soundTracks.at(0).channels, 2);
        waitForRecordings(std::chrono::seconds{5});
    }
}

TEST_P(PlatformEncoderTest, ATurnedPictureSaysSo) {
    struct Turn {
        video::Rotation rotation;
        std::array<int, 4> matrix;
    };
    // x' = a x + c y, y' = b x + d y: to the right becomes down where it is turned clockwise by a quarter.
    for (const Turn& turn :
         {Turn{video::Rotation::Clockwise90, {0, 1, -1, 0}}, Turn{video::Rotation::Clockwise180, {-1, 0, 0, -1}},
          Turn{video::Rotation::Clockwise270, {0, -1, 1, 0}}}) {
        SCOPED_TRACE(std::to_underlying(turn.rotation));
        std::optional<Outcome> made;
        m_made.reset();
        record({.seconds = 0.5, .sound = false, .rotation = turn.rotation}, made);
        if (HasFatalFailure()) return;
        ASSERT_TRUE(*made) << made->error();
        const bool sideways = turn.rotation != video::Rotation::Clockwise180;
        EXPECT_EQ((*made)->width, sideways ? encodedHeight : encodedWidth);
        Watched w;
        watch(w);
        if (HasFatalFailure()) return;
        EXPECT_EQ(w.info.rotation, turn.rotation);
        EXPECT_EQ(matrix(), turn.matrix);
        waitForRecordings(std::chrono::seconds{5});
    }
}

TEST_P(PlatformEncoderTest, TheSizesAndRatesOfCameras) {
    test::LogCapture log;
    for (const auto& [width, height] : {std::pair{320, 240}, std::pair{424, 240}, std::pair{1280, 720},
                                        std::pair{1920, 1080}, std::pair{1920, 1440}}) {
        SCOPED_TRACE(std::format("{} x {}", width, height));
        std::optional<Outcome> made;
        m_made.reset();
        record({.width = width, .height = height, .seconds = 0.6, .sound = false}, made);
        if (HasFatalFailure()) return;
        ASSERT_TRUE(*made) << made->error();
        Watched w;
        watch(w);
        if (HasFatalFailure()) return;
        EXPECT_EQ(w.info.width, width);
        EXPECT_EQ(w.info.height, height);
        ASSERT_EQ(w.firstCorners.size(), 6u);
        for (const auto& [got, expected] : std::views::zip(w.firstCorners, std::array{255, 139, 0, 21, 29, 236}))
            EXPECT_NEAR(got, expected, 8);
        waitForRecordings(std::chrono::seconds{5});
    }
    std::println("{}", log.take());
}

TEST_P(PlatformEncoderTest, AFolderThatIsNotThereAndASizeNoEncoderTakesAreErrors) {
    const std::filesystem::path none = m_dir.path() / "none" / "a.mp4";
    auto encoder = platformEncoder({.gpu = GetParam()}).value();
    const auto opened =
        encoder->open({.path = none, .width = 640, .height = 480, .frameRate = 30, .videoBits = 1000000});
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.error(), "the file can't be written: no such folder");
    encoder = platformEncoder({.gpu = GetParam()}).value();
    const auto huge = encoder->open(
        {.path = m_dir.path() / "b.mp4", .width = 40000, .height = 40000, .frameRate = 30, .videoBits = 1000000});
    ASSERT_FALSE(huge);
    std::println("{}", huge.error());
}
