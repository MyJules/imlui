// The feeder: a player's decode thread. It takes pictures and sound from the decoder (through
// imlui.features.video.source_reader) in the order of their times and puts each where there is room, the pictures into
// the FrameQueue and the sound into the SoundRing, for the generation the main thread wants
// (imlui.features.video.player_state), until its end or the next one.
//
// Ahead of the clock. A full queue or ring holds the thread back; where neither is filled (sound alone without a
// device) it waits for the clock itself.
//
// A decoder slower than the video. One that follows the player's Pace lets the sound go ahead when it is about to run
// out, and leaves out pictures from key frame to key frame: the sound plays on with fewer pictures, shown late rather
// than not at all, those before the place of a seek too. With one that doesn't, or without sound, the clock waits.
// After a seek the sound waits a second (soundPatience) for the first picture. The seek itself doesn't wait for the
// picture under way: such a decoder is told to give its sound, which goes nowhere.
//
// The decoder lands at or before a place, and the thread skips what lies between. A loop needs no generation: the
// thread goes back to the start by itself (a source that can't seek is opened again: SourceReader::startOver()) and the
// times rise on, the clock's rounds telling where in the video they are.
//
// Another sound track goes on in the same ring: the decoder is sent back to where the sound written ends, or to the
// last picture it gave if that is before, and what came already is skipped. The pictures that wait are shown meanwhile,
// so only one far behind its key frame, or a slow server, is noticed.
export module imlui.features.video.feeder;

import std;

import imlui.features.audio.mixer;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.playback_clock;
import imlui.features.video.player_state;
import imlui.features.video.queue;
import imlui.features.video.sound_ring;
import imlui.features.video.source_reader;

export namespace imlui::video {

/// The decode thread's work: opens the source with PlayerState::decoder, made for `choice`, and feeds each generation,
/// until the player is closed or it can't go on. The decoder is still there then.
void runFeeder(PlayerState& shared, DecoderChoice choice);

/// Whether a picture is left out for the sound's sake, on a PC too slow for every one: getting one ready takes `cost`
/// seconds of the thread that also feeds the sound, `ahead` is how long what is fed lasts, `sinceLast` how much of the
/// video passed since the last one shown. Some always come: at most every other moment goes into them.
[[nodiscard]] constexpr bool pictureGivesWay(double ahead, double sinceLast, double cost) {
    const double bounded = std::min(cost, 0.25);
    return ahead < bounded * 1.5 && sinceLast < bounded * 2;
}

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

/// With less sound than this ahead, seconds, it goes before the pictures: a little more than a ring that ran dry needs.
constexpr double soundReserve = 0.15;
/// How long the sound waits for the first picture of a new place, seconds.
constexpr double soundPatience = 1;
/// How far a chunk's time may be from the sound before it, seconds, and still be joined to it: files round them.
constexpr double soundJitter = 0.02;
/// How long the decode thread sleeps between looks at the ring, which the audio thread empties without a word.
constexpr double ringPoll = 0.02;
constexpr double queuePoll = 0.01;
/// Without anything that holds it back (sound alone, no device), the thread stays this far ahead of the clock.
constexpr double unpacedAhead = 0.5;
/// A round of a loop shorter than this isn't gone through: the file has nothing to play.
constexpr double shortestRound = 0.01;
/// How many rounds are kept: more than the ring holds of the shortest video worth looping.
constexpr std::size_t keptRounds = 32;

/// The decode thread.
class Feeder final : public Pace {
public:
    /// `choice`: what the decoder there was made for.
    Feeder(PlayerState& shared, DecoderChoice choice) : m_shared{&shared}, m_reader{shared, choice, *this} {}

    void run() {
        if (!m_reader.open()) return;
        while (nextGeneration())
            if (!feed()) return;
    }

    [[nodiscard]] bool soundFirst() override;
    [[nodiscard]] double late() const override;

private:
    /// What the main thread wants, copied under the lock.
    struct Wishes {
        std::uint64_t revision = 0;
        bool playing = false;
        bool loop = false;
        bool silent = false;
        bool hidden = false;
        double rate = 1;
        double clock = 0;
        std::optional<std::size_t> track{};
    };

    void fail(std::string_view message);
    bool nextGeneration();
    /// Decodes the generation to its end or its successor's start. False: over, after an error.
    bool feed();
    bool takeFrame(Frame frame);
    bool takeSound(const SoundChunk& chunk);
    bool takeEnd();
    /// False when the generation is over, or the player.
    [[nodiscard]] bool look();
    /// Sleeps until the main thread wants something else, for `seconds`, or until the clock is at `clock`.
    void waitForChange(double seconds, double clock = infinite);
    bool deliver(const Frame& frame);
    bool deliverCandidate();
    [[nodiscard]] bool givesWay(const Frame& frame) const;
    /// Room in the ring: false when the generation is over, or the sound isn't wanted any more.
    bool waitForRing();
    bool writeSound(std::span<const float> samples);
    bool writeSilenceUntil(double time);
    void fed(double until);
    /// Another sound track while the generation goes on: from where the sound written ends. False: over, after an
    /// error.
    bool switchTrack();
    [[nodiscard]] const MediaInfo& info() const { return m_reader.info(); }
    [[nodiscard]] bool soundPaces() const { return info().hasAudio && !m_wishes.silent; }
    /// Waits until the clock is near `time`, where neither pictures nor sound hold the thread back. False when the
    /// generation is over, or the player.
    bool waitForClock(double time);

    PlayerState* m_shared;
    SourceReader m_reader;
    Wishes m_wishes;
    std::uint64_t m_generation = 0;
    std::shared_ptr<SoundRing> m_ring;
    bool m_untouched = true; ///< the decoder is at the start, nothing read
    bool m_over = false;     ///< the generation's feed is done: its end, or an error
    bool m_failed = false;
    bool m_stays = false; ///< the generation starts where the decoder is
    double m_from = 0;    ///< the round's start on the clock: what is before is skipped
    double m_offset = 0;  ///< from the video's time to the clock's
    double m_lastEnd = 0; ///< where what came so far ends
    /// The last picture at or before m_from: the one to see there, once the next is known to be after it.
    std::optional<Frame> m_candidate;
    /// The last picture left out (pictureGivesWay()): shown after all when it is the video's last.
    std::optional<Frame> m_leftOut;
    double m_pictureCost = 0;         ///< seconds the last one's conversion took
    double m_lastPicture = -infinite; ///< its time
    double m_seenPicture = -infinite; ///< the time of the last one the decoder gave: none before it is taken again
    double m_begun = 0;               ///< steadySeconds() of the generation
    bool m_soundAhead = false;        ///< soundFirst() was, in this generation
    bool m_sounded = false;           ///< the generation has sound
    bool m_pictured = false;          ///< the decoder gave a picture, ever
};

bool Feeder::soundFirst() {
    if (!info().hasAudio || !info().hasVideo || !m_ring) return false;
    double rate = 1;
    {
        const std::scoped_lock lock{m_shared->mutex};
        if (m_shared->generation != m_generation) return true; // nobody waits for the picture, and the next place does
        if (!m_shared->playing || m_shared->silent) return false;
        rate = m_shared->rate;
    }
    if (m_seenPicture < m_from - FrameQueue::dueTolerance && steadySeconds() < m_begun + soundPatience) return false;
    if (m_ring->writtenUntil() - m_ring->handedUntil() >= soundReserve * std::max(1.0, rate)) return false;
    m_soundAhead = true;
    return true;
}

double Feeder::late() const { return m_soundAhead ? m_ring->time() - m_offset : -infinite; }

void Feeder::fail(std::string_view message) {
    m_failed = true;
    tellError(*m_shared, message);
}

bool Feeder::nextGeneration() {
    m_candidate.reset();
    m_leftOut.reset();
    m_lastPicture = m_seenPicture = -infinite;
    std::unique_lock lock{m_shared->mutex};
    m_shared->changed.wait(lock, [&] { return m_shared->closed || m_shared->generation != m_generation; });
    if (m_shared->closed) return false;
    m_generation = m_shared->generation;
    m_ring = m_shared->ring;
    m_from = m_shared->target;
    m_stays = m_shared->stays;
    m_lastEnd = m_from;
    m_offset = 0;
    m_over = false;
    m_soundAhead = false;
    m_sounded = false;
    m_begun = steadySeconds();
    return true;
}

bool Feeder::look() {
    m_reader.lookAtLoaded(m_generation);
    const std::scoped_lock lock{m_shared->mutex};
    if (m_shared->closed || m_shared->generation != m_generation) return false;
    m_wishes = {.revision = m_shared->revision,
                .playing = m_shared->playing,
                .loop = m_shared->loop,
                .silent = m_shared->silent,
                .hidden = m_shared->hidden,
                .rate = m_shared->rate,
                .clock = m_shared->clock,
                .track = m_shared->wantedTrack};
    return true;
}

bool Feeder::switchTrack() {
    const auto before = m_reader.changeTrack();
    if (!before) return true;
    double from = soundPaces() ? m_ring->writtenUntil() : m_lastEnd;
    if (info().hasVideo) from = std::min(from, std::max(m_seenPicture, m_from));
    const auto sought = m_reader.seekTo(from - m_offset);
    if (sought == SourceReader::Sought::Refused) m_reader.changeTrackBack(*before);
    return sought != SourceReader::Sought::Failed;
}

void Feeder::waitForChange(double seconds, double clock) {
    std::unique_lock lock{m_shared->mutex};
    m_shared->wakeAt = clock;
    const auto done = [&] {
        return m_shared->closed || m_shared->revision != m_wishes.revision || m_shared->clock >= clock;
    };
    if (std::isfinite(seconds))
        (void)m_shared->changed.wait_for(lock, std::chrono::duration<double>{seconds}, done);
    else
        m_shared->changed.wait(lock, done);
    m_shared->wakeAt = infinite;
}

void Feeder::fed(double until) {
    const std::scoped_lock lock{m_shared->mutex};
    if (m_shared->generation == m_generation) m_shared->fedUntil = std::max(m_shared->fedUntil, until);
}

bool Feeder::feed() {
    const bool decoderIsThere = !m_stays && m_reader.changeDecoder(m_from);
    if (decoderIsThere) {
        m_pictured = false;
        m_begun = steadySeconds(); // opening took its time
    }
    const auto trackBefore = m_reader.changeTrack();
    const bool atStart = std::exchange(m_untouched, false) && m_from <= 0;
    if (((!atStart && !decoderIsThere) || trackBefore) && !m_stays) {
        const auto sought = m_reader.seekTo(m_from);
        if (sought == SourceReader::Sought::Failed) return false;
        if (sought == SourceReader::Sought::Refused) {
            if (trackBefore) m_reader.changeTrackBack(*trackBefore);
            m_reader.refuse(m_generation);
            return true;
        }
    }
    if (m_stays && m_reader.ended() && look() && !takeEnd()) return !m_failed; // nothing comes after the end
    while (!m_over && look()) {
        if (m_wishes.track && !switchTrack()) return false;
        auto item = m_reader.next();
        if (!look()) break; // it may have taken long
        if (!item) {
            fail(item.error());
            return false;
        }
        const bool goesOn = std::visit(
            [this]<typename Item>(Item& taken) {
                if constexpr (std::same_as<Item, Frame>)
                    return takeFrame(std::move(taken));
                else if constexpr (std::same_as<Item, SoundChunk>)
                    return takeSound(taken);
                else
                    return takeEnd();
            },
            *item);
        if (!goesOn) break;
    }
    return !m_failed;
}

bool Feeder::takeFrame(Frame frame) {
    m_reader.lookAtDecoding();
    m_pictured = true;
    frame.time += m_offset;
    if (frame.time <= m_seenPicture) return true; // again, after switchTrack()
    m_seenPicture = frame.time;
    m_lastEnd = std::max(m_lastEnd, frame.time + info().frameInterval);
    if (m_soundAhead && frame.time < m_ring->time()) {
        m_candidate.reset(); // late: the newest there is, before the place too
    } else if (frame.time < m_from - FrameQueue::dueTolerance) {
        m_candidate = std::move(frame);
        return true;
    }
    // The first one at or after the place: the one before it was the picture there, unless this one is.
    if (frame.time <= m_from + FrameQueue::dueTolerance) m_candidate.reset();
    if (!deliverCandidate()) return false;
    // No sound from before this picture is missing (Decoder::next()): a gap in it is silence.
    if (soundPaces() && frame.time - m_ring->writtenUntil() > soundJitter && !writeSilenceUntil(frame.time))
        return false;
    if (look() && givesWay(frame)) {
        fed(frame.time + info().frameInterval);
        m_leftOut = std::move(frame);
        return true;
    }
    m_leftOut.reset();
    return deliver(frame);
}

bool Feeder::givesWay(const Frame& frame) const {
    if (!m_wishes.playing || m_wishes.hidden || frame.time <= m_from + FrameQueue::dueTolerance) return false;
    const double ahead = soundPaces() ? m_ring->writtenUntil() - m_ring->handedUntil() : frame.time - m_wishes.clock;
    return pictureGivesWay(ahead / m_wishes.rate, (frame.time - m_lastPicture) / m_wishes.rate, m_pictureCost);
}

bool Feeder::deliverCandidate() {
    if (!m_candidate) return true;
    const Frame frame = std::move(*m_candidate);
    m_candidate.reset();
    return deliver(frame);
}

bool Feeder::deliver(const Frame& frame) {
    const auto pushed = [&] {
        if (m_ring) m_ring->setWriterWaits(false);
    };
    while (look()) {
        if (m_wishes.hidden && soundPaces()) {
            pushed();
            return true; // nobody sees it, and the sound goes on
        }
        const double begun = steadySeconds();
        switch (m_shared->queue->pushConverted(frame, m_generation, info().planes)) {
        case FrameQueue::Push::Queued:
            m_pictureCost = steadySeconds() - begun;
            m_lastPicture = frame.time;
            pushed();
            fed(frame.time + info().frameInterval);
            return true;
        case FrameQueue::Push::Full: {
            // The sound goes on when the main thread doesn't (a long frame): late pictures make room then.
            const bool paced = m_wishes.playing && soundPaces();
            if (m_ring) m_ring->setWriterWaits(true);
            (void)m_shared->queue->waitWhileFull(m_generation, paced ? queuePoll : m_reader.idle());
            if (paced && m_ring) m_shared->queue->dropLate(m_ring->handedUntil());
            break;
        }
        case FrameQueue::Push::Invalid: fail("the decoder gave a picture imlui can't show"); return false;
        case FrameQueue::Push::Stale:
        case FrameQueue::Push::Closed: return false;
        }
    }
    return false;
}

bool Feeder::waitForRing() {
    while (m_ring->room() == 0) {
        if (!deliverCandidate()) return false;
        if (!look() || !soundPaces()) return false;
        if (m_ring->room() > 0) break;
        waitForChange(m_wishes.playing ? ringPoll : m_reader.idle());
    }
    return look() && soundPaces();
}

bool Feeder::waitForClock(double time) {
    const double from = time - unpacedAhead;
    while (!info().hasVideo && !soundPaces() && m_wishes.clock < from) {
        waitForChange(m_reader.idle(), from);
        if (!look()) return false;
    }
    return true;
}

bool Feeder::writeSound(std::span<const float> samples) {
    while (!samples.empty()) {
        if (!waitForRing()) return look(); // silent now: the rest isn't missed
        samples = samples.subspan(sampleCount(m_ring->write(samples)));
    }
    return true;
}

bool Feeder::writeSilenceUntil(double time) {
    double missing = time - m_ring->writtenUntil();
    while (missing * audio::mixRate >= 1) {
        if (!waitForRing()) return look();
        (void)m_ring->writeSilence(static_cast<std::size_t>(missing * audio::mixRate));
        missing = time - m_ring->writtenUntil();
    }
    return true;
}

bool Feeder::takeSound(const SoundChunk& chunk) {
    const double time = chunk.time + m_offset;
    const double until = SourceReader::endOf(chunk) + m_offset;
    m_lastEnd = std::max(m_lastEnd, until);
    if (until <= m_from) return true;
    // Without pictures, whose first asks for a frame by itself: the place is there, and another seek may wait for it.
    const auto taken = [&] {
        if (!info().hasVideo && !std::exchange(m_sounded, true)) tellMainThread();
        return true;
    };
    if (!soundPaces()) {
        if (!waitForClock(time)) return false;
        if (!info().hasVideo) fed(until);
        return taken();
    }
    const double expected = m_ring->writtenUntil();
    std::span<const float> samples = chunk.samples;
    // Exact at the place itself, where the chunk begins before it.
    const double jitter = expected <= m_from ? 0 : soundJitter;
    if (expected - time > jitter) {
        const auto skipped = static_cast<std::size_t>(std::llround((expected - time) * audio::mixRate));
        samples = samples.subspan(std::min(samples.size(), sampleCount(skipped)));
    } else if (time - expected > jitter && !writeSilenceUntil(time)) {
        return false;
    }
    return (!soundPaces() || writeSound(samples)) && taken();
}

bool Feeder::takeEnd() {
    if (!deliverCandidate()) return false;
    if (info().hasVideo && !m_pictured && !m_stays) {
        fail("none of its pictures could be decoded");
        return false;
    }
    if (const auto last = std::exchange(m_leftOut, std::nullopt); last && !deliver(*last)) return false;
    if (!info().hasVideo && !info().hasAudio) m_lastEnd = std::max(m_lastEnd, info().duration + m_offset);
    if (soundPaces()) {
        m_lastEnd = std::max(m_lastEnd, m_ring->writtenUntil());
        if (!writeSilenceUntil(m_lastEnd)) return false;
    }
    if (!look()) return false;
    fed(m_lastEnd);
    // Rounds with nothing in them would go by faster than the clock, and the one that plays be forgotten.
    if (m_wishes.loop && !waitForClock(m_lastEnd)) return false;
    // A generation that begins at the end has the round before it.
    const auto over = m_wishes.loop && (m_stays || m_lastEnd - m_from > shortestRound) ? m_reader.startOver()
                                                                                       : SourceReader::Sought::Refused;
    if (over == SourceReader::Sought::Failed) {
        m_failed = true;
        return false;
    }
    if (over == SourceReader::Sought::Done) {
        m_stays = false;
        m_from = m_lastEnd;
        m_offset = m_lastEnd;
        const std::scoped_lock lock{m_shared->mutex};
        if (m_shared->generation != m_generation) return false;
        auto& rounds = m_shared->rounds;
        rounds.push_back({.at = m_from, .place = 0});
        if (rounds.size() > keptRounds) rounds.erase(rounds.begin());
        return true;
    }
    m_over = true;
    if (m_ring) m_ring->finish();
    {
        const std::scoped_lock lock{m_shared->mutex};
        if (m_wishes.loop) m_shared->loopEnds = true;
        if (m_shared->generation != m_generation) return true;
        m_shared->end = m_lastEnd;
        m_shared->loaded = infinite; // all of it was read
    }
    tellMainThread();
    return true;
}

} // namespace

void runFeeder(PlayerState& shared, DecoderChoice choice) { Feeder{shared, choice}.run(); }

} // namespace imlui::video
