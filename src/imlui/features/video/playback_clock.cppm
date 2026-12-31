// PlaybackClock: the time of what plays, for the pictures to follow, and which place in the video it is.
//
// With sound that plays, the time is the sound's (SoundRing::time()): the picture follows it and never the other way
// round. Without (no sound track, no output device) the app's clock drives it (advance()), as far as its caller lets
// it. Both are the video's time and run at its rate: the ring stretches the sound. What is asked for in real time (the
// next frame, a wait) is divided by it. A pause holds the clock where it is (hold()): the ring's own runs on through
// the sound the device had already taken.
//
// A start() is where a seek, or the source, begins. From there on the clock only rises: a loop goes on in it, and its
// rounds tell where in the video a time is.
export module imlui.features.video.playback_clock;

import std;

import imlui.features.video.sound_ring;
import imlui.runtime.clock;

export namespace imlui::video {

/// What plays, or is to be shown, that waits this long (seconds) for the decode thread is buffering.
inline constexpr double bufferingAfter = 0.3;

/// Main thread only. `appTime`: seconds on the app's clock (clockTime()).
class PlaybackClock {
public:
    /// A stretch of the clock along which the video's time goes on: from the start, then one per loop.
    struct Round {
        double at = 0;    ///< on the clock
        double place = 0; ///< in the video
    };

    explicit PlaybackClock(double rate) : m_rate{rate} {}

    /// Runs from `place` on, which is its time there too. `ring`: the sound from there, once there is any; null for a
    /// source without.
    void start(double place, const std::shared_ptr<SoundRing>& ring, double appTime);
    /// Whether there is sound to follow; false at first.
    void setHasSound(bool has) { m_hasSound = has; }
    /// No output device takes the sound: the app's clock goes on from where it is. False: one may be there by now,
    /// from the next start() on.
    void setSilent(bool silent);
    [[nodiscard]] bool silent() const { return m_silent; }
    /// Whether it is the sound's.
    [[nodiscard]] bool soundPaces() const { return m_hasSound && !m_silent; }

    [[nodiscard]] double now() const;
    /// Stops it where it is, until release() or start().
    void hold() { m_held = now(); }
    void release() { m_held.reset(); }
    /// Without sound: goes on by `seconds` of the app's, no further than `until`.
    void advance(double seconds, double until);
    void setRate(double rate);
    [[nodiscard]] double rate() const { return m_rate; }

    /// Where in the video `time` is.
    [[nodiscard]] double placeAt(double time) const;
    void setRounds(const std::vector<Round>& rounds) { m_rounds = rounds; }
    [[nodiscard]] const Round& lastRound() const { return m_rounds.back(); }
    /// Where on the clock the round after the one it is in begins; nullopt when none is known yet.
    [[nodiscard]] std::optional<double> nextRound() const;

    /// now(), and notes whether it moved since the last look().
    double look(double appTime);
    /// When it did last.
    [[nodiscard]] double movedAt() const { return m_movedAt; }
    /// Whether it stood for `bufferingAfter` by the last look(), at `appTime`, for want of something to play.
    [[nodiscard]] bool starved(double appTime) const {
        return appTime - m_movedAt > bufferingAfter && m_nextMove.over();
    }
    /// It isn't expected to have moved before `appTime`.
    void setMovedAt(double appTime) {
        m_movedAt = appTime;
        m_nextMove = DeviceWait{bufferingAfter};
    }

private:
    std::shared_ptr<SoundRing> m_ring;
    double m_steady = 0;          ///< the clock without sound
    std::optional<double> m_held; ///< where a pause stopped it, until it plays or seeks
    std::vector<Round> m_rounds;
    double m_rate = 1;
    double m_lastLook = 0;
    double m_movedAt = 0; ///< app time
    DeviceWait m_nextMove;
    bool m_hasSound = false;
    bool m_silent = false;
};

} // namespace imlui::video

module :private;

namespace imlui::video {

void PlaybackClock::start(double place, const std::shared_ptr<SoundRing>& ring, double appTime) {
    m_held.reset();
    m_steady = place;
    m_rounds.assign(1, {.at = place, .place = place});
    m_lastLook = place;
    setMovedAt(appTime);
    m_ring = ring;
    if (m_ring) m_ring->setRate(m_rate);
}

void PlaybackClock::setSilent(bool silent) {
    if (silent) m_steady = now();
    m_silent = silent;
}

double PlaybackClock::now() const {
    if (m_held) return *m_held;
    return soundPaces() && m_ring ? m_ring->time() : m_steady;
}

void PlaybackClock::advance(double seconds, double until) {
    if (soundPaces() || seconds <= 0) return;
    m_steady = std::clamp(until, m_steady, m_steady + seconds * m_rate);
}

void PlaybackClock::setRate(double rate) {
    m_rate = rate;
    if (m_ring) m_ring->setRate(rate);
}

double PlaybackClock::placeAt(double time) const {
    Round now = m_rounds.empty() ? Round{} : m_rounds.front();
    for (const Round& round : m_rounds)
        if (round.at <= time) now = round;
    return now.place + std::max(0.0, time - now.at);
}

std::optional<double> PlaybackClock::nextRound() const {
    const double time = now();
    const auto next = std::ranges::find_if(m_rounds, [&](const Round& round) { return round.at > time; });
    return next == m_rounds.end() ? std::nullopt : std::optional{next->at};
}

double PlaybackClock::look(double appTime) {
    const double time = now();
    if (time != std::exchange(m_lastLook, time)) setMovedAt(appTime);
    return time;
}

} // namespace imlui::video
