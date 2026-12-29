// Camera: a camera's live picture as an element, drawn like a Video's.
//
// The camera is on only while an element that is `active` is seen: rendered, in a window that isn't minimized, in the
// foreground. So a page that is left, a list scrolled away and a minimized window turn it off, and it comes back with
// them. In a terminal it is never on. A recording doesn't change that: it ends with the camera, its file whole
// (imlui.features.camera.recording_session).
//
// What stands in the way is `status`, and gone by itself where it can be: a camera another app has is tried again after
// a while, one that is plugged in is taken at once, and a permission granted later is followed.
export module imlui.features.camera.camera;

import std;

import imgui;
import lua;
import imlui.app.permission_question;
import imlui.color;
import imlui.features.audio.capture;
import imlui.features.camera.backend;
import imlui.features.camera.cameras;
import imlui.features.camera.formats;
import imlui.features.camera.permission;
import imlui.features.camera.recording;
import imlui.features.camera.recording_session;
import imlui.features.video.awake;
import imlui.features.video.picture;
import imlui.features.video.picture_draw;
import imlui.features.video.picture_object;
import imlui.features.video.picture_store;
import imlui.image.fill_mode;
import imlui.image.image_cache;
import imlui.log;
import imlui.lua.errors;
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
/// What capture() takes.
struct CaptureOptions {
    std::optional<TrueOrFalse> mirrored{}; ///< none: as the picture is shown
};

/// What record() takes.
struct RecordOptions {
    std::optional<std::string> microphone{}; ///< none: without sound
    QualityChoice quality = Quality::Medium;
    std::optional<TrueOrFalse> mirrored{}; ///< none: as the picture is shown
};

/// A camera's live picture as an element.
///
/// Props:   device = "default" (positional; "front", "back" or an id of cameras()), active = true, resolution = "auto"
///          ({ width, height }), frameRate = "auto" (a number), mirrored = "auto" (true, false), fillMode = "fit"
///          ("stretch", "crop", "tile"), rounding = 0 (dp), alt = "" (a terminal's text)
/// Read-only: status ("off", "asking", "denied", "missing", "starting", "running", "busy", "error"), currentDevice (an
///          id), videoWidth, videoHeight, videoFrameRate, recording, recordedTime (seconds)
/// Raw:     width, height (dp), __terminal
/// Methods: capture({ mirrored }) -> a future of a Picture; record(path, { microphone, quality, mirrored }) -> a future
///          of a RecordedVideo, stopRecording()
/// Signals: onError(self, message)
class Camera final : public Element {
public:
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
    [[nodiscard]] Mirroring mirrored() const { return m_mirrored; }
    void setMirrored(Mirroring mirrored) { m_mirrored = mirrored; }
    [[nodiscard]] FillMode fillMode() const { return m_fillMode; }
    void setFillMode(FillMode fillMode) { m_fillMode = fillMode; }
    [[nodiscard]] float rounding() const { return m_rounding; }
    void setRounding(float rounding) { m_rounding = rounding; }
    [[nodiscard]] const std::string& alt() const { return m_alt; }
    void setAlt(std::string alt) { m_alt = std::move(alt); }

    [[nodiscard]] Status status() const { return m_status; }
    [[nodiscard]] const std::string& currentDevice() const { return m_currentDevice; }
    [[nodiscard]] int videoWidth() const { return m_videoWidth; }
    [[nodiscard]] int videoHeight() const { return m_videoHeight; }
    [[nodiscard]] double videoFrameRate() const { return m_videoFrameRate; }

    /// The camera's picture of this moment, whole and upright, to keep.
    [[nodiscard]] Future<std::shared_ptr<const video::Picture>> capture(std::optional<CaptureOptions> options);

    /// Records to `path` until stopRecording(), or until the camera goes off.
    [[nodiscard]] Future<RecordedVideo> record(std::string path, std::optional<RecordOptions> options);
    void stopRecording() { endRecording(EndedBy::Stopped, {}); }
    [[nodiscard]] bool recording() const { return m_recording; }
    [[nodiscard]] double recordedTime() const { return m_recordedTime; }

private:
    [[nodiscard]] Wish wish() const;
    /// Turned off, and nothing remembered of why it wasn't on.
    void turnOff();
    /// Takes the camera, follows it, or says why there is none.
    void follow(double now);
    /// follow(), once the permission is there. The device to use, or null with `status` told.
    [[nodiscard]] const Device* wantedDevice();
    void followStream(double now);
    /// Without a camera for now: `status`, and the message told once.
    void stand(Status status, const std::string& message);
    void clearPicture();
    [[nodiscard]] std::expected<video::ShownPicture, std::string> shownPicture() const;
    /// Why it isn't on as far as the element is concerned; empty: it may be.
    [[nodiscard]] std::string whyOff() const;
    /// Why there is no picture of it; empty: it runs.
    [[nodiscard]] std::string whyNotRunning() const;
    void endRecording(EndedBy why, const std::string& message);
    void followRecording();
    /// Forgets one that ended itself.
    bool recordingGoes();
    template <class T>
    void set(T Camera::* member, const T& value, std::string_view property);
    [[nodiscard]] bool mirrors() const;
    [[nodiscard]] ImVec2 pictureSize(const imlui::Frame& frame, float width, float height) const;
    void renderAlt(const imlui::Frame& frame);

    std::string m_device = "default";
    bool m_active = true;
    ResolutionChoice m_resolution = Automatic::Auto;
    FrameRateChoice m_frameRate = Automatic::Auto;
    Mirroring m_mirrored = Mirroring::Auto;
    FillMode m_fillMode = FillMode::Fit;
    float m_rounding = 0.0f;
    std::string m_alt;
    Status m_status = Status::Off;
    std::string m_problem; ///< what onError was told of the status, where it is one of its
    std::string m_currentDevice;
    int m_videoWidth = 0;
    int m_videoHeight = 0;
    double m_videoFrameRate = 0;
    bool m_recording = false;
    double m_recordedTime = 0;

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
    std::unique_ptr<RecordingSession> m_session; ///< the recording that goes on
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
                 "left and right swapped. Left out: as the picture is shown.")};
};

template <>
struct imlui::EnumNames<imlui::camera::Quality> {
    static constexpr std::pair<imlui::camera::Quality, std::string_view> values[] = {
        {imlui::camera::Quality::Low, "low"},
        {imlui::camera::Quality::Medium, "medium"},
        {imlui::camera::Quality::High, "high"},
    };
};

template <>
struct imlui::LuaFields<imlui::camera::RecordOptions> {
    using T = imlui::camera::RecordOptions;
    static constexpr std::string_view name = "CameraRecordOptions";
    static constexpr std::string_view doc = "What `Camera`'s `record()` takes.";
    static constexpr std::tuple fields{
        field("microphone", &T::microphone)
            .doc("The microphone its sound is from, as `Microphone`'s `device`: `\"default\"` or the `id` of one of "
                 "`microphones()`. Left out: no sound. It needs `FEATURES microphone`."),
        field("quality", &T::quality)
            .doc("`\"low\"`, `\"medium\"` (default) or `\"high\"`: about 2, 4 or 8 million bits a second at 1280 x 720 "
                 "and 30 pictures a second, in proportion for other sizes and rates. Or a number: the picture's bits a "
                 "second."),
        field("mirrored", &T::mirrored)
            .doc("`false`: as the camera sees it, so that text in it reads right; `true`: left and right swapped. Left "
                 "out: as the picture is shown when the recording starts.")};
};

template <>
struct imlui::EnumNames<imlui::camera::EndedBy> {
    using EndedBy = imlui::camera::EndedBy;
    static constexpr std::string_view name = "CameraRecordingEnd";
    static constexpr std::string_view doc =
        "How a recording ended: stopped (stopRecording()), off (the camera went off: not seen, not active, the app in "
        "the background), changed (another camera or another size) or lost (the camera or the microphone failed or was "
        "unplugged).";
    static constexpr std::pair<EndedBy, std::string_view> values[] = {
        {EndedBy::Stopped, "stopped"},
        {EndedBy::Off, "off"},
        {EndedBy::Changed, "changed"},
        {EndedBy::Lost, "lost"},
    };
};

template <>
struct imlui::LuaFields<imlui::camera::RecordedVideo> {
    using T = imlui::camera::RecordedVideo;
    static constexpr std::string_view name = "RecordedVideo";
    static constexpr std::string_view doc =
        "A finished recording, the value of the future `Camera`'s `record()` gives.";
    static constexpr std::tuple fields{
        field("path", &T::path).doc("Where the file is."),
        field("format", &T::format).doc("What the file is: `\"mp4\"`."),
        field("duration", &T::duration).doc("Seconds."),
        field("size", &T::size).doc("Bytes."),
        field("width", &T::width).doc("The picture's width in pixels, upright."),
        field("height", &T::height).doc("The picture's height in pixels, upright."),
        field("ended", &T::ended).doc("Why it ended: `\"stopped\"` unless the camera went before."),
        field("message", &T::message).doc("What happened, for the log or the user; `\"\"` when it was stopped.")};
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
/// Ticks without a render() before it counts as unseen: a tick comes before its frame's rendering.
constexpr int unseenTicks = 2;

} // namespace

void Camera::declare(TypeBuilder<Camera>& type) {
    type.doc(
            "A camera's live picture, drawn like a `Video`'s: `Camera { \"front\" }`. The camera is on only while an "
            "`active` one is seen: a hidden page, a `Camera` scrolled out of sight, a minimized window and an app in "
            "the background turn it off, and it comes back by itself. Several show the same camera at once. The first "
            "asks the user for the `camera` permission, which the app declares in its `PERMISSIONS`. Without a picture "
            "it is an empty box; `status` says why. In a terminal it is its `alt`, and the camera stays off.\n"
            "Natural size: the picture's pixels as dp (640 x 480 or the `resolution` before the first one); with only "
            "`width` or `height` set, the other follows the aspect ratio.")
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
        .property("recording", &Camera::recording)
        .doc("Read-only: whether a `record()` goes on, from its call until it ends. The file may take a moment longer: "
             "`record()`'s future tells when it is there.")
        .property("recordedTime", &Camera::recordedTime)
        .doc(
            "Read-only: the seconds recorded so far; `0` until the first picture is in the recording, and without one.")
        .defaultProperty("device")
        .method("capture", &Camera::capture, {"options"})
        .doc("Takes a photo: the camera's picture of this moment, upright, the whole of it whatever `fillMode` cuts "
             "off, "
             "as large as the stream (`videoWidth` x `videoHeight`; ask for more with `resolution`). It is mirrored if "
             "the "
             "picture shown is; `capture { mirrored = false }` gives it as the camera saw it. The future's value is a "
             "`Picture`: `source` for an `Image` (while the `Picture` is kept), `width`, `height`, `save(path)`, "
             "`encode(format)`. It fails, saying why, unless `status` is `\"running\"`: the camera is off while the "
             "element isn't seen.")
        .method("record", &Camera::record, {"path", "options"})
        .doc(
            "Records a video to the file `path` (a full path that ends in `.mp4`, in a folder that is there; a file of "
            "that name is replaced once the new one is whole) until `stopRecording()`: "
            "`camera:record(path, { microphone = \"default\" })`. The size and the rate are the stream's "
            "(`resolution`, "
            "`frameRate`). The future settles when the file is there; its value is a `RecordedVideo`: `path`, "
            "`format`, "
            "`duration`, `size`, `width`, `height`, `ended`, `message`. A recording doesn't keep the camera on: when "
            "it "
            "goes off, changes or is lost, the recording ends with a file that plays, and `ended` says why. The future "
            "fails, saying why, when there is no file: unless `status` is `\"running\"`, without the microphone that "
            "was asked for, when the disk is full. Cancelling it (`recording:cancel()`) ends the recording and leaves "
            "no file.")
        .method("stopRecording", &Camera::stopRecording)
        .doc("Ends the recording: the future that `record()` gave settles once the file is finished. Without a "
             "recording "
             "it does nothing.")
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
    m_session.reset();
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
    followRecording();
    m_awake.hold(m_status == Status::Running);
    // In a minimized window only the ticks go on, and only those asked for: until it is off.
    if (m_status != Status::Off && m_ticksUnseen > 1) requestFrame();
    if (m_use) requestFrameAfter(lookAgainAfter);
}

void Camera::turnOff() {
    endRecording(EndedBy::Off, whyOff());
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
    endRecording(EndedBy::Lost, message);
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
        // Not one that waits while the user is asked for the microphone, for which the camera went off and is back.
        if (m_use) endRecording(EndedBy::Changed, "another camera was turned on");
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
    return wish;
}

void Camera::setDevice(std::string device) {
    if (device == m_device) return;
    m_device = std::move(device);
    endRecording(EndedBy::Changed, "another camera was chosen");
    m_use.reset();
    m_failed = false;
}
void Camera::setActive(bool active) {
    if (active && !m_active) permission().askAgain();
    m_active = active;
}
void Camera::setResolution(ResolutionChoice resolution) {
    m_resolution = resolution;
    m_failed = false;
}
void Camera::setFrameRate(FrameRateChoice rate) {
    m_frameRate = rate;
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

Future<std::shared_ptr<const video::Picture>> Camera::capture(std::optional<CaptureOptions> options) {
    std::expected<video::ShownPicture, std::string> shown = shownPicture();
    if (!shown) {
        auto [promise, future] = makePromise<std::shared_ptr<const video::Picture>>();
        promise.reject("Camera:capture: " + shown.error());
        return future;
    }
    shown->mirrored = options && options->mirrored ? options->mirrored->value : mirrors();
    return runAsync(
        [shown = std::move(*shown)] mutable { return video::holdPicture(video::makePicture(std::move(shown))); });
}

// ---- a recording

Future<RecordedVideo> Camera::record(std::string path, std::optional<RecordOptions> options) {
    auto [promise, future] = makePromise<RecordedVideo>();
    const auto refused = [&](std::string_view why) {
        promise.reject(std::format("Camera:record: {}", why));
        return future;
    };
    const RecordOptions wanted = std::move(options).value_or(RecordOptions{});
    if (!isRecordingPath(path)) return refused(std::format("the file's name must end in .mp4, got '{}'", path));
    if (const double* const bits = std::get_if<double>(&wanted.quality); bits && !(std::isfinite(*bits) && *bits > 0))
        return refused("quality must be \"low\", \"medium\", \"high\" or the bits a second");
    if (recordingGoes()) return refused("it is recording already");
    if (const std::string why = whyNotRunning(); !why.empty()) return refused(why);
    if (const std::string why = m_use->cannotRecord(); !why.empty()) return refused(why);
    std::unique_ptr<audio::SoundCapture> sound;
    if (wanted.microphone) {
        const audio::SoundCapturer capture = audio::soundCapturer();
        if (!capture)
            return refused("a recording with sound needs the microphone feature: add it to the app's FEATURES "
                           "(imlui_add_app), or leave `microphone` out");
        sound = capture(*wanted.microphone);
    }
    m_session = std::make_unique<RecordingSession>(
        RecordingPlan{.path = std::move(path),
                      .mirrored = wanted.mirrored ? wanted.mirrored->value : mirrors(),
                      .quality = wanted.quality},
        std::move(sound), std::move(promise));
    followRecording();
    return future;
}

void Camera::endRecording(EndedBy why, const std::string& message) {
    if (!m_session) return;
    m_session->end(why, message);
    if (m_session->going()) return; // it waits for the user
    m_session.reset();
    set(&Camera::m_recording, false, "recording");
    set(&Camera::m_recordedTime, 0.0, "recordedTime");
}

bool Camera::recordingGoes() {
    if (m_session && !m_session->going()) endRecording(EndedBy::Lost, {}); // its own reason came first
    return m_session != nullptr;
}

void Camera::followRecording() {
    if (!m_session) return;
    const std::string why = whyNotRunning();
    m_session->follow(why.empty() ? m_use.get() : nullptr, why);
    if (!recordingGoes()) return;
    set(&Camera::m_recording, true, "recording");
    set(&Camera::m_recordedTime, m_session->time(), "recordedTime");
    requestFrameAfter(lookAgainAfter);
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
    video::drawMovingPicture(*dl, picture,
                             {.pos = pos,
                              .size = size,
                              .natural = {static_cast<float>(m_videoWidth), static_cast<float>(m_videoHeight)},
                              .scale = frame.dp(1.0f),
                              .fillMode = m_fillMode,
                              .rounding = frame.dp(m_rounding),
                              .mirrored = mirrors()},
                             Color{1.0f, 1.0f, 1.0f, alpha}.u32());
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
