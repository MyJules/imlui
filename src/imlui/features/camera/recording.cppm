// A recording of a camera as the camera sees it: what is asked for (RecordingPlan), what goes on (Recording), what
// comes of it (RecordedVideo), and what takes a camera's frames for it (FrameTap). Declarations, which cost a
// preview next to nothing: what records is the recording feature (imlui.features.recording), which an app names in its
// FEATURES. It goes by a Stream's two shapes (imlui.features.camera.backend):
//  * a camera whose frames are in the app's memory gives them to a FrameTap, the feature's recorder;
//  * one whose frames never are (a browser's) has the system record its stream, by the feature's StreamRecorder.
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
    Failed,  ///< the recording itself couldn't go on: its encoder failed, the disk is full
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
    double zoom = 1; ///< Recording::setZoom()'s, as it begins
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
    /// From now on the middle of the pictures alone, 1 / zoom of each side, in the size of the whole: what the camera
    /// doesn't zoom by itself.
    virtual void setZoom(double zoom) = 0;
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

/// A stream the system keeps to itself, and what its pictures are when a recording begins.
struct RecordedStream {
    int number = 0; ///< a browser's: the camera's in $imluiCamera (web/camera.lib.js)
    int width = 0;
    int height = 0;
    double frameRate = 0; ///< 0: the camera doesn't say
    bool zooms = false;   ///< the camera does by itself: Recording::setZoom() stays 1
};
/// What has the system record such a stream.
struct StreamRecorder {
    std::string (*cannotRecord)(); ///< Stream::cannotRecord()
    std::expected<std::shared_ptr<Recording>, std::string> (*record)(const RecordedStream& stream, RecordingPlan plan);
};

/// The recording feature's, set when the app gets its window, so that a camera whose stream records itself doesn't know
/// that feature. Main thread.
void setStreamRecorder(const StreamRecorder* recorder);
/// Null: the program links nothing that records.
[[nodiscard]] const StreamRecorder* streamRecorder();

} // namespace imlui::camera

module :private;

namespace imlui::camera {

namespace {

constinit const StreamRecorder* linkedRecorder = nullptr;

} // namespace

void setStreamRecorder(const StreamRecorder* recorder) { linkedRecorder = recorder; }

const StreamRecorder* streamRecorder() { return linkedRecorder; }

} // namespace imlui::camera
