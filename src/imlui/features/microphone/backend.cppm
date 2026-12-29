// What the app's microphones need of a system: a list of them that follows what is plugged in, and the sound of one. A
// backend is chosen when the app gets its window (backends/gui.cppm), or by a test
// (imlui.features.microphone.microphones, setMicrophoneBackend()).
export module imlui.features.microphone.backend;

import std;

import imlui.features.microphone.sound_sink;

export namespace imlui::microphone {

struct MicrophoneDevice {
    std::string id{};       ///< the system's; the same the next time the app runs, as long as the system says so
    std::string name{};     ///< for the user to read
    bool isDefault = false; ///< the one the system gives an app that doesn't choose

    bool operator==(const MicrophoneDevice&) const = default;
};

/// A system's microphones. Main thread.
class MicrophoneBackend {
public:
    MicrophoneBackend() = default;
    virtual ~MicrophoneBackend() = default;
    MicrophoneBackend(const MicrophoneBackend&) = delete;
    MicrophoneBackend& operator=(const MicrophoneBackend&) = delete;

    /// Why there never are microphones here; empty: there may be.
    [[nodiscard]] virtual std::string unsupported() const { return {}; }
    /// Starts to look for microphones, without turning one on. `found` is called on the main thread with all there are
    /// once they are known, and again whenever they changed. Called once.
    virtual void watch(std::function<void(std::vector<MicrophoneDevice>)> found) = 0;
    /// The app is in the foreground (true, as it starts) or isn't: nobody needs the list there.
    virtual void setForeground(bool /*foreground*/) {}
    /// Turns the microphone `id` on, without waiting for it: `sink` gets what becomes of it. What is returned turns it
    /// off, also without waiting; it is called once, after the sink was closed.
    [[nodiscard]] virtual std::function<void()> open(const std::string& id, std::shared_ptr<SoundSink> sink) = 0;
    /// The program ends, every microphone was turned off: waits a moment until they are, and `found` isn't called any
    /// more.
    virtual void shutdown() = 0;
};

} // namespace imlui::microphone
