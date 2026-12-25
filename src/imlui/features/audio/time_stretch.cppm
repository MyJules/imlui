// TimeStretch: sound played faster or slower at its own pitch (AudioPlayer's and Video's `playbackRate`). miniaudio has
// only a resampler, which would change the pitch with the pace.
//
// WSOLA (waveform similarity overlap-add). The output is made of steps of 10 ms. Each crossfades from what naturally
// follows the piece before it to a piece from about where the sound is to be by now: of the places within 15 ms of that
// one, the one whose waveform is most like what naturally follows, so the periods of a voice or a tone line up. While
// what follows is itself near enough it goes on, unspliced; when not, the new piece is at least 3 ms from it, as the
// places right next to it are always the most alike, and creeping along with them would be a resampler. The two pieces
// are alike, so their gains add up to 1 (a raised cosine). The likeness (a normalized correlation over 20 ms, both channels) is looked for among samples averaged
// by four, then refined at the full rate around the best: some 100,000 multiplications a step instead of 2.7 million.
//
// position() is where the sound is to be, not where the piece is from: exact on average, and never more than 15 ms off.
//
// At rate 1 it hands the input through untouched. A change of the rate is heard at the next step. Back at 1 one step
// leads to the exact place.
//
// Used by one thread at a time (the audio thread); only the constructor allocates.
export module imlui.features.audio.time_stretch;

import std;

import imlui.features.audio.mix_format;

export namespace imlui::audio {

/// The rates there are: outside, speech falls apart.
inline constexpr double minRate = 0.25;
inline constexpr double maxRate = 4.0;
/// `rate` held to them; 1 for one that isn't a number.
[[nodiscard]] constexpr double heldRate(double rate) {
    return rate != rate ? 1.0 : std::clamp(rate, minRate, maxRate); // NOLINT(misc-redundant-expression): NaN
}

class TimeStretch {
public:
    /// The input: fills in up to so many frames (interleaved, mixChannels), the frames written. Called for what comes
    /// next, each frame once.
    using Input = std::function<std::size_t(float*, std::size_t)>;

    TimeStretch();

    /// Forgets what it holds: the input goes on at `frame`, which is what position() counts from.
    void restart(double frame);
    /// Fills `out` with up to `frames` frames of `input` at `rate` (heldRate()). When the input gives less than it asks
    /// for, it goes on with what there is and at last gives fewer frames (`drains`: the input is at its end), or gives
    /// fewer at once, to go on without a gap when there is more.
    std::size_t read(float* out, std::size_t frames, double rate, const Input& input, bool drains);
    /// The input's frame the next one read is of.
    [[nodiscard]] double position() const;

private:
    static constexpr std::size_t channels = static_cast<std::size_t>(mixChannels);
    static constexpr std::int64_t step = mixRate / 100;           ///< frames made at once
    static constexpr std::int64_t compared = 2 * step;            ///< frames two pieces are compared over
    static constexpr std::int64_t tolerance = mixRate * 3 / 200;  ///< how far from its place a piece may be
    static constexpr std::int64_t leastJump = mixRate * 3 / 1000; ///< a new piece's distance from what follows
    static constexpr std::int64_t coarse = 4;                     ///< samples averaged for the first search
    /// More than lies between the first and the last frame a step looks at, at any rate.
    static constexpr std::int64_t kept = 8192;

    /// The kept input's sample; 0 where there is none.
    [[nodiscard]] float sample(std::int64_t frame, std::size_t channel) const;
    [[nodiscard]] std::int64_t end() const { return m_first + m_count; }
    /// Has the input's frames up to `until`, and lets those before `from` go. False when there are fewer.
    bool fetch(std::int64_t from, std::int64_t until, const Input& input);
    /// The next step into m_made. False: the input is short of it.
    bool make(double rate, const Input& input, bool drains);
    [[nodiscard]] std::int64_t mostAlike(std::int64_t around);
    [[nodiscard]] double likeness(std::int64_t place) const;
    /// The kept input from `frame` on, which is there.
    [[nodiscard]] const float* data(std::int64_t frame) const {
        return m_input.data() + static_cast<std::size_t>(frame - m_first) * channels;
    }

    std::vector<float> m_input;  ///< interleaved, from m_first on
    std::int64_t m_first = 0;
    std::int64_t m_count = 0;
    std::vector<float> m_made;   ///< a step
    std::size_t m_madeFrames = 0;
    std::size_t m_taken = 0;     ///< of them
    double m_madeAt = 0;         ///< where they are from, by m_madeRate
    double m_madeRate = 1;
    double m_at = 0;             ///< where the next step is to be
    std::int64_t m_next = 0;     ///< what naturally follows the last step
    std::vector<float> m_fade;   ///< the gain of a step's new piece
    std::vector<float> m_wanted; ///< mostAlike()'s: averaged samples of m_next's piece, and of all candidates
    std::vector<float> m_among;
};

} // namespace imlui::audio

module :private;

namespace imlui::audio {

namespace {

/// How alike `size` samples are to another piece's: their correlation over the other's loudness. In lanes, which the
/// compiler makes vectors of (it may not reorder a plain sum of floats).
double correlation(const float* a, const float* b, std::size_t size) {
    constexpr std::size_t lanes = 8;
    std::array<float, lanes> both{};
    std::array<float, lanes> ofB{};
    for (std::size_t i = 0; i + lanes <= size; i += lanes)
        for (std::size_t j = 0; j < lanes; ++j) {
            both[j] += a[i + j] * b[i + j];
            ofB[j] += b[i + j] * b[i + j];
        }
    const auto sum = [](const std::array<float, lanes>& of) {
        return static_cast<double>(std::accumulate(of.begin(), of.end(), 0.0F));
    };
    return sum(both) / std::sqrt(sum(ofB) + 1e-9);
}

} // namespace

TimeStretch::TimeStretch()
    : m_input(static_cast<std::size_t>(kept) * channels), m_made(static_cast<std::size_t>(step) * channels),
      m_wanted(static_cast<std::size_t>(compared / coarse) * channels),
      m_among(static_cast<std::size_t>((compared + 2 * tolerance) / coarse) * channels) {
    m_fade.reserve(static_cast<std::size_t>(step));
    for (std::int64_t i = 0; i < step; ++i)
        m_fade.push_back(static_cast<float>(
            0.5 - 0.5 * std::cos(std::numbers::pi * static_cast<double>(i) / static_cast<double>(step))));
}

void TimeStretch::restart(double frame) {
    m_next = std::llround(frame);
    m_at = static_cast<double>(m_next);
    m_first = m_next;
    m_count = 0;
    m_madeFrames = m_taken = 0;
    m_madeAt = m_at;
}

double TimeStretch::position() const {
    if (m_taken == m_madeFrames) return m_at;
    return std::min(m_madeAt + static_cast<double>(m_taken) * m_madeRate, m_at);
}

float TimeStretch::sample(std::int64_t frame, std::size_t channel) const {
    if (frame < m_first || frame >= end()) return 0;
    return data(frame)[channel];
}

bool TimeStretch::fetch(std::int64_t from, std::int64_t until, const Input& input) {
    if (from > m_first) { // moved to the front: a step needs little more than what stays
        const std::int64_t gone = std::min(from - m_first, m_count);
        std::copy_n(data(m_first + gone), static_cast<std::size_t>(m_count - gone) * channels, m_input.data());
        m_first += gone;
        m_count -= gone;
    }
    while (end() < until) {
        const std::size_t got = input(m_input.data() + static_cast<std::size_t>(m_count) * channels,
                                      static_cast<std::size_t>(until - end()));
        if (got == 0) return false;
        m_count += static_cast<std::int64_t>(got);
    }
    return true;
}

double TimeStretch::likeness(std::int64_t place) const {
    if (place < m_first || place + compared > end() || m_next + compared > end()) return -2;
    return correlation(data(m_next), data(place), static_cast<std::size_t>(compared) * channels);
}

std::int64_t TimeStretch::mostAlike(std::int64_t around) {
    const std::int64_t first = std::max(around - tolerance, m_first);
    const auto average = [this](std::int64_t from, std::size_t count, std::vector<float>& into) {
        for (std::size_t i = 0; i < count; ++i)
            for (std::size_t c = 0; c < channels; ++c) {
                float sum = 0;
                for (std::int64_t k = 0; k < coarse; ++k)
                    sum += sample(from + static_cast<std::int64_t>(i) * coarse + k, c);
                into[i * channels + c] = sum;
            }
    };
    constexpr auto pieces = static_cast<std::size_t>(compared / coarse);
    const auto places = static_cast<std::size_t>((around + tolerance - first) / coarse);
    average(m_next, pieces, m_wanted);
    average(first, places + pieces, m_among);
    double most = 0; // nothing is alike: silence, the very place
    std::int64_t best = around;
    for (std::size_t i = 0; i < places; ++i) {
        const std::int64_t place = first + static_cast<std::int64_t>(i) * coarse;
        if (std::abs(place - m_next) < leastJump) continue;
        const double is = correlation(m_wanted.data(), m_among.data() + i * channels, pieces * channels);
        if (is <= most) continue;
        most = is;
        best = place;
    }
    // At the full rate; short of input near the end, what the first search found.
    const std::int64_t found = best;
    double closest = likeness(found);
    for (std::int64_t place = std::max(found - coarse + 1, first); place < found + coarse; ++place) {
        const double is = likeness(place);
        if (is <= closest) continue;
        closest = is;
        best = place;
    }
    return best;
}

bool TimeStretch::make(double rate, const Input& input, bool drains) {
    const std::int64_t at = std::llround(m_at);
    // What is looked at: what follows the last step, and every place the new piece may be from.
    if (!fetch(std::min(m_next, at - tolerance), std::max(m_next, at + tolerance) + compared, input) && !drains)
        return false;
    const double left = static_cast<double>(end()) - m_at;
    if (left <= 0) return false;
    const auto frames = std::min(step, static_cast<std::int64_t>(std::ceil(left / rate)));

    std::int64_t from = at; // back at 1: the exact place
    if (rate != 1) from = std::abs(m_next - at) <= tolerance ? m_next : mostAlike(at);
    for (std::int64_t i = 0; i < frames; ++i) {
        const float in = m_fade[static_cast<std::size_t>(i * step / frames)];
        for (std::size_t c = 0; c < channels; ++c) {
            const float was = sample(m_next + i, c);
            m_made[static_cast<std::size_t>(i) * channels + c] = was + (sample(from + i, c) - was) * in;
        }
    }
    m_madeFrames = static_cast<std::size_t>(frames);
    m_taken = 0;
    m_madeAt = m_at;
    m_madeRate = rate;
    m_next = from + frames;
    m_at = std::min(m_at + static_cast<double>(frames) * rate, static_cast<double>(end()));
    if (rate == 1) m_at = static_cast<double>(m_next = std::min(m_next, end()));
    return true;
}

std::size_t TimeStretch::read(float* out, std::size_t frames, double rate, const Input& input, bool drains) {
    std::size_t done = 0;
    while (done < frames) {
        if (m_taken < m_madeFrames) {
            const std::size_t n = std::min(frames - done, m_madeFrames - m_taken);
            std::copy_n(m_made.data() + m_taken * channels, n * channels, out + done * channels);
            m_taken += n;
            done += n;
        } else if (rate == 1 && m_at == static_cast<double>(m_next)) {
            // Untouched: first what it holds, then from the input straight into `out`.
            const auto held = static_cast<std::size_t>(std::max<std::int64_t>(end() - m_next, 0));
            std::size_t n = std::min(frames - done, held);
            if (n > 0) {
                std::copy_n(data(m_next), n * channels, out + done * channels);
            } else {
                n = input(out + done * channels, frames - done);
                if (n == 0) break;
                m_first = m_next + static_cast<std::int64_t>(n);
                m_count = 0;
            }
            m_next += static_cast<std::int64_t>(n);
            m_at = static_cast<double>(m_next);
            done += n;
        } else if (!make(rate, input, drains)) {
            break;
        }
    }
    return done;
}

} // namespace imlui::audio
