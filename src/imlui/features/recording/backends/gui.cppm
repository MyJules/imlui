// Recording in a browser: MediaRecorder writes the camera's MediaStream, which web/recording.lib.js has, and the file
// is a download. Here is the app's side: a camera::Recording for each, and what became of it. Compiled for the web
// alone; elsewhere a camera's frames are in the app's memory, for the recorder (imlui.features.recording.recorder).
module;

#include <emscripten/emscripten.h>

// web/recording.lib.js. The strings are to free().
extern "C" {
/// Why this browser records nothing; "": it does.
char* imlui_web_recording_unsupported();
/// The recording's number, from 1. `camera`: imlui_web_camera_open()'s; `sound`: SoundCapture::State::stream, 0: none.
/// What becomes of it comes by the calls below, not before this returns. `drawn`: through a canvas, which alone can
/// mirror the pictures or zoom them; else it is the camera's own stream.
int imlui_web_recording_start(int camera, int sound, const char* name, bool drawn, bool mirrored, double zoom,
                              int videoBits, int soundBits);
void imlui_web_recording_zoom(int recording, double zoom);
/// Nothing more goes into it; its file is finished.
void imlui_web_recording_end(int recording);
/// The same, and nothing is left of it, nor told.
void imlui_web_recording_cancel(int recording);
double imlui_web_recording_time(int recording);
}

export module imlui.features.recording.backends.gui;

import std;

import imlui.features.audio.capture;
import imlui.features.camera.recording;
import imlui.features.linked;
import imlui.features.recording.bit_rates;
import imlui.runtime.frame_request;

export namespace imlui::recording::backends::gui {

/// The app is shown in the page (true): the browser records its cameras from now on.
void use(bool on);
/// The part in a program's generated list (linkedBackendParts()).
inline constexpr FeatureBackendPart linkedPart{.feature = "recording", .backend = "gui", .use = &use};

} // namespace imlui::recording::backends::gui

namespace imlui::recording::backends::gui {

namespace {

using camera::EndedBy;
using camera::RecordedVideo;

/// For a camera that doesn't say its rate.
constexpr double guessedRate = 30;

std::string taken(char* text) {
    const std::unique_ptr<char, decltype(&std::free)> own{text, &std::free};
    return own.get();
}

/// One that goes on, or whose file isn't finished.
struct Started {
    int number = 0;
    camera::RecordingPlan plan;
    bool over = false;
    EndedBy why = EndedBy::Lost; ///< until end() says so: the browser ended it by itself
    std::string message = "the browser ended the camera's stream";
    std::optional<std::stop_callback<std::function<void()>>> cancelled{};

    void end(EndedBy by, std::string because) {
        if (std::exchange(over, true)) return;
        why = by;
        message = std::move(because);
        imlui_web_recording_end(number);
        requestFrame();
    }
};

/// By the number JavaScript knows each by: the browser calls back into the program, not into an object.
std::map<int, std::shared_ptr<Started>>& all() {
    static std::map<int, std::shared_ptr<Started>> recordings;
    return recordings;
}
/// Which is done; null: nobody waits for it any more.
std::shared_ptr<Started> take(int number) {
    auto node = all().extract(number);
    return node ? std::move(node.mapped()) : nullptr;
}

void finish(int number, const std::function<std::expected<RecordedVideo, std::string>(Started&)>& result) {
    const std::shared_ptr<Started> recording = take(number);
    if (!recording) return;
    recording->over = true;
    recording->cancelled.reset();
    recording->plan.sound.reset();
    if (recording->plan.finished) recording->plan.finished(result(*recording));
    requestFrame();
}

class WebRecording final : public camera::Recording {
public:
    explicit WebRecording(std::shared_ptr<Started> recording) : m_recording{std::move(recording)} {}
    ~WebRecording() override { m_recording->end(EndedBy::Off, "nobody records any more"); }
    void end(EndedBy why, std::string message) override { m_recording->end(why, std::move(message)); }
    void setZoom(double zoom) override {
        if (!m_recording->over) imlui_web_recording_zoom(m_recording->number, zoom);
    }
    /// Asked in each tick: a microphone that is gone is noticed here, with its own reason.
    [[nodiscard]] bool going() const override {
        if (!m_recording->over && m_recording->plan.sound) {
            const audio::SoundCapture::State sound = m_recording->plan.sound->state();
            if (sound.status == audio::SoundCapture::Status::Failed)
                m_recording->end(EndedBy::Lost, "the sound ended: " + sound.message);
        }
        return !m_recording->over;
    }
    [[nodiscard]] double time() const override {
        return m_recording->over ? 0 : imlui_web_recording_time(m_recording->number);
    }

private:
    std::shared_ptr<Started> m_recording;
};

std::string cannotRecord() { return taken(imlui_web_recording_unsupported()); }

std::expected<std::shared_ptr<camera::Recording>, std::string> record(const camera::RecordedStream& stream,
                                                                      camera::RecordingPlan plan) {
    const int sound = plan.sound ? plan.sound->state().stream : 0;
    if (plan.sound && sound == 0) return std::unexpected{std::string{"the microphone has no stream to record"}};
    const BitRates bits =
        bitRates(plan.quality, stream.width, stream.height, stream.frameRate > 0 ? stream.frameRate : guessedRate);
    const std::string name = plan.path.substr(plan.path.find_last_of("/\\") + 1);
    const int number =
        // Drawn also where it isn't zoomed yet: what the browser records can't be changed for another later.
        imlui_web_recording_start(stream.number, sound, name.c_str(), plan.mirrored || !stream.zooms, plan.mirrored,
                                  plan.zoom, bits.video, bits.sound);
    auto recording = std::make_shared<Started>();
    recording->number = number;
    recording->plan = std::move(plan);
    all().emplace(number, recording);
    recording->cancelled.emplace(recording->plan.cancelled, [number] {
        if (const auto dropped = take(number)) {
            dropped->over = true;
            imlui_web_recording_cancel(number);
        }
    });
    return std::make_shared<WebRecording>(std::move(recording));
}

constexpr camera::StreamRecorder recorder{.cannotRecord = &cannotRecord, .record = &record};

} // namespace

void use(bool on) {
    camera::setStreamRecorder(on ? &recorder : nullptr);
    if (!on) all().clear(); // what isn't finished still becomes a download, which nobody waits for
}

} // namespace imlui::recording::backends::gui

// Called by web/recording.lib.js.

/// The camera's pictures have another size (a phone that was turned).
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_recording_resized(int recording) {
    using namespace imlui::recording::backends::gui;
    if (const auto it = all().find(recording); it != all().end())
        it->second->end(imlui::camera::EndedBy::Changed, "the camera's pictures have another size now");
}

/// The browser's encoder failed; the file with what was recorded until then still comes.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_recording_broke(int recording, char* message) {
    using namespace imlui::recording::backends::gui;
    std::string why = taken(message);
    if (const auto it = all().find(recording); it != all().end()) {
        Started& broken = *it->second;
        broken.over = true;
        broken.why = imlui::camera::EndedBy::Failed; // also of one that was stopped: its last is missing
        broken.message = std::move(why);
        imlui::requestFrame();
    }
}

/// The download was handed to the browser as `name`.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_recording_finished(int recording, char* name, char* format,
                                                                  double duration, double size, int width, int height) {
    using namespace imlui::recording::backends::gui;
    std::string path = taken(name), type = taken(format);
    finish(recording, [&](Started& ended) -> std::expected<imlui::camera::RecordedVideo, std::string> {
        return imlui::camera::RecordedVideo{.path = std::move(path),
                                            .format = std::move(type),
                                            .duration = duration,
                                            .size = static_cast<std::int64_t>(size),
                                            .width = width,
                                            .height = height,
                                            .ended = ended.why,
                                            .message = std::move(ended.message)};
    });
}

/// There is no file. `message`: "" when it ended before its first picture.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_recording_failed(int recording, char* message) {
    using namespace imlui::recording::backends::gui;
    std::string why = taken(message);
    finish(recording, [&](Started& ended) -> std::expected<imlui::camera::RecordedVideo, std::string> {
        if (!why.empty()) return std::unexpected{std::move(why)};
        return std::unexpected{ended.message.empty() ? std::string{"it was stopped before its first picture"}
                                                     : "it ended before its first picture: " + ended.message};
    });
}
