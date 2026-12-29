// Microphones for tests, without one, behind imlui.testing.made_up_microphones, which is what an app's tests use, and
// in imlui's own: a MicrophoneBackend whose microphones are plugged in and out, are busy, ask
// first and fail as the test says, and give samples the test can recognize, in the formats sound cards have, 10 ms at a
// time from a thread. What takes them is the real thing: imlui.features.microphone.sound_sink.
export module imlui.testing.fake_microphone;

import std;

import imlui.features.audio.capture_clock;
import imlui.features.audio.converter;
import imlui.features.microphone.backend;
import imlui.features.microphone.sound_sink;
import imlui.runtime.main_thread;

export namespace imlui::testing {

/// One microphone, as the test sets it up and sees what became of it.
struct FakeMicrophone {
    microphone::MicrophoneDevice device{};
    microphone::SampleFormat format = microphone::SampleFormat::S16;
    int channels = 1;
    int rate = 48000;
    float loudness = 0.5F;                                  ///< of what it hears: a square wave
    bool counts = false;                                    ///< it hears countedSample()s instead
    std::optional<double> click{};                          ///< until then (audio::captureNow()) it hears nothing
    std::optional<microphone::MicrophoneProblem> refuses{}; ///< it can't be turned on
    std::optional<microphone::MicrophoneProblem> fails{};   ///< and goes off
    bool asks = false;     ///< the system asks its user first, until this is false again
    bool silent = false;   ///< it gives nothing
    std::string becomes{}; ///< the id of the one it turns out to be
    int stream = 0;        ///< a browser's: SoundSink::State::stream

    int opened = 0; ///< times it was turned on
    int on = 0;     ///< 1 while it is; more would be a mistake
    int most = 0;   ///< the most `on` was
};

/// What a counting microphone hears in its frame `n`: another value than in the thousand frames around it.
[[nodiscard]] float countedSample(std::uint64_t n);
/// Samples between -1 and 1 as a sound card has them.
[[nodiscard]] std::vector<std::byte> encoded(microphone::SampleFormat format, std::span<const float> samples);

/// The computer. Everything under the mutex.
class FakeMicrophones {
public:
    /// Plugs one in. One of the same id is replaced by it, and goes on if it is on.
    void plug(FakeMicrophone microphone);
    void unplug(const std::string& id);
    /// Changes a microphone, or reads it. Throws std::invalid_argument for one that was never plugged in, as unplug() does.
    template <class F>
    auto with(const std::string& id, F&& f) {
        const std::scoped_lock lock{m_mutex};
        return f(known(id));
    }
    [[nodiscard]] int on(const std::string& id) {
        return with(id, [](const FakeMicrophone& m) { return m.on; });
    }
    /// From now on: the list isn't told until it is let go.
    void holdList(bool hold);

    [[nodiscard]] static std::unique_ptr<microphone::MicrophoneBackend>
    backend(std::shared_ptr<FakeMicrophones> microphones);

private:
    friend class FakeBackend;

    [[nodiscard]] FakeMicrophone& known(const std::string& id); ///< under the mutex
    void tell();                                                ///< too
    void run(const std::stop_token& stop, const std::string& id, microphone::SoundSink& sink);

    std::mutex m_mutex;
    std::map<std::string, FakeMicrophone> m_all; ///< the unplugged ones too, for what became of them
    std::vector<std::string> m_plugged;          ///< in the order they were
    std::weak_ptr<std::function<void(std::vector<microphone::MicrophoneDevice>)>> m_found;
    bool m_listHeld = false;
};

} // namespace imlui::testing

module :private;

namespace imlui::testing {

using microphone::MicrophoneProblem;
using microphone::SampleFormat;

float countedSample(std::uint64_t n) { return static_cast<float>(static_cast<int>(n % 2000) - 1000) / 2048.0F; }

std::vector<std::byte> encoded(SampleFormat format, std::span<const float> samples) {
    std::vector<std::byte> out;
    const auto add = [&](const auto& value, std::size_t from = 0) {
        const auto bytes = std::as_bytes(std::span{&value, 1});
        out.insert(out.end(), bytes.begin() + static_cast<std::ptrdiff_t>(from), bytes.end());
    };
    for (const float sample : samples) {
        const double s = static_cast<double>(sample);
        switch (format) {
        case SampleFormat::U8: add(static_cast<std::uint8_t>(std::lround(s * 127 + 128))); break;
        case SampleFormat::S16: add(static_cast<std::int16_t>(std::lround(s * 32767))); break;
        case SampleFormat::S24: add(static_cast<std::int32_t>(std::lround(s * 8388607)) * 256, 1); break;
        case SampleFormat::S32: add(static_cast<std::int32_t>(std::llround(s * 2147483647))); break;
        case SampleFormat::F32: add(sample); break;
        }
    }
    return out;
}

microphone::MicrophoneFailure failureOf(MicrophoneProblem problem) {
    switch (problem) {
    case MicrophoneProblem::Busy: return {problem, "another app has the microphone for itself"};
    case MicrophoneProblem::Unplugged: return {problem, "the microphone was unplugged"};
    case MicrophoneProblem::Denied: return {problem, "the system doesn't allow the microphone"};
    case MicrophoneProblem::Failed: break;
    }
    return {problem, "the microphone failed"};
}

void FakeMicrophones::tell() {
    if (m_listHeld) return;
    std::vector<microphone::MicrophoneDevice> devices;
    for (const std::string& id : m_plugged)
        devices.push_back(m_all.at(id).device);
    post([to = m_found, devices = std::move(devices)] {
        if (const auto found = to.lock()) (*found)(devices);
    });
}

void FakeMicrophones::plug(FakeMicrophone microphone) {
    const std::scoped_lock lock{m_mutex};
    const std::string id = microphone.device.id;
    std::erase(m_plugged, id);
    m_plugged.push_back(id);
    if (const auto old = m_all.find(id); old != m_all.end()) microphone.on = old->second.on;
    m_all.insert_or_assign(id, std::move(microphone));
    tell();
}

void FakeMicrophones::unplug(const std::string& id) {
    const std::scoped_lock lock{m_mutex};
    (void)known(id);
    std::erase(m_plugged, id);
    tell();
}

FakeMicrophone& FakeMicrophones::known(const std::string& id) {
    const auto it = m_all.find(id);
    if (it == m_all.end())
        throw std::invalid_argument{std::format("no made-up microphone '{}' was plugged in", id)};
    return it->second;
}

void FakeMicrophones::holdList(bool hold) {
    const std::scoped_lock lock{m_mutex};
    m_listHeld = hold;
    tell();
}

void FakeMicrophones::run(const std::stop_token& stop, const std::string& id, microphone::SoundSink& sink) {
    const auto look = [&](auto&& f) {
        const std::scoped_lock lock{m_mutex};
        return f(m_all.at(id));
    };
    const auto pause = [] { std::this_thread::sleep_for(std::chrono::milliseconds{1}); };
    if (look([](FakeMicrophone& m) { return ++m.opened, m.asks; })) {
        sink.asking();
        while (look([](const FakeMicrophone& m) { return m.asks; }) && !stop.stop_requested())
            pause();
        if (stop.stop_requested()) return;
        sink.starting();
    }
    const FakeMicrophone own = look([](const FakeMicrophone& m) { return m; });
    if (own.refuses) return sink.failed(failureOf(*own.refuses));
    look([](FakeMicrophone& m) { m.most = std::max(m.most, ++m.on); });
    sink.opened(own.format, own.channels, own.rate, own.becomes, own.stream);
    std::uint64_t frame = 0;
    auto due = std::chrono::steady_clock::now();
    while (!stop.stop_requested()) {
        due += std::chrono::milliseconds{10};
        std::this_thread::sleep_until(due);
        FakeMicrophone now;
        bool gone = false;
        {
            const std::scoped_lock lock{m_mutex};
            now = m_all.at(id);
            gone = !std::ranges::contains(m_plugged, id);
        }
        if (gone) now.fails = MicrophoneProblem::Unplugged;
        if (now.fails) {
            sink.failed(failureOf(*now.fails));
            break;
        }
        if (now.silent) continue;
        std::vector<float> samples;
        const double from = audio::captureNow() - 0.01;
        const auto quiet = [&](int i) { return now.click && from + static_cast<double>(i) / own.rate < *now.click; };
        for (int i = 0; i < own.rate / 100; ++i, ++frame)
            samples.insert(samples.end(), static_cast<std::size_t>(own.channels),
                           now.counts            ? countedSample(frame)
                           : quiet(i)            ? 0.0F
                           : frame / 50 % 2 == 0 ? now.loudness
                                                 : -now.loudness);
        sink.samples(encoded(own.format, samples), audio::captureNow());
    }
    look([](FakeMicrophone& m) { --m.on; });
}

class FakeBackend final : public microphone::MicrophoneBackend {
public:
    explicit FakeBackend(std::shared_ptr<FakeMicrophones> microphones) : m_microphones{std::move(microphones)} {}

    void watch(std::function<void(std::vector<microphone::MicrophoneDevice>)> found) override {
        m_found = std::make_shared<std::function<void(std::vector<microphone::MicrophoneDevice>)>>(std::move(found));
        const std::scoped_lock lock{m_microphones->m_mutex};
        m_microphones->m_found = m_found;
        m_microphones->tell();
    }
    std::function<void()> open(const std::string& id, std::shared_ptr<microphone::SoundSink> sink) override {
        std::stop_source stop;
        m_threads.emplace_back(
            [all = m_microphones, stop = stop.get_token(), id, sink = std::move(sink)] { all->run(stop, id, *sink); });
        return [stop] mutable { stop.request_stop(); };
    }
    void shutdown() override {
        m_found.reset();
        for (std::thread& thread : m_threads)
            thread.join();
        m_threads.clear();
    }

private:
    std::shared_ptr<FakeMicrophones> m_microphones;
    std::shared_ptr<std::function<void(std::vector<microphone::MicrophoneDevice>)>> m_found;
    std::vector<std::thread> m_threads;
};

std::unique_ptr<microphone::MicrophoneBackend> FakeMicrophones::backend(std::shared_ptr<FakeMicrophones> microphones) {
    return std::make_unique<FakeBackend>(std::move(microphones));
}

} // namespace imlui::testing
