// What the Camera element needs of a system's cameras: a list of them that follows what is plugged in, and pictures
// from one of them. A Backend is chosen when the app gets its window (backends/gui.cppm), or by a test
// (imlui.features.camera.cameras, setBackend()).
//
// Two ways to write one, by what the system has:
//  * calls that block (Windows, Linux, Android, the tests' made-up camera): a Driver, which
//    imlui.features.camera.driver_backend runs on threads of its own;
//  * callbacks alone, or a picture that isn't in the app's memory (a browser): a Backend itself. Its Stream is a
//    FrameStream (imlui.features.camera.frame_stream) where frames come in memory, whose sink takes them on any thread,
//    or one of its own.
export module imlui.features.camera.backend;

import std;

import imlui.features.camera.frame_receiver;
import imlui.features.camera.recording;
import imlui.features.video.picture;
import imlui.features.video.picture_draw;

export namespace imlui::camera {

/// Where a camera looks: of a phone, from its screen or its back.
enum class Facing { Unknown, Front, Back };

/// A size and a rate a camera can give, as it gives them: a phone's are wider than high however it is held.
struct Format {
    int width = 0;
    int height = 0;
    double frameRate = 0; ///< pictures a second

    bool operator==(const Format&) const = default;
};

struct Device {
    std::string id{};   ///< the system's; the same the next time the app runs, as long as the system says so
    std::string name{}; ///< for the user to read; may be empty
    Facing facing = Facing::Unknown;
    std::vector<Format> formats{}; ///< each once, by size, then rate; empty where the system doesn't tell
    bool stills = false; ///< it may take photos of its own, larger than its pictures, when it is opened for them

    bool operator==(const Device&) const = default;
};

/// What an element asks of a camera. A wish: the camera gives what is nearest (imlui.features.camera.formats).
struct Wish {
    int width = 0; ///< 0, as `height`: any
    int height = 0;
    double frameRate = 0; ///< 0: any
    bool stills = false;  ///< also photos of its own, as large as it has them (Abilities::stills)

    bool operator==(const Wish&) const = default;
};

/// Why a camera gives no pictures.
enum class Problem {
    Failed,    ///< none of the others
    Busy,      ///< another app has it
    Unplugged, ///< it was there and is gone
    Denied,    ///< the user or the system's settings don't allow it
};
struct Failure {
    Problem problem = Problem::Failed;
    std::string message{};
};

/// What a camera can do besides giving pictures. A camera that says nothing of it can do nothing of it.
struct Abilities {
    double minZoom = 1; ///< by itself; both 1: it doesn't zoom. Below 1: it sees more than at 1, by a wider lens
    double maxZoom = 1;
    bool light = false; ///< it has one, for the picture
    bool focus = false; ///< on a point of the picture
    bool meter = false; ///< and measures the light at one
    double minExposure = 0; ///< EV, at most 0; both 0: its pictures can't be made brighter or darker
    double maxExposure = 0;
    bool stills = false; ///< it was opened for photos of its own and takes them, larger than its pictures

    bool operator==(const Abilities&) const = default;
};
/// A point of a picture, in shares of its sides.
struct PicturePoint {
    float x = 0;
    float y = 0;

    bool operator==(const PicturePoint&) const = default;
};
/// How a camera that is on is to be from now on: nothing here turns it off and on again.
struct Controls {
    double zoom = 1; ///< within its Abilities
    bool light = false;
    /// Where to focus and to measure the light, whichever of the two it can; none: it does both by itself.
    std::optional<PicturePoint> focus{};
    int focusing = 0;                    ///< another number: focus again, though the point is the same
    double exposure = 0; ///< EV brighter (or darker) than it would choose, within its Abilities; it takes its nearest

    bool operator==(const Controls&) const = default;
};
/// What a camera says of the light in a picture.
struct Exposure {
    bool dark = false; ///< too little without its own light
    bool lit = false;  ///< its own is on, and it has got used to that
};

/// A photo the camera took itself.
struct Still {
    /// A JPEG, upright once the orientation in its EXIF data is followed, of all that the camera sees with its zoom, so
    /// in other proportions than its pictures.
    std::vector<std::byte> file;
    std::chrono::system_clock::time_point takenAt; ///< when it was exposed: the file may come a while after
};
/// What comes of one, or why there is none. Called once on any thread, or destroyed uncalled when the camera goes off
/// first.
using StillTaken = std::function<void(std::expected<Still, std::string>)>;

/// A camera that is on, or about to be. Its destructor turns it off, without waiting for that. Main thread.
class Stream {
public:
    enum class Status {
        Asking,   ///< the system asks the user (a browser does when a camera is opened)
        Starting, ///< no picture yet
        Running,
        Failed, ///< `failure`; it stays so
    };
    struct State {
        Status status = Status::Starting;
        int width = 0; ///< of its pictures, upright; 0 before the first
        int height = 0;
        double frameRate = 0; ///< as the camera says; 0: it doesn't
        Failure failure{};
        /// The camera's Device::id where it turned out to be another than the one opened (a browser tells the ids only
        /// once its user allowed a camera): from when watch()'s list has it. Empty: the one opened.
        std::string device{};
        Abilities abilities{}; ///< from Running on
        Exposure exposure{};   ///< of the picture capture() gives
    };

    Stream() = default;
    virtual ~Stream() = default;
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;

    /// A change of it asks for a frame (requestFrame()).
    [[nodiscard]] virtual State state() const = 0;
    /// The newest picture, to draw in this frame. Called once in a frame that shows it. `maxTextureSize`: the longest
    /// side of the renderer's textures, 0: not known.
    virtual video::MovingPicture present(int maxTextureSize) = 0;
    /// A copy of the picture shown, whole and as the camera saw it (not mirrored); once Running there is one, though
    /// none was shown yet. Else why there is none.
    [[nodiscard]] virtual std::expected<video::ShownPicture, std::string> capture() const = 0;
    /// From Running on, whenever they change, and only what its Abilities have. The point is of the picture shown,
    /// upright and not mirrored.
    virtual void control(const Controls& /*controls*/) {}
    /// Has the camera take a photo of its own, by its Controls, the pictures going on; with Abilities::stills alone.
    /// `flash`: with its flash, which it works out first; with Abilities::light alone.
    virtual void takeStill(bool /*flash*/, StillTaken /*taken*/) {}

    // ---- for the recording feature (imlui.features.recording), which takes the one way or the other. A recording
    // doesn't keep the camera on: who turns it off ends the recording first (imlui.features.camera.cameras).

    /// Whether its frames come in the app's memory: a FrameStream's do, for the feature's recorder to take.
    [[nodiscard]] virtual bool tappable() const { return false; }
    /// Where they do: also gives each picture from now on to `tap`, on the camera's thread, until it wants no more.
    virtual void tap(std::shared_ptr<FrameTap> /*tap*/) {}
    /// Where they don't (a browser's), the system records. Why it can't; empty: it can. Asked before the user is asked
    /// for the microphone.
    [[nodiscard]] virtual std::string cannotRecord() const { return "recording isn't supported on this platform yet"; }
    /// Starts to, once the stream is Running.
    [[nodiscard]] virtual std::expected<std::shared_ptr<Recording>, std::string> record(RecordingPlan /*plan*/) {
        return std::unexpected{cannotRecord()};
    }

    // ---- for a FrameListener (imlui.features.camera.frame_listener), on every platform

    /// Gives `tap` the pictures it wants from now on, once Running, until it is over(); drops it when the stream goes.
    virtual void listen(std::shared_ptr<PictureTap> /*tap*/) {}
};

/// A system's cameras. Main thread.
class Backend {
public:
    Backend() = default;
    virtual ~Backend() = default;
    Backend(const Backend&) = delete;
    Backend& operator=(const Backend&) = delete;

    /// Why there never are cameras here; empty: there may be.
    [[nodiscard]] virtual std::string unsupported() const { return {}; }
    /// Starts to look for cameras, without turning one on. `found` is called on the main thread with all there are once
    /// they are known, and again whenever they changed (one plugged in or out, names a browser tells once allowed).
    /// Called once.
    virtual void watch(std::function<void(std::vector<Device>)> found) = 0;
    /// Turns `device` on, without waiting for it. Its `facing` is the one wanted where the list doesn't tell it.
    [[nodiscard]] virtual std::unique_ptr<Stream> open(const Device& device, const Wish& wish) = 0;
    /// The program ends, every Stream is gone: waits a moment for the cameras to be off, and `found` isn't called any
    /// more.
    virtual void shutdown() = 0;
};

} // namespace imlui::camera
