// A recording of a camera, whoever makes it: what the Camera element asks for (RecordingPlan), what goes on
// (Recording) and what comes of it (RecordedVideo). Two shapes are behind it (imlui.features.camera.backend,
// Stream::record()):
//  * a camera whose frames are in the app's memory: imlui.features.camera.recorder takes them and the microphone's
//  sound
//    to the platform's Encoder (imlui.features.camera.encoder);
//  * one whose frames never are (a browser's): its Stream makes a Recording of its own, of the system's streams.
export module imlui.features.camera.recording;

import std;

import imlui.features.audio.capture;

export namespace imlui::camera {

/// How a recording came to its end. The file is whole after each of them.
enum class EndedBy {
    Stopped, ///< the app wanted it
    Off,     ///< the camera went off: not seen, not active, the app in the background
    Changed, ///< the camera's pictures became others: another camera, another size
    Lost,    ///< the camera or the microphone failed or was unplugged
};

/// `quality` in words.
enum class Quality { Low, Medium, High };
/// Or in bits a second, of the pictures.
using QualityChoice = std::variant<Quality, double>;

/// Bits a second.
struct BitRates {
    int video = 0;
    int sound = 0;
};
[[nodiscard]] BitRates bitRates(const QualityChoice& quality, int width, int height, double frameRate);

/// A finished recording.
struct RecordedVideo {
    std::string path{};    ///< where it is
    std::string format{};  ///< "mp4"; a browser may write another ("webm")
    double duration = 0;   ///< seconds
    std::int64_t size = 0; ///< bytes
    int width = 0;         ///< upright
    int height = 0;
    EndedBy ended = EndedBy::Stopped;
    std::string message{}; ///< why, unless the app stopped it
};

struct RecordingPlan {
    std::string path{}; ///< UTF-8, ends in .mp4
    bool mirrored = false;
    QualityChoice quality = Quality::Medium;
    /// The microphone, which is Running; null: no sound. The recording lets go of it.
    std::shared_ptr<audio::SoundCapture> sound{};
    /// Stopped: nobody wants the recording any more, and no file is to be left of it.
    std::stop_token cancelled{};
    /// Called once, on any thread, with what became of it, or the message when there is no file. Not after `cancelled`.
    std::function<void(std::expected<RecordedVideo, std::string>)> finished{};
};

/// A recording that goes on, or ended a moment ago. Main thread. Its file is finished after end(), without anyone
/// waiting for it.
class Recording {
public:
    Recording() = default;
    /// It was ended before.
    virtual ~Recording() = default;
    Recording(const Recording&) = delete;
    Recording& operator=(const Recording&) = delete;

    /// Nothing more goes into it. The first call counts, or the end it found itself.
    virtual void end(EndedBy why, std::string message) = 0;
    /// It hasn't ended. A change asks for a frame.
    [[nodiscard]] virtual bool going() const = 0;
    /// Seconds recorded so far; 0 until the first picture is in it.
    [[nodiscard]] virtual double time() const = 0;
};

/// Whether `path` can be a recording's: it ends in .mp4, in any case.
[[nodiscard]] bool isRecordingPath(std::string_view path);

} // namespace imlui::camera

module :private;

namespace imlui::camera {

namespace {

/// Bits for a pixel of a picture, in H.264: medium is about what phones and webcams' own apps write (1280 x 720 at 30
/// a second: 4 million a second).
constexpr double bitsOfPixel(Quality quality) {
    switch (quality) {
    case Quality::Low: return 0.07;
    case Quality::Medium: break;
    case Quality::High: return 0.28;
    }
    return 0.14;
}
constexpr double fewestBits = 100'000;
constexpr double mostBits = 100'000'000;

/// AAC's, of those every encoder has.
constexpr int soundBits(Quality quality) {
    switch (quality) {
    case Quality::Low: return 96'000;
    case Quality::Medium: break;
    case Quality::High: return 192'000;
    }
    return 128'000;
}

} // namespace

BitRates bitRates(const QualityChoice& quality, int width, int height, double frameRate) {
    const auto held = [](double bits) { return static_cast<int>(std::clamp(bits, fewestBits, mostBits)); };
    if (const double* const bits = std::get_if<double>(&quality))
        return {.video = held(*bits), .sound = soundBits(Quality::Medium)};
    const Quality word = std::get<Quality>(quality);
    return {.video = held(bitsOfPixel(word) * width * height * frameRate), .sound = soundBits(word)};
}

bool isRecordingPath(std::string_view path) {
    constexpr std::string_view extension = ".mp4";
    if (path.size() <= extension.size() || path.contains('\0')) return false;
    return std::ranges::equal(path.substr(path.size() - extension.size()), extension, {},
                              [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
}

} // namespace imlui::camera
