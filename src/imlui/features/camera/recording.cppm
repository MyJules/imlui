// A recording of a camera as the camera sees it: what is asked for (RecordingPlan), what goes on (Recording), what
// comes of it (RecordedVideo), and what takes a camera's frames for it (FrameTap). Declarations alone, which cost a
// preview nothing: what records is the recording feature (imlui.features.recording), which an app names in its
// FEATURES. It goes by a Stream's two shapes (imlui.features.camera.backend):
//  * a camera whose frames are in the app's memory gives them to a FrameTap, the feature's recorder;
//  * one whose frames never are (a browser's) makes a Recording of its own, of the system's streams.
export module imlui.features.camera.recording;

import std;

import imlui.features.audio.capture;
import imlui.features.video.frame;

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

/// What wants a camera's frames besides the screen. Called on the camera's thread.
class FrameTap {
public:
    FrameTap() = default;
    virtual ~FrameTap() = default;
    FrameTap(const FrameTap&) = delete;
    FrameTap& operator=(const FrameTap&) = delete;

    /// A frame that came at `now` (audio::captureNow()); copied before this returns. False: it wants no more.
    [[nodiscard]] virtual bool frame(const video::Frame& frame, double now) = 0;
};

} // namespace imlui::camera
