// Tests for the recorder (imlui.features.recording.recorder) without a camera, a microphone or an encoder: the test
// hands it pictures and sound with their times, and sees what an encoder gets of them (imlui.test.recorder_fakes): the
// clock, what is left out, silence, each end, and what is left on the disk. And its parts: the sound track, the
// pictures made ready for an encoder, the bit rates.
#include <gtest/gtest.h>

import std;

import imlui.features.audio.capture;
import imlui.features.camera.raw_picture;
import imlui.features.camera.recording;
import imlui.features.recording.bit_rates;
import imlui.features.recording.nv12;
import imlui.features.recording.recorder;
import imlui.features.recording.sound_track;
import imlui.features.video.convert;
import imlui.features.video.frame;
import imlui.features.video.planes;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.test.camera_pictures;
import imlui.test.recorder_fakes;
import imlui.test.temp_dir;

using namespace imlui;
using namespace imlui::camera;
using namespace imlui::recording;
using imlui::test::FakeEncoders;
using imlui::test::FakeSound;

namespace {

using Outcome = std::expected<RecordedVideo, std::string>;

constexpr double pictureStep = 0.04;
constexpr std::size_t soundBlock = 480;
/// The recorder's: pictures that wait for the encoder. More are left out.
constexpr std::size_t picturesWaiting = 6;
/// The recorder's: how long it waits, after the sound's end, for the camera's.
constexpr std::chrono::milliseconds togetherWait{100};

class RecorderTest : public ::testing::Test {
protected:
    void SetUp() override { FakeEncoders::use(encoders); }
    void TearDown() override {
        recording.reset();
        tap.reset();
        waitForRecordings(std::chrono::seconds{5});
        EXPECT_EQ(recordingThreads(), 0u);
        setEncoderMaker({});
        setFreeSpace({});
        runPosted();
        clearFrameRequests();
        forget();
    }
    /// What the encoders got before, which has to be as Encoder promises.
    void forget() {
        encoders->with([](FakeEncoders& e) {
            for (const auto& got : e.got)
                EXPECT_EQ(got.wrong, "");
            e.got.clear();
        });
    }

    [[nodiscard]] std::string path(std::string_view name = "a.mp4") const {
        const std::u8string text = (dir.path() / name).generic_u8string();
        return {text.begin(), text.end()};
    }
    [[nodiscard]] static std::string text(const std::string& file) {
        std::ifstream in{std::filesystem::path{std::u8string{file.begin(), file.end()}}, std::ios::binary};
        return in ? std::string{std::istreambuf_iterator<char>{in}, {}} : "none";
    }

    std::expected<void, std::string> start(bool withSound, RecordingPlan plan = {}) {
        forget(); // or pictures() were the last one's until this one's encoder is open
        if (plan.path.empty()) plan.path = path();
        if (withSound) plan.sound = FakeSound::capture(sound);
        plan.cancelled = cancel.get_token();
        plan.finished = [this](Outcome made) {
            const std::scoped_lock lock{mutex};
            outcome = std::move(made);
        };
        auto started = startRecording(std::move(plan), 25);
        if (!started) return std::unexpected{started.error()};
        recording = started->recording;
        tap = started->tap;
        return {};
    }
    /// A gray picture of the camera at `time`, which arrives at once.
    bool picture(double time, int gray = 100, int width = 32, int height = 16) {
        if (rightGray) return halves(time, gray, *rightGray);
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width * height * 3 / 2), 128);
        std::ranges::fill(std::span{pixels}.first(static_cast<std::size_t>(width * height)),
                          static_cast<std::uint8_t>(gray));
        const video::Frame frame{
            .time = time,
            .width = width,
            .height = height,
            .planes = {{{pixels.data(), width}, {pixels.data() + static_cast<std::ptrdiff_t>(width) * height, width}}},
            .color = {.matrix = video::ColorMatrix::Bt601}};
        return tap->frame(frame, clock + time);
    }
    /// One whose right half is another gray, turned as `rotation` says.
    bool halves(double time, int left, int right) {
        std::vector<std::uint8_t> pixels(32 * 24, 128);
        for (std::size_t i = 0; i < 32 * 16; ++i)
            pixels[i] = static_cast<std::uint8_t>(i % 32 < 16 ? left : right);
        const video::Frame frame{.time = time,
                                 .width = 32,
                                 .height = 16,
                                 .planes = {{{pixels.data(), 32}, {pixels.data() + 512, 32}}},
                                 .color = {.matrix = video::ColorMatrix::Bt601},
                                 .rotation = rotation};
        return tap->frame(frame, clock + time);
    }
    [[nodiscard]] std::size_t pictures() const { return encoders->last().times.size(); }
    /// The first picture that is recorded, at `time`, which this returns. The encoder has it alone then, and no other
    /// waits. Those that come before the encoder is open are left out, and nobody says when it is: so there are many,
    /// all of the same time, of which a recording has one, however many of them it took.
    double begin(double time = 0) {
        encoders->with([](FakeEncoders& e) { e.manner.held = true; });
        const auto another = [&] { EXPECT_TRUE(picture(time)); };
        EXPECT_TRUE(until([&] {
            if (pictures() > 0) return true;
            another();
            return false;
        }));
        // The recorder takes no more out while it is held: as many wait now as can, and each is a round of its own.
        for (std::size_t i = 0; i < picturesWaiting; ++i)
            another();
        const std::size_t before = encoders->with([](FakeEncoders& e) {
            e.manner.held = false;
            return e.got.empty() ? 0 : e.got.back().rounds;
        });
        EXPECT_TRUE(until([&] { return encoders->last().rounds > before + picturesWaiting; }));
        EXPECT_EQ(pictures(), 1u);
        return time;
    }
    /// Pictures (and sound), a step apart, until `condition`.
    void sendUntil(const std::function<bool()>& condition, bool withSound = false) {
        int i = 0;
        EXPECT_TRUE(until([&] {
            if (condition()) return true;
            if (withSound) sound->add(clock + i * pictureStep, soundBlock * 4, 7);
            (void)picture(i++ * pictureStep);
            return false;
        }));
    }
    void sendUntilItEnds() {
        sendUntil([&] { return !recording->going(); });
    }
    /// And one that the encoder gets before this returns.
    void next(double time, int gray = 100) {
        const std::size_t before = pictures();
        EXPECT_TRUE(picture(time, gray));
        EXPECT_TRUE(until([&] { return pictures() > before; })) << time;
    }
    static bool until(const std::function<bool()>& condition) {
        for (int i = 0; i < 5000; ++i) {
            if (condition()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        return false;
    }
    /// What became of it.
    Outcome result() {
        EXPECT_TRUE(until([&] {
            const std::scoped_lock lock{mutex};
            return outcome.has_value();
        }));
        const std::scoped_lock lock{mutex};
        return outcome.value_or(std::unexpected{"nothing"});
    }

    static constexpr double clock = 5000; ///< of the machine as the camera's shows 0
    test::TempDir dir;
    std::shared_ptr<FakeEncoders> encoders = std::make_shared<FakeEncoders>();
    std::shared_ptr<FakeSound> sound = std::make_shared<FakeSound>();
    std::stop_source cancel;
    std::optional<int> rightGray;
    video::Rotation rotation = video::Rotation::None;
    std::shared_ptr<Recording> recording;
    std::shared_ptr<FrameTap> tap;
    std::mutex mutex;
    std::optional<Outcome> outcome;
};

} // namespace

TEST_F(RecorderTest, PicturesKeepTheirTimesFromTheFirstOne) {
    ASSERT_TRUE(start(false));
    const double first = begin();
    EXPECT_EQ(recording->time(), 0);
    // Not even ones: a camera has fewer in the dark.
    for (const double time : {0.04, 0.08, 0.2, 0.21, 0.3})
        next(first + time);
    EXPECT_TRUE(until([&] { return std::abs(recording->time() - 0.3) < 1e-6; }));
    recording->end(EndedBy::Stopped, {});
    EXPECT_FALSE(recording->going());
    const Outcome made = result();
    ASSERT_TRUE(made) << made.error();
    const FakeEncoders::Got got = encoders->last();
    ASSERT_EQ(got.times.size(), 6u);
    for (const auto& [time, expected] : std::views::zip(got.times, std::array{0.0, 0.04, 0.08, 0.2, 0.21, 0.3}))
        EXPECT_NEAR(time, expected, 1e-6);
    EXPECT_NEAR(got.duration, 0.39, 1e-6); // the last one as long as the one before it
    EXPECT_NEAR(made->duration, 0.39, 1e-6);
    EXPECT_EQ(got.plan.channels, 0);
    EXPECT_EQ(got.plan.frameRate, 25);
    EXPECT_EQ(made->path, path());
    EXPECT_EQ(made->format, "mp4");
    EXPECT_EQ(made->width, 32);
    EXPECT_EQ(made->height, 16);
    EXPECT_EQ(made->ended, EndedBy::Stopped);
    EXPECT_EQ(text(path()), "pictures finished");
    EXPECT_EQ(made->size, 17);
    EXPECT_EQ(text(path() + ".partial"), "none");
}

TEST_F(RecorderTest, APictureOfTheFirstOnesTimeOrBeforeItIsLeftOut) {
    ASSERT_TRUE(start(true));
    sound->add(clock + 1, soundBlock * 20, 7); // 0.2 seconds
    const double first = begin(1);
    EXPECT_TRUE(picture(first, 150));
    EXPECT_TRUE(picture(first - 0.5, 160)); // a camera whose clock goes back
    EXPECT_TRUE(picture(first + 0.0005, 170));
    next(first + pictureStep, 180);
    recording->end(EndedBy::Stopped, {});
    ASSERT_TRUE(result());
    const FakeEncoders::Got got = encoders->last();
    EXPECT_EQ(got.grays, (std::vector{100, 180}));
    ASSERT_EQ(got.times.size(), 2u);
    EXPECT_EQ(got.times[0], 0);
    EXPECT_NEAR(got.times[1], pictureStep, 1e-6);
    EXPECT_EQ(got.sound, std::vector<std::int16_t>(soundBlock * 20, 7));
}

TEST_F(RecorderTest, AClickIsHeardAsItIsSeen) {
    ASSERT_TRUE(start(true));
    // The microphone hears from the start, before there are pictures; the click is at 1 second.
    double heard = 0;
    const auto hear = [&](double to) {
        for (; heard < to; heard += 0.01)
            sound->add(clock + heard, soundBlock, heard > 0.9999 ? 9000 : 1);
    };
    constexpr int first = 5;
    hear(first * pictureStep);
    begin(first * pictureStep);
    for (int i = first + 1; i <= 50; ++i) {
        hear(i * pictureStep);
        next(i * pictureStep, i * pictureStep > 0.9999 ? 200 : 50);
    }
    hear(51 * pictureStep + 0.2);
    recording->end(EndedBy::Stopped, {});
    ASSERT_TRUE(result());
    const FakeEncoders::Got got = encoders->last();
    const auto seen = static_cast<std::size_t>(std::ranges::find(got.grays, 200) - got.grays.begin());
    ASSERT_LT(seen, got.times.size());
    EXPECT_NEAR(got.times[seen], 1 - first * pictureStep, 1e-6);
    const auto loud = std::ranges::find(got.sound, 9000) - got.sound.begin();
    EXPECT_NEAR(static_cast<double>(loud) / 48000, got.times[seen], 0.0011);
    EXPECT_NEAR(static_cast<double>(got.sound.size()) / 48000, got.duration, 0.011);
    EXPECT_EQ(std::ranges::count(got.sound, 0), 0) << "silence where there was sound";
}

TEST_F(RecorderTest, MissingSoundIsSilence) {
    ASSERT_TRUE(start(true));
    const double first = begin();
    // Nothing for a second, then sound again.
    for (double time = pictureStep; time < 1; time += pictureStep)
        next(first + time);
    const FakeEncoders::Got quiet = encoders->last();
    EXPECT_GT(quiet.sound.size(), 48000u / 4); // silence was put there on the way
    EXPECT_GE(quiet.leastAhead, -0.55);
    sound->add(clock + first + 1, soundBlock, 7);
    next(first + 1);
    recording->end(EndedBy::Stopped, {});
    ASSERT_TRUE(result());
    const FakeEncoders::Got got = encoders->last();
    EXPECT_NEAR(static_cast<double>(std::ranges::find(got.sound, 7) - got.sound.begin()) / 48000, 1, 0.001);
    EXPECT_NEAR(static_cast<double>(got.sound.size()) / 48000, got.duration, 0.001); // both end together
}

TEST_F(RecorderTest, SoundWaitsForPicturesThatDoNotCome) {
    ASSERT_TRUE(start(true));
    const double first = begin();
    for (int i = 0; i < 330; ++i) // 3.3 seconds
        sound->add(clock + first + i * 0.01, soundBlock, 7);
    std::this_thread::sleep_for(std::chrono::milliseconds{100});
    EXPECT_LT(encoders->last().mostAhead, 0.52);
    next(first + 2.9);
    recording->end(EndedBy::Stopped, {});
    ASSERT_TRUE(result());
    EXPECT_EQ(std::ranges::count(encoders->last().sound, 0), 0) << "none was lost";
    EXPECT_LT(encoders->last().duration, 2.9 + 0.5); // the last picture isn't seen for another 2.9
}

TEST_F(RecorderTest, ASlowEncoderLeavesPicturesOutAndHoldsNothingUp) {
    ASSERT_TRUE(start(true));
    const double first = begin();
    encoders->with([](FakeEncoders& e) { e.manner.stuck = true; });
    const auto before = std::chrono::steady_clock::now();
    for (int i = 1; i <= 200; ++i) {
        sound->add(clock + first + i * pictureStep, soundBlock * 4, 7);
        EXPECT_TRUE(picture(first + i * pictureStep, i % 200));
    }
    EXPECT_LT(std::chrono::steady_clock::now() - before, std::chrono::seconds{2});
    encoders->with([](FakeEncoders& e) { e.manner.stuck = false; });
    ASSERT_TRUE(until([&] { return pictures() >= 1 + picturesWaiting; }));
    std::this_thread::sleep_for(std::chrono::milliseconds{50});
    EXPECT_LE(pictures(), 2 + picturesWaiting); // the first, the one it was stuck with, those that waited
    next(first + 201 * pictureStep);
    recording->end(EndedBy::Stopped, {});
    const Outcome made = result();
    ASSERT_TRUE(made) << made.error();
    EXPECT_NEAR(encoders->last().times.back(), 201 * pictureStep, 1e-6); // each still has its own time
    EXPECT_NEAR(made->duration, encoders->last().duration, 1e-9);
}

TEST_F(RecorderTest, EachEndLeavesAWholeFileAndSaysWhy) {
    for (const EndedBy why : {EndedBy::Stopped, EndedBy::Off, EndedBy::Changed, EndedBy::Lost, EndedBy::Failed}) {
        outcome.reset();
        ASSERT_TRUE(start(false));
        next(begin() + 1);
        recording->end(why, "because");
        recording->end(EndedBy::Stopped, "too late");
        const Outcome made = result();
        ASSERT_TRUE(made) << made.error();
        EXPECT_EQ(made->ended, why);
        EXPECT_EQ(made->message, "because");
        EXPECT_EQ(text(path()), "pictures finished"); // the one before was replaced
        EXPECT_FALSE(tap->frame({}, 0));              // it wants no more
        waitForRecordings(std::chrono::seconds{5});
    }
}

TEST_F(RecorderTest, ACameraOfAnotherSizeEndsIt) {
    ASSERT_TRUE(start(false));
    next(begin() + 1);
    EXPECT_FALSE(picture(10, 100, 64, 32));
    EXPECT_FALSE(recording->going());
    const Outcome made = result();
    ASSERT_TRUE(made) << made.error();
    EXPECT_EQ(made->ended, EndedBy::Changed);
    EXPECT_EQ(made->message, "the camera's pictures have another size now");
    EXPECT_EQ(made->width, 32);
}

TEST_F(RecorderTest, APhoneTurnedMeanwhileKeepsTheTurnAndTheMirroringOfTheStart) {
    rightGray = 200;
    ASSERT_TRUE(start(false, {.mirrored = true}));
    const double first = begin();
    rotation = video::Rotation::Clockwise90;
    next(first + 1);
    EXPECT_TRUE(recording->going());
    recording->end(EndedBy::Stopped, {});
    const Outcome made = result();
    ASSERT_TRUE(made) << made.error();
    EXPECT_EQ(made->width, 32);
    const FakeEncoders::Got got = encoders->last();
    EXPECT_EQ(got.plan.rotation, video::Rotation::None);
    EXPECT_EQ(got.grays, (std::vector{200, 200})); // left and right swapped in both
    EXPECT_EQ(got.graysRight, (std::vector{100, 100}));
}

TEST_F(RecorderTest, AMicrophoneThatGoesEndsItWithTheFile) {
    ASSERT_TRUE(start(true));
    next(begin() + 1);
    sound->fail("the microphone was unplugged");
    const Outcome made = result();
    ASSERT_TRUE(made) << made.error();
    EXPECT_FALSE(recording->going());
    EXPECT_EQ(made->ended, EndedBy::Lost);
    EXPECT_EQ(made->message, "the sound ended: the microphone was unplugged");
    EXPECT_EQ(text(path()), "pictures finished");
}

TEST_F(RecorderTest, AFullFileEndsItWithTheFile) {
    encoders->manner.fullAfter = 3;
    ASSERT_TRUE(start(false));
    const double first = begin();
    next(first + pictureStep);
    EXPECT_TRUE(recording->going());
    next(first + 2 * pictureStep);
    const Outcome made = result();
    ASSERT_TRUE(made) << made.error();
    EXPECT_FALSE(recording->going());
    EXPECT_EQ(made->ended, EndedBy::Failed);
    EXPECT_EQ(made->message, "the file is as large as it can get here");
    EXPECT_EQ(text(path()), "pictures finished");
}

TEST_F(RecorderTest, AMicrophoneThatGoesWithTheCameraIsNotTheReason) {
    for (int tries = 0; tries < 100; ++tries) {
        outcome.reset();
        sound = std::make_shared<FakeSound>();
        ASSERT_TRUE(start(true));
        next(begin() + 1);
        const auto went = std::chrono::steady_clock::now();
        sound->fail("the microphone went off");
        std::this_thread::sleep_for(std::chrono::milliseconds{20});
        recording->end(EndedBy::Off, "in the background");
        const bool together = std::chrono::steady_clock::now() - went < togetherWait;
        const Outcome made = result();
        ASSERT_TRUE(made) << made.error();
        waitForRecordings(std::chrono::seconds{5});
        if (!together) continue; // a busy machine: the camera went later than the recorder waits for it
        EXPECT_EQ(made->ended, EndedBy::Off);
        EXPECT_EQ(made->message, "in the background");
        return;
    }
    FAIL() << "the machine is too busy";
}

TEST_F(RecorderTest, AFailureLeavesNoFile) {
    const auto fails = [&](std::string FakeEncoders::Manner::* how, bool withSound, const std::string& expected) {
        SCOPED_TRACE(expected);
        outcome.reset();
        encoders->with([&](FakeEncoders& e) {
            e.manner = {};
            e.manner.*how = "the disk is full";
            e.manner.cannotRescue = "it is"; // for one that got its pictures
        });
        ASSERT_TRUE(start(withSound));
        // One that fails at the end has to be ended, with a picture.
        const bool atTheEnd = how == &FakeEncoders::Manner::failsToFinish;
        sendUntil([&] { return !recording->going() || (atTheEnd && pictures() > 0); }, true);
        recording->end(EndedBy::Stopped, {});
        const Outcome made = result();
        ASSERT_FALSE(made);
        EXPECT_EQ(made.error(), expected);
        EXPECT_FALSE(recording->going());
        EXPECT_TRUE(encoders->last().closed);
        EXPECT_EQ(text(path()), "none");
        EXPECT_EQ(text(path() + ".partial"), "none");
        waitForRecordings(std::chrono::seconds{5});
    };
    fails(&FakeEncoders::Manner::failsToOpen, false, "the disk is full");
    fails(&FakeEncoders::Manner::failsAtPicture, false, "the disk is full");
    constexpr const char* notEither = "the disk is full; what was recorded before can't be kept: it is";
    fails(&FakeEncoders::Manner::failsAtSound, true, notEither);
    fails(&FakeEncoders::Manner::failsToFinish, false, notEither);
    encoders->manner = {.none = "no encoder here"};
    EXPECT_EQ(recorderUnsupported(), "no encoder here");
    EXPECT_EQ(start(false).error(), "no encoder here");
}

TEST_F(RecorderTest, AnEncoderThatFailsInTheMiddleLeavesWhatItHad) {
    encoders->manner = {.failsAtPicture = "the driver is gone", .failsAfter = 40, .gpu = true};
    ASSERT_TRUE(start(true));
    const double first = begin();
    for (int i = 1; i < 40; ++i) {
        sound->add(clock + first + i * pictureStep, soundBlock * 4, 7);
        next(first + i * pictureStep);
    }
    (void)picture(first + 40 * pictureStep);
    const Outcome made = result();
    ASSERT_TRUE(made) << made.error();
    EXPECT_EQ(made->ended, EndedBy::Failed);
    EXPECT_EQ(made->message, "the driver is gone");
    EXPECT_NEAR(made->duration, 40 * pictureStep, 0.001);
    EXPECT_EQ(made->size, static_cast<std::int64_t>(text(path()).size()));
    EXPECT_EQ(text(path() + ".partial"), "none");
    EXPECT_FALSE(recording->going());
    EXPECT_FALSE(picture(3)); // it wants no more
    const auto got = encoders->last();
    EXPECT_TRUE(got.rescued && got.closed);
    EXPECT_EQ(encoders->got.size(), 1u); // no other encoder can go on with the file
}

TEST_F(RecorderTest, OneThatFailsAtTheEndToo) {
    encoders->manner.failsToFinish = "the driver is gone";
    ASSERT_TRUE(start(false));
    next(begin() + pictureStep);
    recording->end(EndedBy::Stopped, {});
    const Outcome made = result();
    ASSERT_TRUE(made) << made.error();
    EXPECT_EQ(made->ended, EndedBy::Failed); // its last may be missing
    EXPECT_EQ(made->message, "the driver is gone");
    EXPECT_NEAR(made->duration, 2 * pictureStep, 0.001);
}

TEST_F(RecorderTest, AFileThatIsNotWholeIsNotLeft) {
    for (const bool half : {true, false}) {
        SCOPED_TRACE(half);
        outcome.reset();
        encoders->manner = {.failsAtPicture = "the driver is gone", .failsAfter = 1, .rescuesHalf = half};
        if (!half) encoders->manner.cannotRescue = "the disk is full";
        ASSERT_TRUE(start(false));
        (void)picture(begin() + pictureStep);
        EXPECT_EQ(result().error(), std::format("the driver is gone; what was recorded before can't be kept: {}",
                                                half ? "its file isn't whole" : "the disk is full"));
        waitForRecordings(std::chrono::seconds{5});
        EXPECT_TRUE(std::filesystem::is_empty(dir.path()));
    }
}

/// One of the GPU's that fails in the first moment: the one in software begins the file anew, with all that comes.
TEST_F(RecorderTest, AGpuThatFailsAtOnceHandsOverToSoftware) {
    encoders->manner = {.failsAtPicture = "no", .failsAfter = 2, .gpu = true, .softwareWorks = true};
    ASSERT_TRUE(start(true));
    const double first = begin();
    sound->add(clock + first, soundBlock * 20, 7); // to 0.2 s, more than the pictures: the first encoder has it
    next(first + pictureStep);
    ASSERT_TRUE(until([&] { return encoders->last().sound.size() >= soundBlock * 20; }));
    (void)picture(first + 2 * pictureStep); // it fails with this one
    ASSERT_TRUE(until([&] { return encoders->with([](FakeEncoders& e) { return e.got.size(); }) == 2; }));
    EXPECT_TRUE(recording->going());
    for (int i = 3; i < 40; ++i)
        next(first + i * pictureStep, 100 + i);
    recording->end(EndedBy::Stopped, {});
    const Outcome made = result();
    ASSERT_TRUE(made) << made.error();
    EXPECT_EQ(made->ended, EndedBy::Stopped);
    EXPECT_EQ(made->message, "");
    EXPECT_TRUE(encoders->got[0].gpu && encoders->got[0].closed && !encoders->got[0].rescued);
    const auto got = encoders->last();
    EXPECT_FALSE(got.gpu);
    EXPECT_EQ(got.plan.path, encoders->got[0].plan.path);
    ASSERT_EQ(got.times.size(), 37u);
    EXPECT_EQ(got.grays.front(), 103);
    EXPECT_NEAR(made->duration, 37 * pictureStep, 0.001);
    // From its first picture at 0.12 to 0.2 the sound the first one had too.
    EXPECT_EQ(std::ranges::count(got.sound, 7), std::llround((0.2 - 3 * pictureStep) * 48000));
    EXPECT_EQ(got.sound.front(), 7);
}

/// The file's first picture is another then, and what waits may be of its time.
TEST_F(RecorderTest, TheFileBegunAnewHasOnePictureOfAMomentToo) {
    encoders->manner = {.failsAtPicture = "no", .failsAfter = 1, .gpu = true, .softwareWorks = true};
    ASSERT_TRUE(start(false));
    const double first = begin();
    encoders->with([](FakeEncoders& e) { e.manner.stuck = true; });
    EXPECT_TRUE(picture(first + pictureStep)); // it fails with this one, once the others wait
    EXPECT_TRUE(picture(first + 2 * pictureStep, 150));
    EXPECT_TRUE(picture(first + 2 * pictureStep, 160));
    EXPECT_TRUE(picture(first + pictureStep, 170));
    encoders->with([](FakeEncoders& e) { e.manner.stuck = false; });
    ASSERT_TRUE(until([&] { return encoders->with([](FakeEncoders& e) { return e.got.size(); }) == 2; }));
    EXPECT_TRUE(picture(first + 3 * pictureStep, 180));
    recording->end(EndedBy::Stopped, {});
    const Outcome made = result();
    ASSERT_TRUE(made) << made.error();
    EXPECT_EQ(encoders->last().grays, (std::vector{150, 180}));
    EXPECT_NEAR(made->duration, 2 * pictureStep, 1e-6);
}

TEST_F(RecorderTest, WithoutSoftwareEitherItSaysBoth) {
    encoders->manner = {.failsAtPicture = "no", .gpu = true, .softwareFailsToOpen = "none here"};
    ASSERT_TRUE(start(false));
    sendUntilItEnds();
    EXPECT_EQ(result().error(), "no; then, in software: none here");
    EXPECT_TRUE(std::filesystem::is_empty(dir.path()));
}

TEST_F(RecorderTest, ADiskThatGetsFullEndsItWithTheFile) {
    std::atomic<std::uintmax_t> free = 1'000'000'000;
    setFreeSpace([&free] { return free.load(); });
    ASSERT_TRUE(start(false));
    double time = begin();
    free = 5'000'000;
    for (; recording->going() && time < 200; std::this_thread::sleep_for(std::chrono::milliseconds{5}))
        (void)picture(time += pictureStep);
    Outcome made = result();
    ASSERT_TRUE(made) << made.error();
    EXPECT_EQ(made->ended, EndedBy::Failed);
    EXPECT_EQ(made->message, "the disk is full");
    EXPECT_GT(encoders->last().duration, 0); // finished, while there was room
    waitForRecordings(std::chrono::seconds{5});

    outcome.reset();
    ASSERT_TRUE(start(false, {.path = path("b.mp4")}));
    sendUntilItEnds();
    EXPECT_EQ(result().error(), "the file can't be written: the disk is full");
    waitForRecordings(std::chrono::seconds{5});
    setFreeSpace({});
    EXPECT_EQ(text(path("b.mp4") + ".partial"), "none");
}

TEST_F(RecorderTest, AFileThatIsThereStaysWhenTheNewOneFails) {
    std::ofstream{dir.path() / "a.mp4"} << "before";
    encoders->manner.failsToFinish = "no";
    encoders->manner.cannotRescue = "no";
    ASSERT_TRUE(start(false));
    begin();
    recording->end(EndedBy::Stopped, {});
    ASSERT_FALSE(result());
    EXPECT_EQ(text(path()), "before");
}

TEST_F(RecorderTest, AFolderThatIsNotThereIsAnError) {
    ASSERT_TRUE(start(false, {.path = path("no/a.mp4")}));
    sendUntilItEnds();
    EXPECT_EQ(result().error(), "no such folder");
}

TEST_F(RecorderTest, WithoutAPictureThereIsNoFile) {
    ASSERT_TRUE(start(false));
    recording->end(EndedBy::Stopped, {});
    EXPECT_EQ(result().error(), "it was stopped before its first picture");
    waitForRecordings(std::chrono::seconds{5});
    outcome.reset();
    ASSERT_TRUE(start(false));
    recording->end(EndedBy::Lost, "the camera was unplugged");
    EXPECT_EQ(result().error(), "it ended before its first picture: the camera was unplugged");
    EXPECT_TRUE(encoders->got.empty());
}

TEST_F(RecorderTest, OnePictureIsARecording) {
    ASSERT_TRUE(start(false));
    begin();
    recording->end(EndedBy::Stopped, {});
    ASSERT_TRUE(result());
    EXPECT_NEAR(encoders->last().duration, 1.0 / 25, 1e-9);
}

TEST_F(RecorderTest, ACancelledOneLeavesNothingAndSaysNothing) {
    ASSERT_TRUE(start(true));
    next(begin() + 1);
    cancel.request_stop();
    EXPECT_TRUE(until([&] { return !recording->going(); }));
    waitForRecordings(std::chrono::seconds{5});
    EXPECT_FALSE(outcome.has_value());
    EXPECT_EQ(text(path()), "none");
    EXPECT_EQ(text(path() + ".partial"), "none");
}

TEST_F(RecorderTest, TheSameFileTwiceIsRefusedWhileItIsWritten) {
    ASSERT_TRUE(start(false));
    begin();
    const auto again = startRecording({.path = path()}, 25);
    ASSERT_FALSE(again);
    EXPECT_EQ(again.error(), std::format("the recording before to '{}' isn't finished yet", path()));
}

TEST_F(RecorderTest, TheProgramsEndFinishesTheFile) {
    ASSERT_TRUE(start(false));
    next(begin() + 1);
    encoders->with([](FakeEncoders& e) { e.manner.perPicture = std::chrono::milliseconds{20}; });
    for (int i = 0; i < 4; ++i)
        EXPECT_TRUE(picture(20 + i));
    shutdownRecordings();
    EXPECT_EQ(recordingThreads(), 0u);
    const Outcome made = result();
    ASSERT_TRUE(made) << made.error();
    EXPECT_EQ(made->ended, EndedBy::Off);
    EXPECT_EQ(text(path()), "pictures finished");
    EXPECT_EQ(encoders->last().times.size(), 6u); // those that waited are in it
}

// ---- the sound track

namespace {

audio::SoundBlock blockAt(double time, std::initializer_list<std::int16_t> samples) {
    const auto bytes = std::as_bytes(std::span{samples});
    return {.time = time, .frames = samples.size(), .samples = {bytes.begin(), bytes.end()}};
}

} // namespace

TEST(SoundTrackTest, BeginsWithTheRecording) {
    std::vector<std::int16_t> out;
    SoundTrack track{10, 1};
    track.add(blockAt(10 - 5.0 / 48000, {1, 2, 3, 4}), out); // over before it
    EXPECT_TRUE(out.empty());
    track.add(blockAt(10 - 2.0 / 48000, {5, 6, 7, 8}), out);
    EXPECT_EQ(out, (std::vector<std::int16_t>{7, 8}));
    std::vector<std::int16_t> late;
    SoundTrack other{10, 1};
    other.add(blockAt(10 + 3.0 / 48000, {5, 6}), late);
    EXPECT_EQ(late, (std::vector<std::int16_t>{0, 0, 0, 5, 6}));
}

TEST(SoundTrackTest, FollowsAClockThatIsOff) {
    for (const double rate : {47990.0, 48010.0}) { // a sound card's, for 20 seconds
        std::vector<std::int16_t> out;
        SoundTrack track{0, 1};
        for (int i = 0; i < 2000; ++i) {
            audio::SoundBlock block{.time = i * 480 / rate, .frames = 480};
            block.samples.resize(960);
            track.add(block, out);
            ASSERT_NEAR(track.until(), (i + 1) * 480 / rate, 0.0025);
        }
        EXPECT_EQ(track.until(), static_cast<double>(out.size()) / 48000);
    }
}

TEST(SoundTrackTest, AGapIsSilenceAndWhatCameTwiceIsLeftOut) {
    std::vector<std::int16_t> out;
    SoundTrack track{0, 2};
    track.add(blockAt(0, {1, 2}), out);
    track.add(blockAt(0.1, {3, 4}), out);
    ASSERT_EQ(out.size(), 2u * 4801);
    EXPECT_EQ(out[2], 0);
    EXPECT_EQ(out[9600], 3);
    track.add(blockAt(0.01, {5, 6}), out);
    EXPECT_EQ(out.size(), 2u * 4801);
    track.silenceUntil(0.2, out);
    EXPECT_EQ(out.size(), 2u * 9600);
    track.silenceUntil(0.1, out);
    EXPECT_EQ(out.size(), 2u * 9600);
}

// ---- pictures for an encoder

TEST(EncoderPictureTest, EachLayoutAndColorIsTheSamePicture) {
    using video::ColorMatrix;
    for (const RawLayout layout : {RawLayout::Nv12, RawLayout::I420, RawLayout::Yv12, RawLayout::Yuy2, RawLayout::Rgba})
        for (const int height : {16, 720}) { // BT.601 and BT.709
            SCOPED_TRACE(std::format("layout {}, {} rows", std::to_underlying(layout), height));
            const test::Picture p = test::twoColors(layout, 32, height, 8);
            const auto frame = frameOf({.time = 3,
                                        .width = 32,
                                        .height = height,
                                        .layout = layout,
                                        .bytes = std::as_bytes(std::span{p.bytes}),
                                        .stride = p.stride,
                                        .color = {.matrix = ColorMatrix::Bt601, .fullRange = true}});
            ASSERT_TRUE(frame) << frame.error();
            const auto made = toNv12(*frame, false);
            ASSERT_TRUE(made);
            EXPECT_EQ(made->time, 3);
            EXPECT_EQ(made->layout, video::PixelLayout::Nv12);
            EXPECT_EQ(made->color.matrix, height == 720 ? ColorMatrix::Bt709 : ColorMatrix::Bt601);
            EXPECT_FALSE(made->color.fullRange);
            EXPECT_EQ(test::unlikeTwoColors(video::planesOf(*made), 5), "");
            const auto swapped = toNv12(*frame, true);
            const auto back = toNv12(video::planesOf(*swapped), true);
            EXPECT_NE(test::unlikeTwoColors(video::planesOf(*swapped), 5), "");
            EXPECT_EQ(back->pixels, made->pixels);
        }
}

TEST(EncoderPictureTest, ZoomedItIsItsMiddle) {
    // Brighter to the right and down, U to the right, V down: what is seen at a place tells where it is from.
    constexpr int width = 96;
    constexpr int height = 64;
    std::vector<std::uint8_t> luma;
    std::vector<std::uint8_t> chroma;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            luma.push_back(static_cast<std::uint8_t>(20 + x + y));
    for (int y = 0; y < height / 2; ++y)
        for (int x = 0; x < width / 2; ++x)
            chroma.insert(chroma.end(), {static_cast<std::uint8_t>(60 + 2 * x), static_cast<std::uint8_t>(60 + 2 * y)});
    const video::Frame frame{.time = 5,
                             .width = width,
                             .height = height,
                             .planes = {{{luma.data(), width}, {chroma.data(), width}}},
                             .color = {.matrix = video::ColorMatrix::Bt601},
                             .rotation = video::Rotation::Clockwise90};
    const auto whole = toNv12(frame, false);
    ASSERT_TRUE(whole);
    EXPECT_EQ(zoomedNv12(*whole, 1).pixels, whole->pixels);
    for (const double zoom : {1.01, 1.5, 2.0, 4.0}) {
        SCOPED_TRACE(zoom);
        const video::StoredFrame made = zoomedNv12(*whole, zoom);
        EXPECT_EQ(made.time, 5);
        EXPECT_EQ(made.rotation, video::Rotation::Clockwise90);
        EXPECT_EQ(made.color, whole->color);
        ASSERT_EQ(made.pixels.size(), whole->pixels.size());
        const auto from = [zoom](int at, int size) { return size / 2.0 + (at + 0.5 - size / 2.0) / zoom - 0.5; };
        for (int y = 0; y < height; y += 7)
            for (int x = 0; x < width; x += 5)
                EXPECT_NEAR(made.pixels[static_cast<std::size_t>(y * width + x)], 20 + from(x, width) + from(y, height),
                            1.01);
        for (int y = 0; y < height / 2; y += 3)
            for (int x = 0; x < width / 2; x += 3) {
                const auto at = static_cast<std::size_t>((height + y) * width + x * 2);
                EXPECT_NEAR(made.pixels[at], 60 + 2 * from(x, width / 2), 1.01);
                EXPECT_NEAR(made.pixels[at + 1], 60 + 2 * from(y, height / 2), 1.01);
            }
    }
}

TEST(EncoderPictureTest, AnOddSideLosesItsLast) {
    std::vector<std::uint8_t> luma(35);
    std::iota(luma.begin(), luma.end(), std::uint8_t{20});
    const std::vector<std::uint8_t> chroma(24, 128);
    video::Frame frame{.width = 7,
                       .height = 5,
                       .planes = {{{luma.data(), 7}, {chroma.data(), 8}}},
                       .color = {.matrix = video::ColorMatrix::Bt601}};
    const auto made = toNv12(frame, false);
    ASSERT_TRUE(made);
    EXPECT_EQ(made->width, 6);
    EXPECT_EQ(made->height, 4);
    EXPECT_EQ(made->pixels.size(), 36u);
    EXPECT_EQ(made->pixels[6], 27); // the second row's first
    // Seen upright it is turned by a quarter: left and right are its top and bottom.
    frame.rotation = video::Rotation::Clockwise90;
    const auto turned = toNv12(frame, true);
    EXPECT_EQ(turned->pixels[0], 41);
    EXPECT_EQ(turned->pixels[18], 20);
    EXPECT_FALSE(toNv12({.width = 1, .height = 5, .planes = {{{luma.data(), 7}, {chroma.data(), 8}}}}, false));
    EXPECT_FALSE(toNv12({.width = 4, .height = 4}, false));
}

TEST(BitRatesTest, FollowTheSizeAndTheRate) {
    EXPECT_NEAR(bitRates(Quality::Medium, 1280, 720, 30).video, 3'870'720, 1);
    EXPECT_NEAR(bitRates(Quality::Low, 1280, 720, 30).video, 1'935'360, 1);
    EXPECT_NEAR(bitRates(Quality::High, 1920, 1080, 60).video, 34'836'480, 1);
    EXPECT_EQ(bitRates(Quality::Low, 160, 120, 15).video, 100'000); // the least
    EXPECT_EQ(bitRates(2.5e6, 1280, 720, 30).video, 2'500'000);
    EXPECT_EQ(bitRates(2.5e6, 1280, 720, 30).sound, 128'000);
    EXPECT_EQ(bitRates(Quality::Low, 1280, 720, 30).sound, 96'000);
    EXPECT_TRUE(isRecordingPath("C:/a/b.MP4"));
    EXPECT_FALSE(isRecordingPath(".mp4"));
    EXPECT_FALSE(isRecordingPath("a.mov"));
    EXPECT_FALSE(isRecordingPath(std::string_view{"a\0.mp4", 6}));
}
