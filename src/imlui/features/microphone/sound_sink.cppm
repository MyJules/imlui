// The sound of a microphone that is on, from the thread that brings it to those that want it. A backend
// (imlui.features.microphone.backend) hands a SoundSink what the device gives, in the device's own format; there
// it becomes the mixer's (48 kHz, stereo) and gets its time, and goes on as a level for a meter and to the
// SoundReaders, each of which a thread of its own empties: an encoder's.
//
// The two ends are apart since a microphone may take its time to be off: the sink is closed at once, and what the
// device still brings goes nowhere.
export module imlui.features.microphone.sound_sink;

import std;

import imlui.features.microphone.capture_clock;
import imlui.features.audio.converter;
import imlui.features.audio.mix_format;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;

export namespace imlui::microphone {

using audio::SampleFormat;

/// Why a microphone gives no sound.
enum class MicrophoneProblem {
    Failed,    ///< none of the others
    Busy,      ///< another app has it for itself
    Unplugged, ///< it was there and is gone
    Denied,    ///< the user or the system's settings don't allow it
};
struct MicrophoneFailure {
    MicrophoneProblem problem = MicrophoneProblem::Failed;
    std::string message{};
};

/// What a SoundReader gives its samples as: interleaved, always mixRate (48000) frames a second.
struct SoundWish {
    SampleFormat format = SampleFormat::F32; ///< F32 or S16
    int channels = audio::mixChannels;       ///< 1 or 2
};

/// A piece of sound, of a length the device chose (about 10 ms).
struct SoundBlock {
    /// When its first frame was heard: seconds on captureNow()'s clock. As near as the system lets it be known: later
    /// by what the device itself takes to hand sound over.
    double time = 0;
    /// The number of its first frame, 0 for the first one the reader got. It goes on where the block before ended, or
    /// further: then as much is missing, left out by a reader that was too slow, or by the device (which is noticed up
    /// to a second after it).
    std::uint64_t frame = 0;
    std::size_t frames = 0;
    std::vector<std::byte> samples{};
};

/// A microphone's sound from the moment it was asked for, to be taken on any one thread. What isn't taken waits, up to
/// ten seconds of it; then the oldest is left out.
class SoundReader {
public:
    explicit SoundReader(const SoundWish& wish) : m_wish{wish} {}

    /// The next block, waited for as long as `wait`; none came: nullopt. Once the microphone is off, by itself or
    /// because nobody wants it any more, and all blocks were taken: why.
    [[nodiscard]] std::expected<std::optional<SoundBlock>, MicrophoneFailure> read(std::chrono::milliseconds wait);
    /// From any thread: a read() returns without waiting, from now on.
    void cancel();

private:
    friend class SoundSink;

    struct Piece {
        double time = 0;
        std::uint64_t frame = 0;
        std::shared_ptr<const std::vector<float>> samples; ///< the mixer's format
    };

    void push(Piece piece);
    void end(MicrophoneFailure why);

    SoundWish m_wish;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<Piece> m_pieces;
    std::size_t m_held = 0; ///< frames in `m_pieces`
    std::optional<std::uint64_t> m_first;
    std::optional<MicrophoneFailure> m_ended;
    bool m_cancelled = false;
};

class SoundSink {
public:
    enum class Status {
        Asking,   ///< the system asks the user (a browser does when a microphone is opened)
        Starting, ///< no sound yet
        Running,
        Failed, ///< `failure`; it stays so
    };
    struct State {
        Status status = Status::Starting;
        int channels = 0; ///< the device's: 1 for most
        int rate = 0;     ///< the device's
        /// The id of the microphone where it turned out to be another than the one opened (a browser tells the ids only
        /// once its user allowed one). Empty: the one opened.
        std::string device{};
        MicrophoneFailure failure{};
    };

    // ---- the device's end: any thread, one at a time

    /// The system asks its user first.
    void asking();
    void starting();
    /// It is on, and what samples() brings is in this format.
    void opened(SampleFormat format, int channels, int rate, std::string device = {});
    /// Whole frames, the last of them heard at `now` (captureNow()) or a little before. Copied before this returns.
    void samples(std::span<const std::byte> samples, double now);
    /// There won't be any more.
    void failed(MicrophoneFailure why);
    /// Nobody wants it any more: the microphone is to be turned off.
    [[nodiscard]] bool closed() const { return m_closed; }

    // ---- the app's end: the main thread

    [[nodiscard]] State state() const;
    /// The largest sample since the last call, 0 to 1 or a little over.
    [[nodiscard]] float takePeak() { return m_peak.exchange(0.0F); }
    /// From now on, until the reader is gone or the microphone off.
    [[nodiscard]] std::shared_ptr<SoundReader> listen(const SoundWish& wish);
    /// Nobody wants it any more. Its readers are told.
    void close();

private:
    void become(Status status);
    void endReaders(const MicrophoneFailure& why);

    mutable std::mutex m_mutex;
    State m_state; ///< under the mutex, as the readers
    std::vector<std::weak_ptr<SoundReader>> m_readers;
    std::atomic<bool> m_closed = false;
    std::atomic<float> m_peak = 0.0F;
    // The device's end alone.
    std::unique_ptr<audio::StreamConverter> m_converter;
    CaptureClock m_clock;
    std::uint64_t m_frames = 0; ///< that came, with those that are missing
};

} // namespace imlui::microphone

module :private;

namespace imlui::microphone {

namespace {

constexpr auto channelsHere = static_cast<std::size_t>(audio::mixChannels);
/// The most frames that wait in a reader.
constexpr std::size_t readerHolds = static_cast<std::size_t>(audio::mixRate) * 10;

/// Posted from the device's thread: a wake alone renders no frame.
void askFrameForMicrophone() { requestFrame(); }

std::vector<std::byte> converted(std::span<const float> stereo, const SoundWish& wish) {
    std::vector<float> mono;
    std::span<const float> from = stereo;
    if (wish.channels == 1) {
        mono.reserve(stereo.size() / channelsHere);
        for (std::size_t i = 0; i + 1 < stereo.size(); i += channelsHere)
            mono.push_back((stereo[i] + stereo[i + 1]) * 0.5F);
        from = mono;
    }
    if (wish.format == SampleFormat::F32) return {std::from_range, std::as_bytes(from)};
    std::vector<std::int16_t> whole;
    whole.reserve(from.size());
    for (const float sample : from)
        whole.push_back(static_cast<std::int16_t>(std::lround(std::clamp(sample, -1.0F, 1.0F) * 32767.0F)));
    return {std::from_range, std::as_bytes(std::span{whole})};
}

} // namespace

// ---- SoundReader

void SoundReader::push(Piece piece) {
    {
        const std::scoped_lock lock{m_mutex};
        if (!m_first) m_first = piece.frame;
        piece.frame -= *m_first;
        m_held += piece.samples->size() / channelsHere;
        m_pieces.push_back(std::move(piece));
        while (m_held > readerHolds) {
            m_held -= m_pieces.front().samples->size() / channelsHere;
            m_pieces.pop_front();
        }
    }
    m_wake.notify_one();
}

void SoundReader::end(MicrophoneFailure why) {
    {
        const std::scoped_lock lock{m_mutex};
        if (!m_ended) m_ended = std::move(why);
    }
    m_wake.notify_all();
}

void SoundReader::cancel() {
    {
        const std::scoped_lock lock{m_mutex};
        m_cancelled = true;
    }
    m_wake.notify_all();
}

std::expected<std::optional<SoundBlock>, MicrophoneFailure> SoundReader::read(std::chrono::milliseconds wait) {
    Piece piece;
    {
        std::unique_lock lock{m_mutex};
        (void)m_wake.wait_for(lock, wait, [this] { return !m_pieces.empty() || m_ended || m_cancelled; });
        if (m_pieces.empty()) {
            if (m_ended) return std::unexpected{*m_ended};
            return std::nullopt;
        }
        piece = std::move(m_pieces.front());
        m_pieces.pop_front();
        m_held -= piece.samples->size() / channelsHere;
    }
    return SoundBlock{.time = piece.time,
                      .frame = piece.frame,
                      .frames = piece.samples->size() / channelsHere,
                      .samples = converted(*piece.samples, m_wish)};
}

// ---- SoundSink, the device's end

void SoundSink::become(Status status) {
    {
        const std::scoped_lock lock{m_mutex};
        if (m_state.status == status || m_state.status == Status::Failed) return;
        m_state.status = status;
    }
    if (!closed()) post(&askFrameForMicrophone);
}

void SoundSink::asking() { become(Status::Asking); }
void SoundSink::starting() { become(Status::Starting); }

void SoundSink::opened(SampleFormat format, int channels, int rate, std::string device) {
    m_converter = audio::makeStreamConverter(format, channels, rate);
    if (!m_converter)
        return failed({.message = std::format("its sound can't be used ({} channels, {} Hz)", channels, rate)});
    const std::scoped_lock lock{m_mutex};
    m_state.channels = channels;
    m_state.rate = rate;
    m_state.device = std::move(device);
}

void SoundSink::samples(std::span<const std::byte> samples, double now) {
    if (closed() || !m_converter) return;
    auto sound = std::make_shared<std::vector<float>>();
    m_converter->convert(samples, *sound);
    const std::size_t frames = sound->size() / channelsHere;
    if (frames == 0) return;
    const double end = m_clock.at(static_cast<double>(m_frames + frames) / audio::mixRate, now);
    m_frames += static_cast<std::uint64_t>(std::llround(m_clock.takeMissing() * audio::mixRate));
    const SoundReader::Piece piece{
        .time = end - static_cast<double>(frames) / audio::mixRate, .frame = m_frames, .samples = sound};
    m_frames += frames;

    float peak = 0;
    for (const float sample : *sound)
        peak = std::max(peak, std::abs(sample));
    // Against a takePeak() meanwhile, which has had what was there before.
    for (float before = m_peak; before < peak && !m_peak.compare_exchange_weak(before, peak);) {}

    {
        const std::scoped_lock lock{m_mutex};
        std::erase_if(m_readers, [&](const std::weak_ptr<SoundReader>& weak) {
            const auto reader = weak.lock();
            if (reader) reader->push(piece);
            return !reader;
        });
    }
    become(Status::Running);
}

void SoundSink::failed(MicrophoneFailure why) {
    {
        const std::scoped_lock lock{m_mutex};
        if (m_state.status == Status::Failed) return;
        m_state.status = Status::Failed;
        m_state.failure = why;
    }
    endReaders(why);
    if (!closed()) post(&askFrameForMicrophone);
}

void SoundSink::endReaders(const MicrophoneFailure& why) {
    const std::scoped_lock lock{m_mutex};
    for (const auto& weak : m_readers)
        if (const auto reader = weak.lock()) reader->end(why);
    m_readers.clear();
}

// ---- and the app's

SoundSink::State SoundSink::state() const {
    const std::scoped_lock lock{m_mutex};
    return m_state;
}

std::shared_ptr<SoundReader> SoundSink::listen(const SoundWish& wish) {
    auto reader = std::make_shared<SoundReader>(wish);
    const std::scoped_lock lock{m_mutex};
    if (m_state.status == Status::Failed)
        reader->end(m_state.failure);
    else
        m_readers.push_back(reader);
    return reader;
}

void SoundSink::close() {
    m_closed = true;
    endReaders({.message = "the microphone was turned off"});
}

} // namespace imlui::microphone
