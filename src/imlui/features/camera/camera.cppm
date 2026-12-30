// Camera: a camera's live picture as an element, drawn like a Video's.
//
// The camera is on only while an element that is `active` is seen: rendered, in a window that isn't minimized, in the
// foreground. So a page that is left, a list scrolled away and a minimized window turn it off, and it comes back with
// them. In a terminal it is never on.
//
// In a program with the recording feature a `Camera` is one that records too, derived from this one
// (imlui.features.recording.recording_camera): nothing here is for it but the protected part.
//
// What stands in the way is `status`, and gone by itself where it can be: a camera another app has is tried again after
// a while, one that is plugged in is taken at once, and a permission granted later is followed.
export module imlui.features.camera.camera;

import std;

import imgui;
import lua;
import imlui.app.permission_question;
import imlui.color;
import imlui.features.camera.backend;
import imlui.features.camera.cameras;
import imlui.features.camera.formats;
import imlui.features.camera.frame_receiver;
import imlui.features.camera.permission;
import imlui.features.camera.recording;
import imlui.features.camera.still_picture;
import imlui.features.video.awake;
import imlui.features.video.picture;
import imlui.features.video.picture_draw;
import imlui.features.video.picture_object;
import imlui.features.video.picture_store;
import imlui.image.fill_mode;
import imlui.image.image_cache;
import imlui.log;
import imlui.lua.errors;
import imlui.runtime.background;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.text.text;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.future;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.enum_names;

export namespace imlui::camera {

/// `resolution`, `frameRate`: imlui chooses.
enum class Automatic { Auto };
struct Resolution {
    int width = 0;
    int height = 0;
    bool operator==(const Resolution&) const = default;
};
using ResolutionChoice = std::variant<Automatic, Resolution>;
using FrameRateChoice = std::variant<Automatic, double>;
/// `mirrored`: Lua's `"auto"`, `true` or `false`.
enum class Mirroring { Auto, On, Off };
/// Lua's `true` or `false`, and nothing else (a bool alone takes any value by its truthiness).
struct TrueOrFalse {
    bool value = false;
};
/// How large a photo is.
enum class PhotoResolution {
    Stream, ///< the picture shown
    Full    ///< one the camera takes itself, as large as it has them; of a camera without, the picture shown
};
/// Whether a photo is taken with the camera's light.
enum class Flash {
    Off,
    On,
    Auto ///< where the camera says that it is dark
};
/// What capture() takes.
struct CaptureOptions {
    std::optional<TrueOrFalse> mirrored{}; ///< none: as the picture is shown
    Flash flash = Flash::Off;
};

/// A camera's live picture as an element.
///
/// Props:   device = "default" (positional; "front", "back" or an id of cameras()), active = true, resolution = "auto"
///          ({ width, height }), frameRate = "auto" (a number), photoResolution = "stream" ("full"),
///          mirrored = "auto" (true, false), fillMode = "fit"
///          ("stretch", "crop", "tile"), rounding = 0 (dp), alt = "" (a terminal's text), zoom = 1, torch = false,
///          exposure = 0 (EV), frameListener = nil (an app's FrameListener, imlui.features.camera.frame_listener)
/// Read-only: status ("off", "asking", "denied", "missing", "starting", "running", "busy", "error"), currentDevice (an
///          id), videoWidth, videoHeight, videoFrameRate, minZoom, maxZoom, hasTorch, canFocus,
///          canMeter, minExposure, maxExposure
/// Raw:     width, height (dp), __terminal
/// Methods: capture({ mirrored, flash }) -> a future of a Picture, focusAt(x, y) -> whether it does
/// Signals: onError(self, message)
class Camera : public Element {
public:
    using Photo = Future<std::shared_ptr<const video::Picture>>;
    enum class Status {
        Off,      ///< not active, or not seen
        Asking,   ///< the user is being asked for the permission
        Denied,   ///< it was refused
        Missing,  ///< there is no such camera
        Starting, ///< on, without a picture yet
        Running,
        Busy, ///< another app has it
        Error ///< anything else: onError's message
    };

    static void declare(TypeBuilder<Camera>& type);
    /// The type's doc, for a type derived from it too: that one's doc isn't declared with the members.
    static std::string doc();

    Camera();

    void render(imlui::Frame& frame) override;
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const imlui::Frame& frame, float maxWidth) override;
    void tick(double now) override;
    void dropped() override;
    void destroyed() override;

    [[nodiscard]] const std::string& device() const { return m_device; }
    void setDevice(std::string device);
    [[nodiscard]] bool active() const { return m_active; }
    void setActive(bool active);
    [[nodiscard]] ResolutionChoice resolution() const { return m_resolution; }
    void setResolution(ResolutionChoice resolution);
    [[nodiscard]] FrameRateChoice frameRate() const { return m_frameRate; }
    void setFrameRate(FrameRateChoice rate);
    [[nodiscard]] PhotoResolution photoResolution() const { return m_photoResolution; }
    void setPhotoResolution(PhotoResolution resolution);
    [[nodiscard]] Mirroring mirrored() const { return m_mirrored; }
    void setMirrored(Mirroring mirrored) { m_mirrored = mirrored; }
    [[nodiscard]] FillMode fillMode() const { return m_fillMode; }
    void setFillMode(FillMode fillMode) { m_fillMode = fillMode; }
    [[nodiscard]] float rounding() const { return m_rounding; }
    void setRounding(float rounding) { m_rounding = rounding; }
    [[nodiscard]] const std::string& alt() const { return m_alt; }
    void setAlt(std::string alt) { m_alt = std::move(alt); }
    [[nodiscard]] double zoom() const { return m_zoom; }
    void setZoom(double zoom);
    [[nodiscard]] bool torch() const { return m_torch; }
    void setTorch(bool torch) { m_torch = torch; }
    [[nodiscard]] double exposure() const { return m_exposure; }
    void setExposure(double exposure);
    [[nodiscard]] const std::shared_ptr<FrameReceiver>& frameListener() const { return m_listener; }
    void setFrameListener(std::shared_ptr<FrameReceiver> listener);

    [[nodiscard]] Status status() const { return m_status; }
    [[nodiscard]] const std::string& currentDevice() const { return m_currentDevice; }
    [[nodiscard]] int videoWidth() const { return m_videoWidth; }
    [[nodiscard]] int videoHeight() const { return m_videoHeight; }
    [[nodiscard]] double videoFrameRate() const { return m_videoFrameRate; }
    [[nodiscard]] double minZoom() const { return m_minZoom; }
    [[nodiscard]] double maxZoom() const { return m_maxZoom; }
    [[nodiscard]] bool hasTorch() const { return m_hasTorch; }
    [[nodiscard]] bool canFocus() const { return m_canFocus; }
    [[nodiscard]] bool canMeter() const { return m_canMeter; }
    [[nodiscard]] double minExposure() const { return m_minExposure; }
    [[nodiscard]] double maxExposure() const { return m_maxExposure; }

    /// The camera's picture of this moment, whole and upright, to keep; with PhotoResolution::Full one it takes now.
    [[nodiscard]] Photo capture(std::optional<CaptureOptions> options);
    /// Focuses on what is shown at a point of the element (dp, from its top left) and measures the light there, whichever
    /// the camera can. False: neither, or it isn't running, or the point is beside the picture.
    bool focusAt(double x, double y);

protected:
    /// The camera is about to go off, or be lost, or be another; also told while it is off. `message`: why, empty:
    /// whyOff().
    virtual void leaving(EndedBy /*why*/, const std::string& /*message*/) {}
    /// Why it isn't on as far as the element is concerned; empty: it may be.
    [[nodiscard]] std::string whyOff() const;
    /// Why there is no picture of it; empty: it runs, and running() has it.
    [[nodiscard]] std::string whyNotRunning() const;
    [[nodiscard]] CameraUse* running() const { return m_use.get(); }
    /// Whether its picture is shown with left and right swapped.
    [[nodiscard]] bool mirrors() const;

private:
    /// A photo that waits for the light.
    struct LitPhoto {
        Promise<std::shared_ptr<const video::Picture>> promise;
        std::optional<TrueOrFalse> mirrored;
        double by = 0; ///< app clock: it is taken then, however the light is
    };

    /// A photo that the camera takes itself, until it is taken.
    struct OwnPhoto {
        Promise<std::shared_ptr<const video::Picture>> promise;
        std::shared_ptr<std::atomic<bool>> taken; ///< it settles by itself then, whatever becomes of the camera
    };

    [[nodiscard]] Wish wish() const;
    /// leaving(), once the photos that wait were told.
    void leave(EndedBy why, const std::string& message);
    /// Tells the camera how far to zoom, whether its light is to be on and how bright its pictures.
    void want();
    /// What the camera can do, and how it is to be: in each tick that it runs.
    void steer(const Stream::State& state);
    void takeLitPhotos(bool lit);
    [[nodiscard]] Photo takePhoto(std::optional<TrueOrFalse> mirrored);
    [[nodiscard]] Photo takeOwnPhoto(std::optional<TrueOrFalse> mirrored, bool flash);
    /// Turned off, and nothing remembered of why it wasn't on.
    void turnOff();
    /// Takes the camera, follows it, or says why there is none.
    void follow(double now);
    /// follow(), once the permission is there. The device to use, or null with `status` told.
    [[nodiscard]] const Device* wantedDevice();
    void followStream(double now);
    /// Gives the listener the stream that runs, or takes it away.
    void followListener();
    /// Without a camera for now: `status`, and the message told once.
    void stand(Status status, const std::string& message);
    void clearPicture();
    [[nodiscard]] std::expected<video::ShownPicture, std::string> shownPicture() const;
    template <class T>
    void set(T Camera::* member, const T& value, std::string_view property);
    [[nodiscard]] ImVec2 pictureSize(const imlui::Frame& frame, float width, float height) const;
    void renderAlt(const imlui::Frame& frame);

    std::string m_device = "default";
    bool m_active = true;
    ResolutionChoice m_resolution = Automatic::Auto;
    FrameRateChoice m_frameRate = Automatic::Auto;
    PhotoResolution m_photoResolution = PhotoResolution::Stream;
    Mirroring m_mirrored = Mirroring::Auto;
    FillMode m_fillMode = FillMode::Fit;
    float m_rounding = 0.0f;
    std::string m_alt;
    double m_zoom = 1;
    bool m_torch = false;
    double m_exposure = 0;
    Status m_status = Status::Off;
    std::string m_problem; ///< what onError was told of the status, where it is one of its
    std::string m_currentDevice;
    int m_videoWidth = 0;
    int m_videoHeight = 0;
    double m_videoFrameRate = 0;
    // Of the camera that runs, or ran last: a slider's range doesn't jump while one is turned on again.
    double m_minZoom = 1;
    double m_maxZoom = 1;
    bool m_hasTorch = false;
    bool m_canFocus = false;
    bool m_canMeter = false;
    double m_minExposure = 0;
    double m_maxExposure = 0;

    std::vector<LitPhoto> m_litPhotos;
    std::vector<OwnPhoto> m_ownPhotos;
    video::PicturePlace m_place{}; ///< the last render's, from the element's corner
    std::unique_ptr<CameraUse> m_use;
    Facing m_facing = Facing::Unknown; ///< of the camera used
    std::optional<ImVec2> m_natural;   ///< the last picture's size: the element keeps it while the camera is off
    int m_ticksUnseen = 0;             ///< since the last render
    bool m_seen = false;               ///< it was rendered at all
    bool m_terminal = false;           ///< as the last render says
    bool m_takeAsked = false;          ///< a camera was found to take: once the element is rendered again
    bool m_takeShown = false;          ///< and it was
    // After a camera failed, until it runs again.
    bool m_failed = false;
    double m_retryAt = 0;           ///< app clock; infinite: once the list changes
    std::uint64_t m_failedWith = 0; ///< devicesVersion() then
    video::ScreenHold m_awake;
    std::shared_ptr<FrameReceiver> m_listener; ///< null: none
};

} // namespace imlui::camera

template <>
struct imlui::EnumNames<imlui::camera::Automatic> {
    static constexpr std::pair<imlui::camera::Automatic, std::string_view> values[] = {
        {imlui::camera::Automatic::Auto, "auto"},
    };
};

/// Nothing but those three: a bool alone takes any value by its truthiness, so a misspelt `"auto"` would be `true`.
template <>
struct imlui::LuaConvert<imlui::camera::Mirroring> {
    using T = imlui::camera::Mirroring;
    static constexpr std::string_view name = "'auto'|boolean";
    static std::string luaType() { return "'auto'|boolean"; }
    static void push(lua::State* s, T v);
    static bool check(lua::State* s, int idx);
    static T get(lua::State* s, int idx);
    static std::string mismatch(lua::State* s, int idx);
};

template <>
struct imlui::LuaConvert<imlui::camera::TrueOrFalse> {
    using T = imlui::camera::TrueOrFalse;
    static constexpr std::string_view name = "boolean";
    static std::string luaType() { return "boolean"; }
    static void push(lua::State* s, T v) { lua::pushboolean(s, v.value); }
    static bool check(lua::State* s, int idx) { return lua::type(s, idx) == lua::Type::Boolean; }
    static T get(lua::State* s, int idx) { return {.value = lua::toboolean(s, idx)}; }
    static std::string mismatch(lua::State* s, int idx);
};

template <>
struct imlui::LuaFields<imlui::camera::CaptureOptions> {
    using T = imlui::camera::CaptureOptions;
    static constexpr std::string_view name = "CameraCaptureOptions";
    static constexpr std::string_view doc = "What `Camera`'s `capture()` takes.";
    static constexpr std::tuple fields{
        field("mirrored", &T::mirrored)
            .doc("`false`: as the camera saw it, so that text in it reads right; `true`: "
                 "left and right swapped. Left out: as the picture is shown."),
        field("flash", &T::flash)
            .doc("The camera's light for this photo: `\"off\"` (default), `\"on\"`, or `\"auto\"`: where the camera "
                 "says that it is too dark (a browser's never does). The photo comes about a second later then, once "
                 "the camera got used to the light. A photo the camera takes itself (`photoResolution = \"full\"`) is "
                 "taken with its flash. Without a light (`hasTorch`) it is taken as with `\"off\"`.")};
};

template <>
struct imlui::EnumNames<imlui::camera::PhotoResolution> {
    using PhotoResolution = imlui::camera::PhotoResolution;
    static constexpr std::pair<PhotoResolution, std::string_view> values[] = {
        {PhotoResolution::Stream, "stream"},
        {PhotoResolution::Full, "full"},
    };
};

template <>
struct imlui::EnumNames<imlui::camera::Flash> {
    using Flash = imlui::camera::Flash;
    static constexpr std::pair<Flash, std::string_view> values[] = {
        {Flash::Off, "off"},
        {Flash::On, "on"},
        {Flash::Auto, "auto"},
    };
};

template <>
struct imlui::EnumNames<imlui::camera::Camera::Status> {
    using Status = imlui::camera::Camera::Status;
    static constexpr std::string_view name = "CameraStatus";
    static constexpr std::string_view doc =
        "Where a Camera is: off (not active or not seen), asking (for the permission), denied, missing (no such "
        "camera), starting, running, busy (another app has it) or error.";
    static constexpr std::pair<Status, std::string_view> values[] = {
        {Status::Off, "off"},         {Status::Asking, "asking"},     {Status::Denied, "denied"},
        {Status::Missing, "missing"}, {Status::Starting, "starting"}, {Status::Running, "running"},
        {Status::Busy, "busy"},       {Status::Error, "error"},
    };
};

template <>
struct imlui::LuaFields<imlui::camera::Resolution> {
    using T = imlui::camera::Resolution;
    static constexpr std::string_view name = "CameraResolution";
    static constexpr std::string_view doc = "A picture's size in pixels.";
    static constexpr std::tuple fields{field("width", &T::width), field("height", &T::height)};
};

module :private;

void imlui::LuaConvert<imlui::camera::Mirroring>::push(lua::State* s, T v) {
    if (v == T::Auto)
        lua::pushstring(s, "auto");
    else
        lua::pushboolean(s, v == T::On);
}
bool imlui::LuaConvert<imlui::camera::Mirroring>::check(lua::State* s, int idx) {
    const lua::Type type = lua::type(s, idx);
    return type == lua::Type::Boolean || (type == lua::Type::String && lua::tostring(s, idx) == "auto");
}
imlui::camera::Mirroring imlui::LuaConvert<imlui::camera::Mirroring>::get(lua::State* s, int idx) {
    if (lua::type(s, idx) == lua::Type::String) return T::Auto; // check() let only "auto" through
    return lua::toboolean(s, idx) ? T::On : T::Off;
}
namespace {
std::string expectedGot(std::string_view expected, lua::State* s, int idx) {
    std::string out = std::format("{} expected, got {}", expected, lua::typeName(s, idx));
    if (lua::type(s, idx) == lua::Type::String) out += std::format(" \"{}\"", lua::tostring(s, idx));
    return out;
}
} // namespace
std::string imlui::LuaConvert<imlui::camera::Mirroring>::mismatch(lua::State* s, int idx) {
    return expectedGot("\"auto\", true or false", s, idx);
}
std::string imlui::LuaConvert<imlui::camera::TrueOrFalse>::mismatch(lua::State* s, int idx) {
    return expectedGot("true or false", s, idx);
}

namespace imlui::camera {

namespace {

constexpr TextStyle cameraAltStyle = TextStyle::BodyMedium;
/// The size of an element without one, before the first picture: what every webcam has.
constexpr ImVec2 usualSize{640.0f, 480.0f};
/// How long until a camera that another app has, or that went, is tried again (seconds).
constexpr double tryAgainAfter = 2.0;
/// How long a camera that is on may go without a tick (seconds), so that one in a window minimized meanwhile is
/// noticed.
constexpr double lookAgainAfter = 0.25;
/// How long a photo waits for the light at most (seconds).
constexpr double lightWait = 3.0;
/// Ticks without a render() before it counts as unseen: a tick comes before its frame's rendering.
constexpr int unseenTicks = 2;

} // namespace

std::string Camera::doc() {
    return "A camera's live picture, drawn like a `Video`'s: `Camera { \"front\" }`. The camera is on only while an "
           "`active` one is seen: a hidden page, a `Camera` scrolled out of sight, a minimized window and an app in "
           "the background turn it off, and it comes back by itself. Several show the same camera at once. The first "
           "asks the user for the `camera` permission, which the app declares in its `PERMISSIONS`. Without a picture "
           "it is an empty box; `status` says why. In a terminal it is its `alt`, and the camera stays off.\n"
           "Natural size: the picture's pixels as dp (640 x 480 or the `resolution` before the first one); with only "
           "`width` or `height` set, the other follows the aspect ratio.";
}

void Camera::declare(TypeBuilder<Camera>& type) {
    type.doc(doc())
        .property("device", &Camera::device, &Camera::setDevice)
        .doc("The positional value: which camera. `\"default\"` (default) is the system's first; `\"front\"` and "
             "`\"back\"` the first that looks there, or one of which it isn't known (a desktop's webcam); or the `id` "
             "of one of `cameras()`.")
        .property("active", &Camera::active, &Camera::setActive)
        .doc("Whether it may turn the camera on (`true`). `false`: off, and the picture gone.")
        .property("resolution", &Camera::resolution, &Camera::setResolution)
        .doc("The picture's size to ask for, `{ width = 1920, height = 1080 }`: the camera gives the nearest it has "
             "(`videoWidth`, `videoHeight`). `\"auto\"` (default): about 1280 x 720, or less where the camera is slow "
             "at that. Of several that show one camera, the one that has shown it longest decides.")
        .property("frameRate", &Camera::frameRate, &Camera::setFrameRate)
        .doc("The pictures a second to ask for: the camera gives the nearest it has at that size, and fewer in the "
             "dark. `\"auto\"` (default): about 30.")
        .property("photoResolution", &Camera::photoResolution, &Camera::setPhotoResolution)
        .doc(
            "How large `capture()`'s photos are. `\"stream\"` (default): the picture shown, at once. `\"full\"`, for a "
            "camera app: an Android camera takes one itself, as large as it has them in the picture's proportions "
            "(many millions of pixels, up to 25, 4 bytes each), which takes it a moment, with its flash where "
            "`capture()` wants one; it fails if the camera goes off before it came. Other cameras, and one with "
            "nothing larger, give the picture shown. Set it before: a change turns such a camera off and on again. "
            "Of several that show one camera, the one that has shown it longest decides.")
        .property("mirrored", &Camera::mirrored, &Camera::setMirrored)
        .doc("Left and right swapped, as people know themselves. `\"auto\"` (default): unless the camera is known to "
             "look away from the user (`\"back\"`), so a desktop's webcam is mirrored. A photo is as it is "
             "shown, unless `capture()` is told otherwise.")
        .property("fillMode", &Camera::fillMode, &Camera::setFillMode)
        .doc("How the picture fills its size when the aspect ratios differ, as `Image`'s: `\"fit\"` (default: inside, "
             "centered), `\"stretch\"`, `\"crop\"` (covers it, centered and cut off) or `\"tile\"`.")
        .property("rounding", &Camera::rounding, &Camera::setRounding)
        .doc("The picture's corner radius (dp); not applied to `\"tile\"`.")
        .property("alt", &Camera::alt, &Camera::setAlt)
        .doc("The line of text a terminal shows in place of the picture; without it the picture takes no space there. "
             "Not shown in a window.")
        .property("frameListener", &Camera::frameListener, &Camera::setFrameListener)
        .doc("What gets the camera's pictures in the app's own C++ while it runs, a `FrameListener` that a property of "
             "the app's gives: `Camera { frameListener = scanner.listener }`, to read a QR code or to find a face. One "
             "listener is for one `Camera` at a time. `nil` (default): none.")
        .property("status", &Camera::status)
        .doc("Read-only: `\"off\"` (not `active`, or not seen), `\"asking\"` (the user is being asked for the "
             "permission), `\"denied\"` (it isn't granted: `requestPermission(\"camera\")` or "
             "`openAppSettings(\"camera\")`), `\"missing\"` (no such camera, or it was unplugged), `\"starting\"`, "
             "`\"running\"`, `\"busy\"` (another app has it) or `\"error\"`. It goes on by itself when the permission "
             "is granted, a camera is plugged in, or the other app lets go of it.")
        .property("currentDevice", &Camera::currentDevice)
        .doc("Read-only: the `id` of the camera that is on, `\"\"` when none is: which one `\"default\"` is.")
        .property("videoWidth", &Camera::videoWidth)
        .doc("Read-only: the picture's width in pixels, upright; `0` without one.")
        .property("videoHeight", &Camera::videoHeight)
        .doc("Read-only: the picture's height in pixels, upright; `0` without one.")
        .property("videoFrameRate", &Camera::videoFrameRate)
        .doc("Read-only: the pictures a second the camera says it gives; `0` without one, and when it doesn't say.")
        .property("zoom", &Camera::zoom, &Camera::setZoom)
        .doc(
            "How far the picture is zoomed: `1` (default) is the whole of it, `2` half of its width and height. From "
            "`minZoom` to `maxZoom`: a number outside is set to the nearest of them once the camera runs, and "
            "`onZoomChanged` told. The camera zooms by itself where it can (a phone's), else imlui shows the middle of "
            "the picture. Photos and recordings are zoomed the same, at the stream's size. It may change in each "
            "frame, also while a recording goes on.")
        .property("torch", &Camera::torch, &Camera::setTorch)
        .doc("Whether the camera's light is on while the camera is (`false`). Without a light (`hasTorch`) it does "
             "nothing.")
        .property("exposure", &Camera::exposure, &Camera::setExposure)
        .doc("How much brighter the picture is than the camera would make it, in EV (exposure compensation): `0` "
             "(default) as it chooses, `1` twice as bright, `-1` half as bright. From `minExposure` to `maxExposure`: "
             "a number outside is set to the nearest of them once the camera runs, and `onExposureChanged` told; the "
             "camera takes the nearest of its own steps, often thirds. It is the camera's own, so photos and "
             "recordings have it too. Of several that show one camera, the one that has shown it longest decides.")
        .property("minZoom", &Camera::minZoom)
        .doc("Read-only: the least `zoom`: `1`, or below it on a phone whose camera has a wider lens. Of the camera "
             "that "
             "runs, or ran last; `1` before the first.")
        .property("maxZoom", &Camera::maxZoom)
        .doc("Read-only: the most `zoom`: the camera's own, or `4` where it doesn't zoom by itself. Of the camera that "
             "runs, or ran last; `1` before the first.")
        .property("hasTorch", &Camera::hasTorch)
        .doc("Read-only: whether the camera has a light, for `torch` and a photo's `flash`: most phones' at the back, "
             "no "
             "desktop's. Of the camera that runs, or ran last.")
        .property("canFocus", &Camera::canFocus)
        .doc("Read-only: whether the camera focuses on a point, for `focusAt()`: most phones' at the back, no "
             "desktop's. Of the camera that runs, or ran last.")
        .property("canMeter", &Camera::canMeter)
        .doc("Read-only: whether the camera sets its brightness by the light at a point, for `focusAt()`: most "
             "phones', at the front too, no desktop's. Of the camera that runs, or ran last.")
        .property("minExposure", &Camera::minExposure)
        .doc("Read-only: the least `exposure`, in EV: `-2` on many phones; `0`, as `maxExposure`, for a camera without "
             "one, as every desktop's. Of the camera that runs, or ran last; `0` before the first.")
        .property("maxExposure", &Camera::maxExposure)
        .doc("Read-only: the most `exposure`, in EV; `0` for a camera without one. Of the camera that runs, or ran "
             "last; `0` before the first.")
        .defaultProperty("device")
        .method("focusAt", &Camera::focusAt, {"x", "y"})
        .doc("Focuses on what is shown at a point of the element, in dp from its top left as `onClicked` has it, and "
             "sets the brightness by the light there: `onClicked = function(self, x, y) self:focusAt(x, y) end`. A "
             "camera that can only one of the two (`canFocus`, `canMeter`) does that one: most front cameras only "
             "measure. After 5 seconds it does both by itself again, as without this. Returns whether it does "
             "anything: `false` for a camera that can neither or isn't running, and for a point beside the picture.")
        .method("capture", &Camera::capture, {"options"})
        .doc(
            "Takes a photo: the camera's picture of this moment, upright, the whole of it whatever `fillMode` cuts "
            "off, zoomed as it is shown and as large as the stream (`videoWidth` x `videoHeight`; `resolution` asks "
            "for more, and with `photoResolution = \"full\"` an Android camera takes it itself, large and a moment "
            "later). With `capture { flash = \"on\" }` the camera's light or flash is on for it. "
            "It is mirrored if the picture shown is; `capture { mirrored = false }` gives it as the camera saw it. The "
            "future's value is a `Picture`: `source` for an `Image` (while the `Picture` is kept), `width`, `height`, "
            "`save(path)`, `encode(format)`, `release()`. It fails, saying why, unless `status` is `\"running\"`: the "
            "camera is off while the element isn't seen, also when it goes off before a photo of its own came.")
        .signal<std::string>("onError", {"message"})
        .doc("Called when `status` becomes `\"denied\"`, `\"missing\"`, `\"busy\"` or `\"error\"`, with what is wrong. "
             "Without a handler an `\"error\"` is reported as a script error, and the others are written to the log.");
}

Camera::Camera() { setTicking(true); }

void Camera::dropped() {
    m_seen = false; // until it is rendered again
    turnOff();
}

void Camera::destroyed() {
    m_litPhotos.clear();
    m_ownPhotos.clear();
    if (m_listener) m_listener->leave(this);
    m_use.reset();
    m_awake.hold(false);
    setTicking(false);
}

void Camera::tick(double now) {
    ++m_ticksUnseen;
    if (!m_active || !m_seen || m_terminal || m_ticksUnseen > unseenTicks || !foreground())
        turnOff();
    else
        follow(now);
    followListener();
    m_awake.hold(m_status == Status::Running);
    // In a minimized window only the ticks go on, and only those asked for: until it is off.
    if (m_status != Status::Off && m_ticksUnseen > 1) requestFrame();
    if (m_use) requestFrameAfter(lookAgainAfter);
}

void Camera::turnOff() {
    leave(EndedBy::Off, {});
    m_use.reset();
    m_failed = false;
    m_takeAsked = m_takeShown = false;
    m_awake.hold(false); // here, as a dropped element's tick may be the last
    clearPicture();
    set(&Camera::m_status, Status::Off, "status");
}

void Camera::clearPicture() {
    set(&Camera::m_currentDevice, std::string{}, "currentDevice");
    set(&Camera::m_videoWidth, 0, "videoWidth");
    set(&Camera::m_videoHeight, 0, "videoHeight");
    set(&Camera::m_videoFrameRate, 0.0, "videoFrameRate");
}

void Camera::stand(Status status, const std::string& message) {
    leave(EndedBy::Lost, message);
    m_use.reset();
    clearPicture();
    m_problem = message;
    if (m_status == status) return;
    set(&Camera::m_status, status, "status");
    if (emit("onError", message)) return;
    if (status == Status::Error)
        luaui::reportError("Camera: " + message);
    else
        log::info("camera: {}", message); // the machine's or the user's doing, not the script's
}

const Device* Camera::wantedDevice() {
    if (const std::string why = unsupported(); !why.empty()) {
        stand(Status::Error, why);
        return nullptr;
    }
    const auto allowed = permission().access();
    if (!allowed) {
        stand(Status::Error, allowed.error());
        return nullptr;
    }
    if (*allowed == permissions::Access::Denied) {
        stand(Status::Denied, "the camera isn't allowed");
        return nullptr;
    }
    if (*allowed == permissions::Access::Asking) {
        m_use.reset();
        clearPicture();
        set(&Camera::m_status, Status::Asking, "status");
        return nullptr;
    }
    const std::vector<Device>* const all = devices();
    if (!all) {
        if (!m_failed) set(&Camera::m_status, Status::Starting, "status");
        return nullptr;
    }
    const Device* const device = m_use ? keepDevice(*all, m_device, m_use->id()) : chooseDevice(*all, m_device);
    if (!device) stand(Status::Missing, all->empty() ? "there is no camera" : "there is no camera '" + m_device + "'");
    return device;
}

void Camera::follow(double now) {
    if (m_failedWith != devicesVersion()) m_failed = false;
    if (m_failed && !m_use && now < m_retryAt) {
        requestFrameAfter(m_retryAt - now); // infinite: no request
        return;
    }
    const Device* const device = wantedDevice();
    if (!device) return;
    if (!m_use || m_use->id() != device->id) {
        // Only once a frame showed the element after it was found: a tick alone comes in a minimized window too.
        if (!std::exchange(m_takeShown, false)) {
            m_takeAsked = true;
            requestFrame();
            return;
        }
        Device taken = *device;
        if (taken.facing == Facing::Unknown) taken.facing = wantedFacing(m_device);
        if (m_use) leave(EndedBy::Changed, "another camera was turned on");
        m_use = std::make_unique<CameraUse>(taken, wish());
    }
    // In each tick: a browser tells which camera it is, and where it looks, once it is allowed.
    m_facing = device->facing;
    set(&Camera::m_currentDevice, device->id, "currentDevice");
    m_use->setWish(wish());
    followStream(now);
}

void Camera::followStream(double now) {
    const Stream::State state = m_use->state();
    switch (state.status) {
    case Stream::Status::Asking: set(&Camera::m_status, Status::Asking, "status"); return;
    case Stream::Status::Starting:
        // Tried again: what is wrong stays told until it isn't.
        if (!m_failed) set(&Camera::m_status, Status::Starting, "status");
        return;
    case Stream::Status::Running:
        m_failed = false;
        m_natural = ImVec2{static_cast<float>(state.width), static_cast<float>(state.height)};
        steer(state);
        set(&Camera::m_videoWidth, state.width, "videoWidth");
        set(&Camera::m_videoHeight, state.height, "videoHeight");
        set(&Camera::m_videoFrameRate, state.frameRate, "videoFrameRate");
        set(&Camera::m_status, Status::Running, "status");
        return;
    case Stream::Status::Failed: break;
    }
    m_failed = true;
    m_failedWith = devicesVersion();
    m_retryAt = std::numeric_limits<double>::infinity();
    switch (state.failure.problem) {
    case Problem::Busy: stand(Status::Busy, state.failure.message); break;
    case Problem::Unplugged: stand(Status::Missing, state.failure.message); break;
    // Not by the clock: a browser would ask the user again and again.
    case Problem::Denied: stand(Status::Denied, state.failure.message); return;
    case Problem::Failed: stand(Status::Error, state.failure.message); return;
    }
    m_retryAt = now + tryAgainAfter;
    requestFrameAfter(tryAgainAfter);
}

void Camera::want() {
    if (m_use) m_use->want(std::isnan(m_zoom) ? 1.0 : m_zoom, m_torch || !m_litPhotos.empty(),
                         std::isnan(m_exposure) ? 0.0 : m_exposure);
}

void Camera::steer(const Stream::State& state) {
    const ZoomLimits limits = zoomLimits(state.abilities);
    want();
    // A promise keeps its value: one that settled would hold the photo's pixels for as long as the camera is on.
    std::erase_if(m_ownPhotos, [](const OwnPhoto& photo) { return photo.taken->load(); });
    takeLitPhotos(state.exposure.lit);
    // From here on a script may be told, and do anything.
    set(&Camera::m_minZoom, limits.min, "minZoom");
    set(&Camera::m_maxZoom, limits.max, "maxZoom");
    set(&Camera::m_hasTorch, state.abilities.light, "hasTorch");
    set(&Camera::m_canFocus, state.abilities.focus, "canFocus");
    set(&Camera::m_canMeter, state.abilities.meter, "canMeter");
    set(&Camera::m_minExposure, state.abilities.minExposure, "minExposure");
    set(&Camera::m_maxExposure, state.abilities.maxExposure, "maxExposure");
    set(&Camera::m_zoom, std::isnan(m_zoom) ? 1.0 : std::clamp(m_zoom, limits.min, limits.max), "zoom");
    set(&Camera::m_exposure,
        std::isnan(m_exposure) ? 0.0
                               : std::clamp(m_exposure, state.abilities.minExposure, state.abilities.maxExposure),
        "exposure");
}

void Camera::followListener() {
    if (!m_listener) return;
    Stream* const stream = m_status == Status::Running && m_use ? m_use->stream() : nullptr;
    if (!stream) return m_listener->leave(this);
    if (std::shared_ptr<PictureTap> tap = m_listener->follow(this, mirrors())) stream->listen(std::move(tap));
}

void Camera::setFrameListener(std::shared_ptr<FrameReceiver> listener) {
    if (listener == m_listener) return;
    if (m_listener) m_listener->leave(this);
    m_listener = std::move(listener);
}

template <class T>
void Camera::set(T Camera::* member, const T& value, std::string_view property) {
    if (this->*member == value) return;
    this->*member = value;
    notify(property);
}

Wish Camera::wish() const {
    Wish wish;
    if (const auto* const size = std::get_if<Resolution>(&m_resolution)) {
        wish.width = std::max(size->width, 0);
        wish.height = std::max(size->height, 0);
    }
    if (const auto* const rate = std::get_if<double>(&m_frameRate); rate && std::isfinite(*rate))
        wish.frameRate = std::max(*rate, 0.0);
    wish.stills = m_photoResolution == PhotoResolution::Full;
    return wish;
}

void Camera::setDevice(std::string device) {
    if (device == m_device) return;
    m_device = std::move(device);
    leave(EndedBy::Changed, "another camera was chosen");
    m_use.reset();
    m_failed = false;
}
void Camera::setActive(bool active) {
    if (active && !m_active) permission().askAgain();
    m_active = active;
}
void Camera::setZoom(double zoom) {
    m_zoom = zoom; // within the limits in the next tick
    if (m_status == Status::Running) want();
}
void Camera::setExposure(double exposure) {
    m_exposure = exposure; // as the zoom
    if (m_status == Status::Running) want();
}
void Camera::setResolution(ResolutionChoice resolution) {
    m_resolution = resolution;
    m_failed = false;
}
void Camera::setFrameRate(FrameRateChoice rate) {
    m_frameRate = rate;
    m_failed = false;
}

void Camera::setPhotoResolution(PhotoResolution resolution) {
    m_photoResolution = resolution;
    m_failed = false;
}

// ---- a photo

std::string Camera::whyOff() const {
    if (m_terminal) return "a terminal shows no camera";
    if (!m_active) return "the camera is off (active = false)";
    if (!foreground()) return "the camera is off while the app is in the background";
    if (!m_seen || m_ticksUnseen > unseenTicks) return "the camera is off, as it is only on while the element is seen";
    return {};
}

std::string Camera::whyNotRunning() const {
    if (std::string off = whyOff(); !off.empty()) return off;
    switch (m_status) {
    case Status::Off: return "the camera is off, as it is only on while the element is seen";
    case Status::Asking: return "the user is still being asked for the camera";
    case Status::Denied:
    case Status::Missing:
    case Status::Busy:
    case Status::Error: return m_problem;
    case Status::Starting: break;
    case Status::Running:
        if (m_use) return {};
        break; // another device was set
    }
    return std::string{video::noPictureYet};
}

std::expected<video::ShownPicture, std::string> Camera::shownPicture() const {
    if (std::string why = whyNotRunning(); !why.empty()) return std::unexpected{std::move(why)};
    return m_use->capture();
}

void Camera::leave(EndedBy why, const std::string& message) {
    if (!m_litPhotos.empty()) {
        const std::string reason = "Camera:capture: " + (message.empty() ? whyOff() : message);
        for (const LitPhoto& photo : std::exchange(m_litPhotos, {}))
            photo.promise.reject(reason);
    }
    for (const OwnPhoto& photo : std::exchange(m_ownPhotos, {}))
        if (!*photo.taken) photo.promise.reject("Camera:capture: " + (message.empty() ? whyOff() : message));
    leaving(why, message);
}

Camera::Photo Camera::capture(std::optional<CaptureOptions> options) {
    const CaptureOptions wanted = options.value_or(CaptureOptions{});
    const bool full = m_photoResolution == PhotoResolution::Full;
    if ((wanted.flash == Flash::Off && !full) || !whyNotRunning().empty()) return takePhoto(wanted.mirrored);
    const Stream::State state = m_use->state();
    const bool lit =
        state.abilities.light && (wanted.flash == Flash::On || (wanted.flash == Flash::Auto && state.exposure.dark));
    if (full && state.abilities.stills) return takeOwnPhoto(wanted.mirrored, lit && !m_torch);
    if (!lit || (m_torch && state.exposure.lit)) return takePhoto(wanted.mirrored);
    auto [promise, future] = makePromise<std::shared_ptr<const video::Picture>>();
    m_litPhotos.push_back({.promise = std::move(promise), .mirrored = wanted.mirrored, .by = clockTime() + lightWait});
    want();
    requestFrame();
    return future;
}

Camera::Photo Camera::takeOwnPhoto(std::optional<TrueOrFalse> mirrored, bool flash) {
    auto [promise, future] = makePromise<std::shared_ptr<const video::Picture>>();
    auto taken = std::make_shared<std::atomic<bool>>(false);
    m_ownPhotos.push_back({.promise = promise, .taken = taken});
    const StillShape shape{.width = m_videoWidth,
                           .height = m_videoHeight,
                           .mirrored = mirrored ? mirrored->value : mirrors(),
                           .zoom = m_use->crop()};
    m_use->takeStill(flash, [promise, taken, shape](std::expected<Still, std::string> still) {
        *taken = true;
        if (!still) return promise.reject("Camera:capture: " + still.error());
        runInBackground([promise, shape, still = std::move(*still)](std::stop_token) {
            if (promise.stopToken().stop_requested()) return;
            try {
                promise.resolve(video::holdPicture(stillPicture(still, shape)));
            } catch (const std::exception& e) {
                promise.reject(std::format("Camera:capture: {}", e.what()));
            }
        });
    });
    return future;
}

/// The picture shown has no flash of its own: the light is on, the stream's exposure gets used to it, and the
/// picture shown then is the photo.
void Camera::takeLitPhotos(bool lit) {
    if (m_litPhotos.empty() || m_status != Status::Running) return;
    std::erase_if(m_litPhotos, [](const LitPhoto& photo) { return photo.promise.stopToken().stop_requested(); });
    std::erase_if(m_litPhotos, [&](const LitPhoto& photo) {
        if (!lit && clockTime() < photo.by) return false;
        takePhoto(photo.mirrored).onSettled([promise = photo.promise](const Photo& taken) {
            if (const auto* const picture = taken.value())
                promise.resolve(*picture);
            else if (taken.status() == FutureStatus::Failed)
                promise.reject(taken.error());
        });
        return true;
    });
    want();
    requestFrame();
}

Camera::Photo Camera::takePhoto(std::optional<TrueOrFalse> mirrored) {
    std::expected<video::ShownPicture, std::string> shown = shownPicture();
    if (!shown) {
        auto [promise, future] = makePromise<std::shared_ptr<const video::Picture>>();
        promise.reject("Camera:capture: " + shown.error());
        return future;
    }
    shown->mirrored = mirrored ? mirrored->value : mirrors();
    shown->zoom = m_use->crop();
    shown->takenAt = std::chrono::system_clock::now();
    return runAsync(
        [shown = std::move(*shown)] mutable { return video::holdPicture(video::makePicture(std::move(shown))); });
}

bool Camera::focusAt(double x, double y) {
    if (!whyNotRunning().empty() || !(m_canFocus || m_canMeter)) return false;
    const auto at =
        video::pointInPicture({static_cast<float>(x) * m_place.scale, static_cast<float>(y) * m_place.scale}, m_place);
    if (!at) return false;
    m_use->focusAt({.x = at->x, .y = at->y});
    return true;
}

// ---- drawing

bool Camera::mirrors() const {
    if (m_mirrored == Mirroring::Auto) return m_facing != Facing::Back;
    return m_mirrored == Mirroring::On;
}

ImVec2 Camera::pictureSize(const imlui::Frame& frame, float width, float height) const {
    ImVec2 natural = m_natural.value_or(usualSize);
    if (const Wish asked = wish(); !m_natural && asked.width > 0 && asked.height > 0)
        natural = {static_cast<float>(asked.width), static_cast<float>(asked.height)};
    return imageSize(natural, frame.dp(1.0f), width, height);
}

std::optional<ImVec2> Camera::intrinsicSize(const imlui::Frame& frame, float maxWidth) {
    const float height = frame.size("height");
    if (height < 0) return std::nullopt; // fills a height known only where it renders
    const float width = frame.widthIn(maxWidth);
    if (!frame.characters()) return pictureSize(frame, width, height);
    if (m_alt.empty()) return ImVec2{width, 0.0f};
    return width > 0.0f ? text::textInSize(m_alt, cameraAltStyle, width) : text::textSize(m_alt, cameraAltStyle);
}

void Camera::render(imlui::Frame& frame) {
    m_terminal = frame.characters();
    if (m_terminal) return renderAlt(frame);

    const ImVec2 size = pictureSize(frame, frame.resolvedWidth(0.0f), frame.resolvedHeight(0.0f));
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    if (size.x <= 0.0f || size.y <= 0.0f || !ImGui::IsRectVisible(pos, {pos.x + size.x, pos.y + size.y}))
        return; // scrolled away
    m_seen = true;
    m_ticksUnseen = 0;
    if (std::exchange(m_takeAsked, false)) m_takeShown = true;
    if (m_active && m_status == Status::Off) requestFrame(); // the next tick turns it on
    video::MovingPicture picture;
    if (m_use) picture = m_use->present(frame.images() ? frame.images()->maxTextureSize() : 0);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float alpha = ImGui::GetStyle().Alpha; // as Image's
    if (!picture.shown || m_status != Status::Running) {
        Color box = frame.scheme().surfaceContainerHighest;
        box.a *= alpha;
        dl->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, box.u32(), frame.dp(m_rounding));
        return;
    }
    m_place = {.size = size,
               .natural = {static_cast<float>(m_videoWidth), static_cast<float>(m_videoHeight)},
               .scale = frame.dp(1.0f),
               .fillMode = m_fillMode,
               .rounding = frame.dp(m_rounding),
               .mirrored = mirrors(),
               .zoom = static_cast<float>(m_use->crop())};
    video::PicturePlace place = m_place;
    place.pos = pos;
    video::drawMovingPicture(*dl, picture, place, Color{1.0f, 1.0f, 1.0f, alpha}.u32());
}

void Camera::renderAlt(const imlui::Frame& frame) {
    const float width = frame.resolvedWidth(0.0f);
    const Color color = frame.scheme().onSurfaceVariant;
    if (m_alt.empty())
        ImGui::Dummy({0.0f, 0.0f});
    else if (width > 0.0f)
        text::textIn(m_alt, cameraAltStyle, color, width, 0.0f);
    else
        text::text(m_alt, cameraAltStyle, color);
}

} // namespace imlui::camera
