// A microphone for a recording of another feature's (imlui.features.audio.capture): turned on without an element, by
// the words and the permission a Microphone goes by. It is one that is on for a while, not one that is waited for: what
// stands in the way fails it.
export module imlui.features.microphone.recorded_microphone;

import std;

import imlui.app.permission_question;
import imlui.features.audio.capture;
import imlui.features.microphone.backend;
import imlui.features.microphone.microphone;
import imlui.features.microphone.microphones;
import imlui.features.microphone.sound_sink;

export namespace imlui::microphone {

/// audio::SoundCapturer: the feature's `linked` module registers it.
[[nodiscard]] std::unique_ptr<audio::SoundCapture> captureMicrophone(const std::string& device);

} // namespace imlui::microphone

module :private;

namespace imlui::microphone {

namespace {

class ReaderFeed final : public audio::SoundFeed {
public:
    explicit ReaderFeed(std::shared_ptr<SoundReader> reader) : m_reader{std::move(reader)} {}
    std::expected<std::optional<SoundBlock>, std::string> read(std::chrono::milliseconds wait) override {
        return m_reader->read(wait).transform_error([](MicrophoneFailure why) { return std::move(why.message); });
    }

private:
    std::shared_ptr<SoundReader> m_reader;
};

class RecordedMicrophone final : public audio::SoundCapture {
public:
    explicit RecordedMicrophone(std::string device) : m_device{std::move(device)} {
        microphonePermission().askAgain(); // the user wants a recording with sound now
    }

    State state() override;
    std::shared_ptr<audio::SoundFeed> listen(int channels) override {
        if (!m_use) return nullptr;
        return std::make_shared<ReaderFeed>(m_use->listen({.format = SampleFormat::S16, .channels = channels}));
    }

private:
    static State failed(std::string message) { return {.status = Status::Failed, .message = std::move(message)}; }
    /// Takes the microphone, once it is allowed and known.
    [[nodiscard]] State take();

    std::string m_device;
    std::unique_ptr<MicrophoneUse> m_use;
};

audio::SoundCapture::State RecordedMicrophone::take() {
    if (const std::string why = microphonesUnsupported(); !why.empty()) return failed(why);
    const auto allowed = microphonePermission().access();
    if (!allowed) return failed(allowed.error());
    if (*allowed == permissions::Access::Denied) return failed("the microphone isn't allowed");
    if (*allowed == permissions::Access::Asking) return {.status = Status::Asking};
    const std::vector<MicrophoneDevice>* const all = microphones();
    if (!all) return {};
    const MicrophoneDevice* const device = chooseMicrophone(*all, m_device);
    if (!device) return failed(all->empty() ? "there is no microphone" : "there is no microphone '" + m_device + "'");
    m_use = std::make_unique<MicrophoneUse>(device->id);
    return {};
}

audio::SoundCapture::State RecordedMicrophone::state() {
    if (!m_use) {
        State taken = take();
        if (!m_use) return taken;
    }
    SoundSink::State now = m_use->state();
    switch (now.status) {
    case SoundSink::Status::Asking: return {.status = Status::Asking};
    case SoundSink::Status::Starting: return {};
    case SoundSink::Status::Running: return {.status = Status::Running, .channels = now.channels, .stream = now.stream};
    case SoundSink::Status::Failed: break;
    }
    return failed(std::move(now.failure.message));
}

} // namespace

std::unique_ptr<audio::SoundCapture> captureMicrophone(const std::string& device) {
    return std::make_unique<RecordedMicrophone>(device);
}

} // namespace imlui::microphone
