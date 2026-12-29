// A browser's microphones: web/microphone.lib.js has the browser open one (getUserMedia) and hands its sound here, a
// block at a time, on the page's thread. miniaudio's own way in a browser knows one microphone and doesn't say why
// there is none.
//
// The browser asks its user when a microphone is opened, and names the microphones only once one is allowed. Until then
// there is one, "Microphone 1" with the id "default"; opened, it turns out to be another (SoundSink::State::device).
module;

#include <emscripten/emscripten.h>

// web/microphone.lib.js. The strings are to free().
extern "C" {
/// Why a page has no microphones here; "": it may have some.
char* imlui_web_microphone_unsupported();
void imlui_web_microphone_watch();
void imlui_web_microphone_unwatch();
/// Three lines for each microphone: its id, its name, and "default" or "".
char* imlui_web_microphone_list();
/// The microphone's number, from 1. What becomes of it comes by the calls below, not before this returns.
int imlui_web_microphone_open(const char* id);
/// Whether its user is being asked.
bool imlui_web_microphone_asks(int microphone);
void imlui_web_microphone_close(int microphone);
}

module imlui.features.microphone.backends.gui.platform;

import std;

import imlui.features.audio.capture_clock;
import imlui.features.audio.converter;
import imlui.features.microphone.backend;
import imlui.features.microphone.microphones;
import imlui.features.microphone.sound_sink;
import imlui.runtime.frame_request;

namespace imlui::microphone::backends::gui {

namespace {

std::string taken(char* text) {
    const std::unique_ptr<char, decltype(&std::free)> own{text, &std::free};
    return own.get();
}

/// Whom to tell: the browser calls back into the program, not into an object.
struct Told {
    std::function<void(std::vector<MicrophoneDevice>)> found;
    std::map<int, std::shared_ptr<SoundSink>> open; ///< by the number JavaScript knows each by
};
Told& told() {
    static Told instance;
    return instance;
}
/// The sink of a microphone that is on, or null.
std::shared_ptr<SoundSink> sinkOf(int microphone) {
    const auto it = told().open.find(microphone);
    return it == told().open.end() ? nullptr : it->second;
}

class WebMicrophones final : public MicrophoneBackend {
public:
    std::string unsupported() const override { return m_unsupported; }
    void watch(std::function<void(std::vector<MicrophoneDevice>)> found) override {
        told().found = std::move(found);
        imlui_web_microphone_watch();
    }
    std::function<void()> open(const std::string& id, std::shared_ptr<SoundSink> sink) override {
        const int microphone = imlui_web_microphone_open(id.c_str());
        if (imlui_web_microphone_asks(microphone)) sink->asking();
        told().open.emplace(microphone, std::move(sink));
        return [microphone] {
            imlui_web_microphone_close(microphone);
            told().open.erase(microphone);
        };
    }
    void shutdown() override {
        imlui_web_microphone_unwatch();
        told().found = {};
    }

private:
    std::string m_unsupported = taken(imlui_web_microphone_unsupported());
};

} // namespace

std::unique_ptr<MicrophoneBackend> platformMicrophones() { return std::make_unique<WebMicrophones>(); }

} // namespace imlui::microphone::backends::gui

// Called by web/microphone.lib.js.

/// It is allowed and on: its samples are `channels` interleaved floats each. `device`: which one it turned out to be.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_microphone_opened(int microphone, int channels, int rate, char* device) {
    using namespace imlui::microphone;
    std::string id = backends::gui::taken(device);
    const auto sink = backends::gui::sinkOf(microphone);
    if (!sink) return;
    sink->starting();
    sink->opened(SampleFormat::F32, channels, rate, std::move(id), microphone);
}

extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_microphone_samples(int microphone, const float* samples, int count) {
    using namespace imlui::microphone;
    if (const auto sink = backends::gui::sinkOf(microphone))
        sink->samples(std::as_bytes(std::span{samples, static_cast<std::size_t>(count)}), imlui::audio::captureNow());
}

/// `problem`: microphone.lib.js's fail(): 1 Failed, 2 Busy, 3 Unplugged, 4 Denied.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_microphone_failed(int microphone, int problem, char* message) {
    using namespace imlui::microphone;
    constexpr std::array problems{MicrophoneProblem::Failed, MicrophoneProblem::Failed, MicrophoneProblem::Busy,
                                  MicrophoneProblem::Unplugged, MicrophoneProblem::Denied};
    std::string why = backends::gui::taken(message);
    if (const auto sink = backends::gui::sinkOf(microphone))
        sink->failed({.problem = problems.at(static_cast<std::size_t>(problem)), .message = std::move(why)});
}

/// imlui_web_microphone_list() has another list.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_microphone_listed() {
    using namespace imlui::microphone;
    std::istringstream lines{backends::gui::taken(imlui_web_microphone_list())};
    std::vector<MicrophoneDevice> devices;
    MicrophoneDevice device;
    for (std::string standard;
         std::getline(lines, device.id) && std::getline(lines, device.name) && std::getline(lines, standard);
         devices.push_back(device))
        device.isDefault = standard == "default";
    if (const auto& found = backends::gui::told().found) found(std::move(devices));
    imlui::requestFrame(); // the same list may come with a microphone's id
}

/// Somebody sees the page, or nobody does any more: another tab, a minimized window.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_microphone_seen(bool on) {
    imlui::microphone::setMicrophonesForeground(on);
}
