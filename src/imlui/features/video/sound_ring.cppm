// SoundRing: a video's decoded sound on its way to the mixer, and the clock its picture follows. The decode thread
// writes, the audio thread reads (through soundSource(), a voice of the audio feature), neither ever waits for the
// other, and any thread asks for the time.
//
// The clock is what the sound does: each read tells which seconds of the video it handed out, and time() goes through
// them at the pace of a steady clock, never past them. So a ring that ran dry, a device that stopped (the app in the
// background, an output unplugged) and a paused voice all hold the clock where the sound is, and the picture with it.
// At another rate the sound is stretched on its way out (setRate(), the audio feature's TimeStretch), and the clock runs
// through it at that pace: it is the video's time at any rate. The delay from there to the listener's ear isn't known
// (over Bluetooth 100 to 200 ms).
//
// A ring is one unbroken stretch of the video's time from `start` on (the decode thread fills gaps with silence): a seek
// makes another ring, so nothing is ever reset under the audio thread.
export module imlui.features.video.sound_ring;

import std;

import imlui.features.audio.mixer;
import imlui.features.audio.time_stretch;

export namespace imlui::video {

class SoundRing {
public:
    /// 0.3 s: what plays on while the decoder is late.
    static constexpr std::size_t capacity = static_cast<std::size_t>(audio::mixRate) * 3 / 10;
    /// At its start and once it ran dry, it is silent until this much is there (0.1 s) or no more comes: one longer
    /// pause instead of many short ones on a slow connection.
    static constexpr std::size_t resumeFrames = static_cast<std::size_t>(audio::mixRate) / 10;

    /// Seconds on a clock that never goes back, called on the audio thread and by time().
    using Clock = double (*)();

    SoundRing(double start, Clock clock);

    // ---- the decode thread

    [[nodiscard]] std::size_t room() const;
    /// Takes what there is room for of `samples` (stereo, interleaved, the mixer's rate): the frames taken.
    std::size_t write(std::span<const float> samples);
    /// The same with silence.
    std::size_t writeSilence(std::size_t frames);
    /// The video's time the next frame written is for.
    [[nodiscard]] double writtenUntil() const;
    /// Nothing more comes: the voice ends after what is there. For good.
    void finish();
    /// Nothing more comes for now, as its writer waits for something else (the picture's queue): a dry ring gives what
    /// little it has.
    void setWriterWaits(bool waits) { m_writerWaits.store(waits); }

    // ---- the main thread

    /// The rate (audio::heldRate()) from the next read on.
    void setRate(double rate);

    // ---- the audio thread

    /// Fills `out` with `frames` frames, silence for those not there. Fewer once finish() was called and all is read.
    std::size_t read(float* out, std::size_t frames);

    // ---- any thread

    /// The video's time now, by the sound.
    [[nodiscard]] double time() const;
    /// The video's time up to which the sound was heard, or is about to be: time() is on its way there.
    [[nodiscard]] double handedUntil() const;
    /// finish() was called and all of it heard.
    [[nodiscard]] bool drained() const;

private:
    /// The next `frames` of those written before `written`, as many as there are.
    std::size_t take(float* out, std::size_t frames, std::uint64_t written);
    /// The last read gave `frames` frames of sound, from the frame `from` of the video's to `until`.
    void publish(double from, double until, std::size_t frames);

    double m_start;
    Clock m_clock;
    std::vector<float> m_samples;
    std::atomic<std::uint64_t> m_written{0}; ///< frames, ever
    std::atomic<std::uint64_t> m_read{0};
    std::atomic<bool> m_finished{false};
    std::atomic<bool> m_writerWaits{false};
    bool m_dry = true; ///< the audio thread's
    std::unique_ptr<audio::TimeStretch> m_stretch; ///< the main thread's to make, then the audio thread's
    std::atomic<audio::TimeStretch*> m_stretches{nullptr}; ///< it, from the first rate but 1 on
    bool m_stretching = false; ///< the audio thread's: it has begun with it
    std::atomic<double> m_rate{1};
    // What the last read handed out, and when: a seqlock (odd while it's written), as the audio thread may not wait.
    std::atomic<std::uint32_t> m_stamp{0};
    std::atomic<double> m_from{0};
    std::atomic<double> m_until{0};
    std::atomic<double> m_pace{1}; ///< the video's frames in one of the sound's
    std::atomic<double> m_at{0};
};

/// The ring as a voice's source.
[[nodiscard]] std::unique_ptr<audio::Source> soundSource(std::shared_ptr<SoundRing> ring);

/// Interleaved samples of `frames` frames.
[[nodiscard]] constexpr std::size_t sampleCount(std::size_t frames) {
    return frames * static_cast<std::size_t>(audio::mixChannels);
}

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

class RingSource final : public audio::Source {
public:
    explicit RingSource(std::shared_ptr<SoundRing> ring) : m_ring{std::move(ring)} {}
    std::size_t read(float* out, std::size_t frames) override { return m_ring->read(out, frames); }
    bool seek(std::uint64_t) override { return false; }
    [[nodiscard]] std::optional<std::uint64_t> length() const override { return std::nullopt; }

private:
    std::shared_ptr<SoundRing> m_ring;
};

} // namespace

SoundRing::SoundRing(double start, Clock clock)
    : m_start{start}, m_clock{clock}, m_samples(sampleCount(capacity)) {}

std::size_t SoundRing::room() const {
    return capacity - static_cast<std::size_t>(m_written.load(std::memory_order_relaxed) -
                                               m_read.load(std::memory_order_acquire));
}

std::size_t SoundRing::write(std::span<const float> samples) {
    const std::size_t frames = std::min(samples.size() / sampleCount(1), room());
    const std::uint64_t written = m_written.load(std::memory_order_relaxed);
    const auto at = static_cast<std::size_t>(written % capacity);
    const std::size_t first = std::min(frames, capacity - at);
    std::ranges::copy(samples.first(sampleCount(first)), m_samples.data() + sampleCount(at));
    std::ranges::copy(samples.subspan(sampleCount(first), sampleCount(frames - first)), m_samples.data());
    m_written.store(written + frames, std::memory_order_release);
    return frames;
}

std::size_t SoundRing::writeSilence(std::size_t frames) {
    static constexpr std::array<float, 128> silence{};
    std::size_t done = 0;
    while (done < frames) {
        const std::size_t n = write(std::span{silence}.first(std::min(silence.size(), sampleCount(frames - done))));
        if (n == 0) break;
        done += n;
    }
    return done;
}

double SoundRing::writtenUntil() const {
    return m_start + static_cast<double>(m_written.load(std::memory_order_relaxed)) / audio::mixRate;
}

void SoundRing::finish() { m_finished.store(true, std::memory_order_release); }

void SoundRing::setRate(double rate) {
    rate = audio::heldRate(rate);
    if (rate != 1 && !m_stretch) {
        m_stretch = std::make_unique<audio::TimeStretch>();
        m_stretches.store(m_stretch.get(), std::memory_order_release);
    }
    m_rate.store(rate);
}

std::size_t SoundRing::take(float* out, std::size_t frames, std::uint64_t written) {
    const std::uint64_t from = m_read.load(std::memory_order_relaxed);
    const std::size_t got = std::min(static_cast<std::size_t>(written - from), frames);
    const auto at = static_cast<std::size_t>(from % capacity);
    const std::size_t first = std::min(got, capacity - at);
    std::copy_n(m_samples.data() + sampleCount(at), sampleCount(first), out);
    std::copy_n(m_samples.data(), sampleCount(got - first), out + sampleCount(first));
    m_read.store(from + got, std::memory_order_release);
    return got;
}

std::size_t SoundRing::read(float* out, std::size_t frames) {
    const bool finished = m_finished.load(std::memory_order_acquire); // before m_written: then that is the last of it
    const std::uint64_t written = m_written.load(std::memory_order_acquire);
    const bool scarce = finished || m_writerWaits.load(); // what is there is all there is
    audio::TimeStretch* const stretch = m_stretches.load(std::memory_order_acquire);
    if (stretch && !std::exchange(m_stretching, true))
        stretch->restart(static_cast<double>(m_read.load(std::memory_order_relaxed)));
    // The stretcher reads ahead: what it holds isn't heard yet.
    const double from = stretch ? stretch->position() : static_cast<double>(m_read.load(std::memory_order_relaxed));
    std::size_t got = 0;
    if (!m_dry || scarce || static_cast<double>(written) - from >= static_cast<double>(resumeFrames)) {
        const auto next = [this, written](float* to, std::size_t n) { return take(to, n, written); };
        got = stretch ? stretch->read(out, frames, m_rate.load(), next, scarce) : take(out, frames, written);
    }
    m_dry = got < frames;
    const double until = stretch ? stretch->position() : from + static_cast<double>(got);
    if (got > 0 || !finished) publish(from, until, got);
    if (finished && got < frames) return got;
    std::fill_n(out + sampleCount(got), sampleCount(frames - got), 0.0f);
    return frames;
}

void SoundRing::publish(double from, double until, std::size_t frames) {
    const std::uint32_t stamp = m_stamp.load(std::memory_order_relaxed);
    m_stamp.store(stamp + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    m_from.store(from, std::memory_order_relaxed);
    m_until.store(until, std::memory_order_relaxed);
    m_pace.store(frames > 0 ? (until - from) / static_cast<double>(frames) : 1.0, std::memory_order_relaxed);
    m_at.store(m_clock(), std::memory_order_relaxed);
    m_stamp.store(stamp + 2, std::memory_order_release);
}

double SoundRing::time() const {
    double from = 0;
    double until = 0;
    double pace = 1;
    double at = 0;
    while (true) {
        const std::uint32_t stamp = m_stamp.load(std::memory_order_acquire);
        from = m_from.load(std::memory_order_relaxed);
        until = m_until.load(std::memory_order_relaxed);
        pace = m_pace.load(std::memory_order_relaxed);
        at = m_at.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (stamp % 2 == 0 && stamp == m_stamp.load(std::memory_order_relaxed)) break;
    }
    const double played = std::max(0.0, m_clock() - at) * audio::mixRate * pace;
    return m_start + std::min(from + played, until) / audio::mixRate;
}

double SoundRing::handedUntil() const {
    return m_start + m_until.load(std::memory_order_acquire) / audio::mixRate;
}

bool SoundRing::drained() const {
    return m_finished.load(std::memory_order_acquire) &&
           m_until.load() >= static_cast<double>(m_written.load());
}

std::unique_ptr<audio::Source> soundSource(std::shared_ptr<SoundRing> ring) {
    return std::make_unique<RingSource>(std::move(ring));
}

} // namespace imlui::video
