// What writes a recording's file: a platform's encoders and its muxer (imlui.features.recording.platform_encoder), or a
// test's. The recorder (imlui.features.recording.recorder) runs one on a thread of its own and does the rest: the
// clock, what is left out when the encoder is slow, silence where sound is missing, the file's name.
export module imlui.features.recording.encoder;

import std;

import imlui.features.video.frame;

export namespace imlui::recording {

/// The file to write: MP4, H.264 and AAC.
struct EncoderPlan {
    std::filesystem::path path{}; ///< made anew; its name doesn't end in .mp4
    int width = 0;                ///< of the pictures as they come, even
    int height = 0;
    double frameRate = 0; ///< about, for the encoder to plan by: each picture has its own time
    video::ColorSpec color{};
    video::Rotation rotation = video::Rotation::None; ///< to be said in the file: the pictures come unturned
    int videoBits = 0;                                ///< a second
    int channels = 0;                                 ///< of the sound: 1 or 2, 48000 a second; 0: there is none
    int soundBits = 0;                                ///< a second
};

/// Used and destroyed on the recording's thread. After an error nothing but rescue() and the destructor is called.
class Encoder {
public:
    Encoder() = default;
    /// Without a finish() or a rescue() before it: the file is closed as it is, and the recorder removes it.
    virtual ~Encoder() = default;
    Encoder(const Encoder&) = delete;
    Encoder& operator=(const Encoder&) = delete;

    /// Once, first. It may take its time: the recording begins after it.
    [[nodiscard]] virtual std::expected<void, std::string> open(const EncoderPlan& plan) = 0;
    /// A picture, NV12, copied or encoded before this returns. Its `time` is seconds from the recording's start: 0 for
    /// the first, then growing, by at least a millisecond. It may wait for the encoder, not longer: pictures that come
    /// meanwhile are left out.
    [[nodiscard]] virtual std::expected<void, std::string> picture(const video::Frame& picture) = 0;
    /// Sound, interleaved, that follows the sound before without a gap, the first at 0. It is never more than
    /// about half a second ahead of the pictures, or behind them.
    [[nodiscard]] virtual std::expected<void, std::string> sound(std::span<const std::int16_t> samples) = 0;
    /// All is there; the last picture is to be seen until `duration`. Afterwards the file is whole.
    [[nodiscard]] virtual std::expected<void, std::string> finish(double duration) = 0;
    /// After an error of picture(), sound() or finish(), once: closes the file with what reached it before, sound and
    /// pictures as far as each came. The recorder looks whether it is whole, and how long.
    [[nodiscard]] virtual std::expected<void, std::string> rescue() = 0;
    /// Whether the GPU encodes the pictures, once it is open: another encoder, in software, may do where it fails.
    [[nodiscard]] virtual bool onGpu() const { return false; }
    /// The file gets no larger: the recording ends with what is in it. The few pictures that wait still come.
    [[nodiscard]] virtual bool full() const { return false; }
};

} // namespace imlui::recording
