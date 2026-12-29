// What a feature that records takes sound from, without knowing the one that has it: the microphone feature is linked
// only when an app names it, so it says here how a microphone is turned on for a recording (setSoundCapturer(), as the
// program starts), and the recording feature looks whether anybody did (soundCapturer()).
export module imlui.features.audio.capture;

import std;

export namespace imlui::audio {

/// A piece of captured sound, of a length the device chose (about 10 ms).
struct SoundBlock {
    /// When its first frame was heard: seconds on captureNow()'s clock (imlui.features.audio.capture_clock). As near as
    /// the system lets it be known: later by what the device itself takes to hand sound over.
    double time = 0;
    /// The number of its first frame, 0 for the first one the reader got. It goes on where the block before ended, or
    /// further: then as much is missing, left out by a reader that was too slow, or by the device (which is noticed up
    /// to a second after it).
    std::uint64_t frame = 0;
    std::size_t frames = 0;
    std::vector<std::byte> samples{};
};

/// Captured sound for a recorder's thread: 16 bits a sample, interleaved, mixRate (48000) frames a second.
class SoundFeed {
public:
    SoundFeed() = default;
    virtual ~SoundFeed() = default;
    SoundFeed(const SoundFeed&) = delete;
    SoundFeed& operator=(const SoundFeed&) = delete;

    /// The next block, waited for as long as `wait`; none came: nullopt. The message once there won't be any more.
    [[nodiscard]] virtual std::expected<std::optional<SoundBlock>, std::string>
    read(std::chrono::milliseconds wait) = 0;
};

/// A microphone that is on for a recording, or about to be: it asks the user for the permission itself. Its destructor
/// lets go of the microphone. Main thread.
class SoundCapture {
public:
    enum class Status {
        Asking,   ///< the user is being asked for the permission
        Starting, ///< no sound yet
        Running,
        Failed, ///< `message`; it stays so
    };
    struct State {
        Status status = Status::Starting;
        int channels = 0; ///< the device's, once Running
        int stream = 0;   ///< a browser's, once Running: its MediaStream's in $imluiSoundStreams (web/streams.lib.js)
        std::string message{};
    };

    SoundCapture() = default;
    virtual ~SoundCapture() = default;
    SoundCapture(const SoundCapture&) = delete;
    SoundCapture& operator=(const SoundCapture&) = delete;

    /// Goes on with what it waits for: to be called in each frame until it is Running or Failed.
    [[nodiscard]] virtual State state() = 0;
    /// Its sound from now on, 1 or 2 channels, once it is Running.
    [[nodiscard]] virtual std::shared_ptr<SoundFeed> listen(int channels) = 0;
};

/// Turns on the microphone that `device` names, in the words of a Microphone's `device`.
using SoundCapturer = std::unique_ptr<SoundCapture> (*)(const std::string& device);

/// Main thread, or before main().
void setSoundCapturer(SoundCapturer capturer);
/// Null: the program links nothing that captures sound.
[[nodiscard]] SoundCapturer soundCapturer();

} // namespace imlui::audio

module :private;

namespace imlui::audio {

namespace {

constinit SoundCapturer linkedCapturer = nullptr;

} // namespace

void setSoundCapturer(SoundCapturer capturer) { linkedCapturer = capturer; }

SoundCapturer soundCapturer() { return linkedCapturer; }

} // namespace imlui::audio
