// The `Camera` of a program with the recording feature: the camera feature's, and record(), stopRecording(),
// `recording` and `recordedTime`. Registered in its place (imlui.features.recording.linked), so the camera feature
// knows nothing of it, and a program without this one links none of it.
//
// A recording doesn't keep the camera on: it ends with the camera, its file whole (imlui.features.recording.session).
export module imlui.features.recording.recording_camera;

import std;

import imlui.features.audio.capture;
import imlui.features.camera.camera;
import imlui.features.camera.recording;
import imlui.features.recording.recorder;
import imlui.features.recording.session;
import imlui.runtime.frame_request;
import imlui.types.future;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.enum_names;

export namespace imlui::recording {

/// What record() takes.
struct RecordOptions {
    std::optional<std::string> microphone{}; ///< none: without sound
    camera::QualityChoice quality = camera::Quality::Medium;
    std::optional<camera::TrueOrFalse> mirrored{}; ///< none: as the picture is shown
};

/// Adds to camera::Camera:
/// Read-only: recording, recordedTime (seconds)
/// Methods: record(path, { microphone, quality, mirrored }) -> a future of a RecordedVideo, stopRecording()
class RecordingCamera final : public camera::Camera {
public:
    static void declare(TypeBuilder<RecordingCamera>& type);

    void tick(double now) override;
    void destroyed() override;

    /// Records to `path` until stopRecording(), or until the camera goes off.
    [[nodiscard]] Future<camera::RecordedVideo> record(std::string path, std::optional<RecordOptions> options);
    void stopRecording() { endRecording(camera::EndedBy::Stopped, {}); }
    [[nodiscard]] bool recording() const { return m_recording; }
    [[nodiscard]] double recordedTime() const { return m_recordedTime; }

protected:
    void leaving(camera::EndedBy why, const std::string& message) override { endRecording(why, message); }

private:
    void endRecording(camera::EndedBy why, const std::string& message);
    void followRecording();
    /// Forgets one that ended itself.
    bool recordingGoes();
    void tell(bool recording, double time);

    bool m_recording = false;
    double m_recordedTime = 0;
    std::unique_ptr<RecordingSession> m_session; ///< the recording that goes on
};

} // namespace imlui::recording

template <>
struct imlui::EnumNames<imlui::camera::Quality> {
    static constexpr std::pair<imlui::camera::Quality, std::string_view> values[] = {
        {imlui::camera::Quality::Low, "low"},
        {imlui::camera::Quality::Medium, "medium"},
        {imlui::camera::Quality::High, "high"},
    };
};

template <>
struct imlui::LuaFields<imlui::recording::RecordOptions> {
    using T = imlui::recording::RecordOptions;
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
        "the background), changed (another camera or another size), lost (the camera or the microphone failed or was "
        "unplugged) or failed (the recording itself couldn't go on: its encoder failed, the disk is full).";
    static constexpr std::pair<EndedBy, std::string_view> values[] = {
        {EndedBy::Stopped, "stopped"}, {EndedBy::Off, "off"},       {EndedBy::Changed, "changed"},
        {EndedBy::Lost, "lost"},       {EndedBy::Failed, "failed"},
    };
};

template <>
struct imlui::LuaFields<imlui::camera::RecordedVideo> {
    using T = imlui::camera::RecordedVideo;
    static constexpr std::string_view name = "RecordedVideo";
    static constexpr std::string_view doc =
        "A finished recording, the value of the future `Camera`'s `record()` gives.";
    static constexpr std::tuple fields{
        field("path", &T::path).doc("Where the file is; in a browser the download's name."),
        field("format", &T::format)
            .doc("What the file is: `\"mp4\"`, or `\"webm\"` in a browser that writes no H.264."),
        field("duration", &T::duration).doc("Seconds."),
        field("size", &T::size).doc("Bytes."),
        field("width", &T::width).doc("The picture's width in pixels, upright."),
        field("height", &T::height).doc("The picture's height in pixels, upright."),
        field("ended", &T::ended)
            .doc("Why it ended: `\"stopped\"` unless the camera went before (`\"off\"`, `\"changed\"`, `\"lost\"`) or "
                 "the recording couldn't go on (`\"failed\"`). The file plays after each of them."),
        field("message", &T::message).doc("What happened, for the log or the user; `\"\"` when it was stopped.")};
};

module :private;

namespace imlui::recording {

using camera::EndedBy;
using camera::RecordedVideo;
using camera::RecordingPlan;

namespace {

/// How long recordedTime may stand still (seconds) where nothing else asks for a frame.
constexpr double tellAgainAfter = 0.25;

} // namespace

void RecordingCamera::declare(TypeBuilder<RecordingCamera>& type) {
    type.doc(Camera::doc())
        .extends<Camera>()
        .property("recording", &RecordingCamera::recording)
        .doc("Read-only: whether a `record()` goes on, from its call until it ends. The file may take a moment longer: "
             "`record()`'s future tells when it is there.")
        .property("recordedTime", &RecordingCamera::recordedTime)
        .doc(
            "Read-only: the seconds recorded so far; `0` until the first picture is in the recording, and without one.")
        .method("record", &RecordingCamera::record, {"path", "options"})
        .doc("Records a video to the file `path` (a full path that ends in `.mp4`, in a folder that is there; a file "
             "of that name is replaced once the new one is whole; in a browser a download under the path's last part) "
             "until `stopRecording()`: "
             "`camera:record(path, { microphone = \"default\" })`. The size and the rate are the stream's "
             "(`resolution`, `frameRate`). The future settles when the file is there; its value is a `RecordedVideo`: "
             "`path`, `format`, `duration`, `size`, `width`, `height`, `ended`, `message`. A recording doesn't keep "
             "the camera on: when it goes off, changes or is lost, or the encoder fails or the disk gets full, the "
             "recording ends with a file that plays, and `ended` says why. The future fails, saying why, when there is "
             "no file: unless `status` is `\"running\"`, without the microphone that was asked for, when nothing could "
             "be recorded. Cancelling it "
             "(`recording:cancel()`) ends the recording and leaves no file.")
        .method("stopRecording", &RecordingCamera::stopRecording)
        .doc("Ends the recording: the future that `record()` gave settles once the file is finished. Without a "
             "recording it does nothing.");
}

void RecordingCamera::tick(double now) {
    Camera::tick(now);
    followRecording();
}

void RecordingCamera::destroyed() {
    m_session.reset();
    Camera::destroyed();
}

Future<RecordedVideo> RecordingCamera::record(std::string path, std::optional<RecordOptions> options) {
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
    if (const std::string why = cannotRecord(*running()); !why.empty()) return refused(why);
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

void RecordingCamera::endRecording(EndedBy why, const std::string& message) {
    if (!m_session) return;
    m_session->end(why, message.empty() && why == EndedBy::Off ? whyOff() : message);
    if (m_session->going()) return; // it waits for the user
    m_session.reset();
    tell(false, 0);
}

bool RecordingCamera::recordingGoes() {
    if (m_session && !m_session->going()) endRecording(EndedBy::Lost, {}); // its own reason came first
    return m_session != nullptr;
}

void RecordingCamera::followRecording() {
    if (!m_session) return;
    const std::string why = whyNotRunning();
    m_session->follow(why.empty() ? running() : nullptr, why);
    if (!recordingGoes()) return;
    tell(true, m_session->time());
    requestFrameAfter(tellAgainAfter);
}

void RecordingCamera::tell(bool recording, double time) {
    if (std::exchange(m_recording, recording) != recording) notify("recording");
    if (std::exchange(m_recordedTime, time) != time) notify("recordedTime");
}

} // namespace imlui::recording
