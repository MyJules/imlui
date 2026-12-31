// RecordingTrouble: has an app's recordings fail (Camera:record()), for its tests of what it does then: the encoder
// breaks, the disk is full. A singleton for the UI tests' setUp, as MadeUpCameras is, or an object in a test program
// (docs/ui-tests.md, "Recordings that fail"). Everything else is real, the platform's encoder and the file it leaves.
// In the target imlui::testing_recording, which brings the recording feature: a test links it, the app it tests
// doesn't.
export module imlui.testing.recording_trouble;

import std;

import imlui.features.audio.mix_format;
import imlui.features.recording.encoder;
import imlui.features.recording.platform_encoder;
import imlui.features.recording.recorder;
import imlui.features.video.frame;
import imlui.types.script_object;
import imlui.types.type_builder;

export namespace imlui::testing {

/// What goes wrong with the program's recordings while there is one of these: nothing at first, whatever the real disk
/// has room for. The last one made counts. Main thread; made before the app records.
class RecordingTrouble final : public ScriptObject {
public:
    static void declare(TypeBuilder<RecordingTrouble>& type);

    RecordingTrouble();
    ~RecordingTrouble() override;

    /// Until it is false again, encoders fail with "the encoder failed": a recording that goes on ends "failed" at its
    /// next picture, its file whole with everything before; one without a picture yet, or that begins now, leaves no
    /// file, and its future fails.
    void setEncoderBroken(bool broken);
    /// The same of the disk, "the disk is full", which a recording that goes on notices within a second or so.
    void setDiskFull(bool full);
};

} // namespace imlui::testing

module :private;

namespace imlui::testing {

namespace {

using Done = std::expected<void, std::string>;

/// The last made. A test's may be made before the last test's is gone.
const RecordingTrouble* current = nullptr;

// Read by the recordings' threads, which may outlive the object.
std::atomic<bool> encoderBroken = false;
std::atomic<bool> diskFull = false;

/// The platform's, until it is said to be broken.
class BreakableEncoder final : public recording::Encoder {
public:
    explicit BreakableEncoder(std::unique_ptr<recording::Encoder> encoder) : m_encoder{std::move(encoder)} {}

    Done open(const recording::EncoderPlan& plan) override {
        m_channels = plan.channels;
        m_step = 1 / plan.frameRate;
        return works().and_then([&] { return m_encoder->open(plan); });
    }
    Done picture(const video::Frame& picture) override {
        return works().and_then([&] { return m_encoder->picture(picture); }).transform([&] {
            m_until = picture.time + m_step;
        });
    }
    Done sound(std::span<const std::int16_t> samples) override {
        return works().and_then([&] { return m_encoder->sound(samples); }).transform([&] {
            m_soundFrames += samples.size() / static_cast<std::size_t>(m_channels);
        });
    }
    Done finish(double duration) override {
        return works().and_then([&] { return m_encoder->finish(duration); });
    }
    /// The encoder below works still, so it finishes the file with all it got: how much a broken one still held would
    /// be another on each machine.
    Done rescue() override {
        if (!m_broken) return m_encoder->rescue();
        return m_encoder->finish(std::max(m_until, static_cast<double>(m_soundFrames) / audio::mixRate));
    }
    /// Not once it is broken: the recorder would go on with the one in software.
    [[nodiscard]] bool onGpu() const override { return !m_broken && m_encoder->onGpu(); }
    [[nodiscard]] bool full() const override { return m_encoder->full(); }

private:
    Done works() {
        m_broken = encoderBroken;
        if (m_broken) return std::unexpected{std::string{"the encoder failed"}};
        return {};
    }

    std::unique_ptr<recording::Encoder> m_encoder;
    bool m_broken = false; ///< the last call failed for it
    int m_channels = 0;
    double m_step = 0;  ///< from a picture to the next, about (seconds)
    double m_until = 0; ///< the end of the last picture
    std::size_t m_soundFrames = 0;
};

recording::MadeEncoder breakable(recording::PlatformEncoderOptions options) {
    return recording::platformEncoder(options).transform([](std::unique_ptr<recording::Encoder> encoder) {
        return std::unique_ptr<recording::Encoder>{std::make_unique<BreakableEncoder>(std::move(encoder))};
    });
}

std::uintmax_t freeSpace() { return diskFull ? 0 : std::numeric_limits<std::uintmax_t>::max(); }

/// The recorder's hooks aren't to change under a recording that is still being finished.
void waitForEnded() { recording::waitForRecordings(std::chrono::seconds{10}); }

} // namespace

void RecordingTrouble::declare(TypeBuilder<RecordingTrouble>& type) {
    type.method("setEncoderBroken", &RecordingTrouble::setEncoderBroken, {"broken"})
        .method("setDiskFull", &RecordingTrouble::setDiskFull, {"full"});
}

RecordingTrouble::RecordingTrouble() {
    encoderBroken = false;
    diskFull = false;
    if (!std::exchange(current, this)) {
        waitForEnded();
        recording::setEncoderMaker(&breakable);
        recording::setFreeSpace(&freeSpace);
    }
}

RecordingTrouble::~RecordingTrouble() {
    if (current != this) return;
    current = nullptr;
    encoderBroken = false;
    diskFull = false;
    waitForEnded();
    recording::setEncoderMaker({});
    recording::setFreeSpace({});
}

void RecordingTrouble::setEncoderBroken(bool broken) {
    if (current == this) encoderBroken = broken;
}

void RecordingTrouble::setDiskFull(bool full) {
    if (current == this) diskFull = full;
}

} // namespace imlui::testing
