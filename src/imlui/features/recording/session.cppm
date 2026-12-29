// A recording as the Camera element has it, from its record() until its future is settled: it waits for the microphone,
// whose permission the user may be asked for first, has the camera recorded, and hands what comes of it to the future.
// Main thread only.
export module imlui.features.recording.session;

import std;

import imlui.features.audio.capture;
import imlui.features.camera.backend;
import imlui.features.camera.cameras;
import imlui.features.camera.recording;
import imlui.features.recording.recorder;
import imlui.features.video.picture;
import imlui.runtime.clock;
import imlui.types.future;

export namespace imlui::recording {

/// Why nothing can be recorded of the camera; empty: it can.
[[nodiscard]] std::string cannotRecord(const camera::CameraUse& use);

class RecordingSession {
public:
    /// `sound`: null for none. `plan` is without what is made here: the sound, the future's end.
    RecordingSession(camera::RecordingPlan plan, std::unique_ptr<audio::SoundCapture> sound,
                     Promise<camera::RecordedVideo> promise);
    /// It is ended.
    ~RecordingSession();
    RecordingSession(const RecordingSession&) = delete;
    RecordingSession& operator=(const RecordingSession&) = delete;

    /// In each tick: also zooms the recording as the camera is shown. `running`: the camera, null while it isn't
    /// running, for the reason `why`.
    void follow(camera::CameraUse* running, const std::string& why);
    /// Recording::end(). Before it began: no file, and the future says so. But while the user is asked for the
    /// microphone, and a moment after, a camera that is Off is waited for: a phone's app isn't in the foreground then.
    void end(camera::EndedBy why, const std::string& message);
    /// False: it ended, and only its file may still be finished.
    [[nodiscard]] bool going() const { return m_waiting || (m_recording && m_recording->going()); }
    [[nodiscard]] double time() const { return m_recording ? m_recording->time() : 0; }

private:
    void fail(const std::string& why);

    camera::RecordingPlan m_plan;
    std::unique_ptr<audio::SoundCapture> m_sound;
    Promise<camera::RecordedVideo> m_promise;
    bool m_waiting = true; ///< for the microphone or the camera
    double m_soundBy;      ///< app clock: when the microphone is to run
    double m_cameraBy = 0; ///< and the camera again, after the user was asked
    std::shared_ptr<camera::Recording> m_recording;
};

} // namespace imlui::recording

module :private;

namespace imlui::recording {

using camera::CameraUse;
using camera::EndedBy;
using camera::RecordedVideo;
using camera::Recording;
using camera::RecordingPlan;

namespace {

/// A microphone that gives no sound this long (seconds) after it was turned on won't.
constexpr double firstSoundWait = 5;
/// How long a camera takes to be back after the user was asked (seconds).
constexpr double cameraBackWait = 10;

std::string recordError(std::string_view why) { return std::format("Camera:record: {}", why); }

/// Records the camera's pictures from now on: the recorder does where its frames are in memory, else its stream.
std::expected<std::shared_ptr<Recording>, std::string> recordCamera(CameraUse& use, RecordingPlan plan) {
    camera::Stream* const stream = use.stream();
    if (!stream) return std::unexpected{std::string{video::noPictureYet}};
#if !defined(__EMSCRIPTEN__) // a browser's never are in memory: its programs go without the recorder
    if (stream->tappable()) {
        auto started = startRecording(std::move(plan), stream->state().frameRate);
        if (!started) return std::unexpected{std::move(started.error())};
        stream->tap(std::move(started->tap));
        use.endWithStream(started->recording);
        return std::move(started->recording);
    }
#endif
    auto started = stream->record(std::move(plan));
    if (started) use.endWithStream(*started);
    return started;
}

} // namespace

std::string cannotRecord(const CameraUse& use) {
    const camera::Stream* const stream = use.stream();
    if (!stream) return std::string{video::noPictureYet};
    return stream->tappable() ? recorderUnsupported() : stream->cannotRecord();
}

RecordingSession::RecordingSession(RecordingPlan plan, std::unique_ptr<audio::SoundCapture> sound,
                                   Promise<RecordedVideo> promise)
    : m_plan{std::move(plan)}, m_sound{std::move(sound)}, m_promise{std::move(promise)},
      m_soundBy{clockTime() + firstSoundWait} {
    m_plan.cancelled = m_promise.stopToken();
    m_plan.finished = [promise = m_promise](std::expected<RecordedVideo, std::string> made) {
        if (made)
            promise.resolve(std::move(*made));
        else
            promise.reject(recordError(made.error()));
    };
}

RecordingSession::~RecordingSession() {
    m_cameraBy = 0;
    end(EndedBy::Off, "the element is gone");
}

void RecordingSession::fail(const std::string& why) {
    m_waiting = false;
    m_sound.reset();
    m_plan.finished = nullptr;
    m_promise.reject(recordError(why));
}

void RecordingSession::follow(CameraUse* running, const std::string& why) {
    if (m_recording && running) m_recording->setZoom(running->crop());
    if (!m_waiting) return;
    if (m_plan.cancelled.stop_requested()) return fail("cancelled");
    if (m_sound) {
        const audio::SoundCapture::State sound = m_sound->state();
        switch (sound.status) {
        case audio::SoundCapture::Status::Asking:
            m_soundBy = clockTime() + firstSoundWait;
            m_cameraBy = clockTime() + cameraBackWait;
            return;
        case audio::SoundCapture::Status::Starting:
            if (clockTime() > m_soundBy) fail("the microphone gives no sound");
            return;
        case audio::SoundCapture::Status::Failed: return fail(sound.message);
        case audio::SoundCapture::Status::Running: break;
        }
    }
    if (!running) {
        if (clockTime() >= m_cameraBy) fail(why);
        return;
    }
    m_waiting = false;
    m_plan.sound = std::move(m_sound);
    m_plan.zoom = running->crop();
    auto started = recordCamera(*running, std::move(m_plan));
    m_plan = {};
    if (!started) return fail(started.error());
    m_recording = std::move(*started);
}

void RecordingSession::end(EndedBy why, const std::string& message) {
    if (m_recording) return m_recording->end(why, message);
    if (!m_waiting || (why == EndedBy::Off && clockTime() < m_cameraBy)) return;
    fail(message.empty() ? "it was stopped before its first picture" : message);
}

} // namespace imlui::recording
