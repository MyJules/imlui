// The browser test's app (tests/web/CMakeLists.txt), which run.mjs drives (imlui.test.web.lua_runner).
import std;
import imlui;
import imlui.embedded.imlui_web_microphone_page;
import imlui.features.microphone.capture_clock;
import imlui.features.microphone.microphones;
import imlui.features.microphone.sound_sink;
import imlui.test.web.lua_runner;

namespace {

/// The Lua global `recorder`: takes a microphone's sound in C++, as something that records it would.
class Recorder final : public imlui::ScriptObject {
public:
    static void declare(imlui::TypeBuilder<Recorder>& type) {
        type.method("start", &Recorder::start).method("stop", &Recorder::stop).method("take", &Recorder::take);
    }
    void start(const std::string& id) {
        m_use = std::make_unique<imlui::microphone::MicrophoneUse>(id);
        m_reader = m_use->listen({.channels = 1});
    }
    void stop() { m_use.reset(); }
    /// What came since the last call: "<first frame> <frames> <first time> <seconds it is behind now> <missing frames>
    /// <peak>", or why there is no more.
    std::string take() {
        std::uint64_t first = 0, frames = 0, missing = 0, next = 0;
        double time = 0, end = 0;
        float peak = 0;
        for (;;) {
            const auto block = m_reader->read(std::chrono::milliseconds{0});
            if (!block && frames == 0) return block.error().message;
            if (!block || !*block) break;
            const imlui::microphone::SoundBlock& b = **block;
            if (frames == 0) first = next = b.frame, time = b.time;
            missing += b.frame - next;
            next = b.frame + b.frames;
            frames += b.frames;
            end = b.time + static_cast<double>(b.frames) / 48000;
            for (std::size_t i = 0; i < b.frames; ++i) {
                float sample = 0;
                std::memcpy(&sample, b.samples.data() + i * sizeof sample, sizeof sample);
                peak = std::max(peak, std::abs(sample));
            }
        }
        return std::format("{} {} {} {} {} {}", first, frames, time, imlui::microphone::captureNow() - end, missing,
                           peak);
    }

private:
    std::unique_ptr<imlui::microphone::MicrophoneUse> m_use;
    std::shared_ptr<imlui::microphone::SoundReader> m_reader;
};

} // namespace

int main(int argc, char** argv) {
    static imlui::Engine engine{
        imlui::defaultConfig(argc, argv, imlui::embedded::imlui_web_microphone_page::packages())};
    static Recorder recorder;
    engine.registerSingleton("test", imlui::test::luaRunner());
    engine.registerSingleton("recorder", recorder);
    return engine.run();
}
