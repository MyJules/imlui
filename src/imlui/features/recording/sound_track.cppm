// The sound of a recording as its file has it: one sample after the other from the recording's start, made of blocks
// that each have a time and may be missing, late, or come from a sound card whose clock is a little off.
export module imlui.features.recording.sound_track;

import std;

import imlui.features.audio.capture;
import imlui.features.audio.mix_format;

export namespace imlui::recording {

/// 16 bits a sample, interleaved, 48000 frames a second. One thread at a time.
class SoundTrack {
public:
    /// `start`: the time of the recording's first picture, on the blocks' clock.
    SoundTrack(double start, int channels) : m_start{start}, m_channels{static_cast<std::size_t>(channels)} {}

    /// Appends what `block` adds to `out`: silence before it where sound is missing, and nothing of it that is before
    /// the start or that the track has already. A block that is off by less than that is a clock's drift: it is made up
    /// for by a sample left out or said twice.
    void add(const audio::SoundBlock& block, std::vector<std::int16_t>& out);
    /// Appends silence up to `time`.
    void silenceUntil(double time, std::vector<std::int16_t>& out);
    /// Up to when there is sound, on the blocks' clock.
    [[nodiscard]] double until() const;

private:
    void silence(std::int64_t frames, std::vector<std::int16_t>& out);

    double m_start;
    std::size_t m_channels;
    std::int64_t m_frames = 0; ///< given
};

} // namespace imlui::recording

module :private;

namespace imlui::recording {

namespace {

/// Off by more than this, sound is missing or there twice.
constexpr double soundGap = 0.05;
/// Off by less, it is as it should be. One sample a block (of 480) makes up for 2 in a thousand; clocks are off by 1 in
/// ten thousand.
constexpr double soundDrift = 0.002;

} // namespace

double SoundTrack::until() const { return m_start + static_cast<double>(m_frames) / audio::mixRate; }

void SoundTrack::silence(std::int64_t frames, std::vector<std::int16_t>& out) {
    if (frames <= 0) return;
    out.insert(out.end(), static_cast<std::size_t>(frames) * m_channels, 0);
    m_frames += frames;
}

void SoundTrack::silenceUntil(double time, std::vector<std::int16_t>& out) {
    silence(std::llround((time - until()) * audio::mixRate), out);
}

void SoundTrack::add(const audio::SoundBlock& block, std::vector<std::int16_t>& out) {
    std::vector<std::int16_t> samples(block.samples.size() / sizeof(std::int16_t));
    std::memcpy(samples.data(), block.samples.data(), samples.size() * sizeof(std::int16_t));
    std::size_t frames = samples.size() / m_channels;
    if (frames == 0) return;
    std::size_t from = 0;
    const double off = block.time - until();
    if (off > soundGap || (m_frames == 0 && off > 0)) {
        silence(std::llround(off * audio::mixRate), out);
    } else if (off < -soundGap || (m_frames == 0 && off < 0)) {
        from = std::min(frames, static_cast<std::size_t>(std::llround(-off * audio::mixRate)));
    } else if (off < -soundDrift) {
        from = 1;
    } else if (off > soundDrift) { // the first one twice
        out.insert(out.end(), samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(m_channels));
        ++m_frames;
    }
    frames -= from;
    out.insert(out.end(), samples.begin() + static_cast<std::ptrdiff_t>(from * m_channels),
               samples.begin() + static_cast<std::ptrdiff_t>((from + frames) * m_channels));
    m_frames += static_cast<std::int64_t>(frames);
}

} // namespace imlui::recording
