// When captured sound was heard. A microphone hands its samples over in blocks, without a time that means anything
// elsewhere: what is known is how many came, and when. The clock makes the time of a sample from both, on the
// computer's steady clock (captureNow()), which whatever else is recorded can be put on too: a camera's pictures, by
// another CaptureClock that is given the camera's own time of a picture as its `position`.
//
// A block is never early, and often late by what the system was doing: the least late ones of the last second tell
// where the source is, and the time follows them so slowly that neither a late block nor the few samples a sound card's
// own clock gains or loses in a minute are seen in it.
export module imlui.features.microphone.capture_clock;

import std;

export namespace imlui::microphone {

/// Seconds on the clock that captured sound is timed with: std::chrono::steady_clock. Any thread.
[[nodiscard]] double captureNow();

/// One source's. One thread at a time.
class CaptureClock {
public:
    /// What the source gave until `position` (seconds on its own clock, only growing) is here at `now`: when that
    /// moment was. Never earlier than the call before said.
    double at(double position, double now);
    /// How many seconds are missing: what comes is steadily that much later than it should, so the source left
    /// something out. The caller counts them into its `position` from the next at() on; they aren't told twice.
    [[nodiscard]] double takeMissing();

private:
    struct Least {
        double since = 0;
        double lateness = std::numeric_limits<double>::infinity(); ///< now - position
    };
    Least m_window;
    Least m_windowBefore;
    std::optional<double> m_offset; ///< what `position` is to be moved by
    double m_position = 0;
    double m_time = 0;
    double m_missing = 0;
};

} // namespace imlui::microphone

module :private;

namespace imlui::microphone {

namespace {

/// The least late block is looked for among those of the last one to two of these (seconds).
constexpr double lookedAt = 0.5;
/// How fast the time may be corrected: seconds in a second. Forward it follows a sound card's clock, which is off by a
/// ten thousandth; back, a first block that came late.
constexpr double slewForward = 0.01;
constexpr double slewBack = 0.1;
/// Later than this for as long as is looked at, something is missing.
constexpr double missingFrom = 0.1;

} // namespace

double captureNow() {
    return std::chrono::duration<double>{std::chrono::steady_clock::now().time_since_epoch()}.count();
}

double CaptureClock::at(double position, double now) {
    const double lateness = now - position;
    if (!m_offset) {
        m_offset = lateness;
        m_window = {.since = now};
        m_position = position;
        m_time = now;
    }
    if (now - m_window.since >= lookedAt) {
        m_windowBefore = m_window;
        m_window = {.since = now};
    }
    m_window.lateness = std::min(m_window.lateness, lateness);
    const double passed = std::max(position - m_position, 0.0);
    m_position = position;
    const double least = std::min(m_window.lateness, m_windowBefore.lateness);
    if (std::isfinite(m_windowBefore.lateness) && least - *m_offset > missingFrom) {
        m_missing = least - *m_offset;
        // As if they had been counted all along.
        m_window.lateness -= m_missing;
        m_windowBefore.lateness -= m_missing;
        m_position += m_missing;
        m_time = std::max(m_time, m_position + *m_offset);
        return m_time;
    }
    *m_offset += std::clamp(least - *m_offset, -slewBack * passed, slewForward * passed);
    m_time = std::max(m_time, position + *m_offset);
    return m_time;
}

double CaptureClock::takeMissing() { return std::exchange(m_missing, 0.0); }

} // namespace imlui::microphone
