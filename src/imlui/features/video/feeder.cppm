// The feeder: a player's decode thread. It takes pictures and sound from the decoder in the order of their times and
// puts each where there is room, the pictures into the FrameQueue and the sound into the SoundRing, for the generation
// the main thread wants (imlui.features.video.player_state), until its end or the next one.
//
// Ahead of the clock. A full queue or ring holds the thread back; where neither is filled (sound alone without a
// device) it waits for the clock itself.
//
// A decoder slower than the video. One that follows the player's Pace lets the sound go ahead when it is about to run
// out, and leaves out pictures from key frame to key frame: the sound plays on with fewer pictures, shown late rather
// than not at all, those before the place of a seek too. With one that doesn't, or without sound, the clock waits.
// After a seek the sound waits a second (soundPatience) for the first picture.
//
// The decoder lands at or before a place, and the thread skips what lies between. A loop needs no generation: the
// thread goes back to the start by itself and the times rise on, the clock's rounds telling where in the video they
// are.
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
import imlui.log;

export namespace imlui::video {

/// The decode thread's work: opens the source with PlayerState::decoder, made for `choice`, and feeds each generation,
/// until the player is closed or it can't go on. The decoder is still there then.
void runFeeder(const std::shared_ptr<PlayerState>& shared, DecoderChoice choice);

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
/// How often the thread asks the decoder how much of a URL has loaded, and what of it a paused video has the app
/// render for, seconds.
constexpr double loadedInterval = 0.25;
constexpr double loadedStep = 0.1;

/// Where a chunk's sound ends, in the video.
double endOf(const SoundChunk& chunk) {
    return chunk.time + static_cast<double>(chunk.samples.size() / sampleCount(1)) / audio::mixRate;
}

/// The decode thread.
class Feeder final : public Pace {
public:
    /// `choice`: what the decoder there was made for.
    Feeder(std::shared_ptr<PlayerState> shared, DecoderChoice choice)
        : m_shared{std::move(shared)}, m_decoder{m_shared->decoder.get()}, m_choice{choice} {}

    void run() {
        if (!open()) return;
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

    bool open();
    void fail(std::string message);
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
    /// Puts another decoder in place when another way is wanted, at the generation's start already. False: the one
    /// there stays.
    bool changeDecoder();
    /// Has the decoder take the sound track that is wanted: the one before, when it is to seek for it; nullopt when it
    /// goes on as it is.
    std::optional<std::size_t> changeTrack();
    /// The seek for it was refused: back to the one before.
    void changeTrackBack(std::size_t before);
    /// The same while the generation goes on: from where the sound written ends. False: over, after an error.
    bool switchTrack();
    /// The generation can't start where it should: the main thread is told where another can.
    void refuse();
    /// Asks the decoder how far a URL has loaded, now and then.
    void lookAtLoaded();
    /// Tells what made the picture that came, when it isn't what made the one before.
    void lookAtDecoding();
    enum class Sought {
        Done,
        Refused, ///< the source can't: the decoder is where it was
        Failed   ///< over, after an error
    };
    /// A place in the video a decoder takes.
    [[nodiscard]] double heldPlace(double place) const;
    /// Has the decoder go to a place in the video, held to it.
    [[nodiscard]] Sought seekTo(double place);
    /// How long a wait lasts that nothing but the main thread ends.
    [[nodiscard]] double idle() const { return m_loading ? loadedInterval : infinite; }
    [[nodiscard]] bool soundPaces() const { return m_info.hasAudio && !m_wishes.silent; }
    /// Waits until the clock is near `time`, where neither pictures nor sound hold the thread back. False when the
    /// generation is over, or the player.
    bool waitForClock(double time);

    std::shared_ptr<PlayerState> m_shared;
    Decoder* m_decoder; ///< PlayerState::decoder
    DecoderChoice m_choice;
    MediaInfo m_info;
    Wishes m_wishes;
    std::uint64_t m_generation = 0;
    std::shared_ptr<SoundRing> m_ring;
    bool m_untouched = true; ///< the decoder is at the start, nothing read
    bool m_over = false;     ///< the generation's feed is done: its end, or an error
    bool m_failed = false;
    bool m_stays = false; ///< the generation starts where the decoder is
    bool m_ended = false; ///< the decoder gave all, since the last seek
    double m_stands = 0;  ///< in the video: where what it gave since then ends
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
    bool m_pictured = false;          ///< the decoder gave a picture, ever
    bool m_loading = false;           ///< a URL, not there to its end as far as is known
    double m_nextLook = 0;            ///< lookAtLoaded()'s
    Decoding m_decoding = Decoding::Unknown; ///< lookAtDecoding()'s last
};

bool Feeder::soundFirst() {
    if (!m_info.hasAudio || !m_info.hasVideo || !m_ring) return false;
    double rate = 1;
    {
        const std::scoped_lock lock{m_shared->mutex};
        if (!m_shared->playing || m_shared->silent || m_shared->generation != m_generation) return false;
        rate = m_shared->rate;
    }
    if (m_seenPicture < m_from - FrameQueue::dueTolerance && steadySeconds() < m_begun + soundPatience) return false;
    if (m_ring->writtenUntil() - m_ring->handedUntil() >= soundReserve * std::max(1.0, rate)) return false;
    m_soundAhead = true;
    return true;
}

double Feeder::late() const { return m_soundAhead ? m_ring->time() - m_offset : -infinite; }

bool Feeder::open() {
    m_decoder->setPace(this);
    auto opened = m_decoder->open(m_shared->source);
    if (!opened) {
        fail(std::move(opened.error()));
        return false;
    }
    if (!m_shared->pictures) {
        m_decoder->dropPictures();
        opened->hasVideo = false;
    }
    m_loading = m_shared->source.kind == MediaSource::Kind::Url;
    m_info = *opened;
    m_info.duration = std::max(0.0, m_info.duration);
    if (!(m_info.frameInterval > 0) || m_info.frameInterval > 1) m_info.frameInterval = MediaInfo{}.frameInterval;
    {
        const std::scoped_lock lock{m_shared->mutex};
        m_shared->info = m_info;
        m_shared->soundTrack = m_info.soundTrack;
        m_shared->seekable = m_decoder->seekable();
    }
    tellMainThread();
    return true;
}

void Feeder::fail(std::string message) {
    m_failed = true;
    tellError(*m_shared, std::move(message));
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
    m_begun = steadySeconds();
    return true;
}

bool Feeder::look() {
    if (m_shared->source.kind == MediaSource::Kind::Url) lookAtLoaded();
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

void Feeder::lookAtLoaded() {
    if (steadySeconds() < m_nextLook) return;
    m_nextLook = steadySeconds() + loadedInterval;
    const double loaded = m_decoder->loadedUntil();
    m_loading = loaded != infinite;
    bool tell = false;
    {
        const std::scoped_lock lock{m_shared->mutex};
        m_shared->seekable = m_decoder->seekable();
        if (m_shared->generation != m_generation) return; // of another place
        const bool news = loaded != m_shared->loaded && !(std::abs(loaded - m_shared->loaded) < loadedStep);
        const bool unasked = m_shared->playing || m_shared->hidden; // renders anyway, or nobody sees it
        if (news || unasked) m_shared->loaded = loaded;
        tell = news && !unasked;
    }
    if (tell) tellMainThread();
}

void Feeder::lookAtDecoding() {
    const Decoding decoding = m_decoder->decoding();
    if (std::exchange(m_decoding, decoding) == decoding) return;
    {
        const std::scoped_lock lock{m_shared->mutex};
        m_shared->decoding = decoding;
    }
    tellMainThread();
}

double Feeder::heldPlace(double place) const {
    if (m_info.duration > 0) place = std::min(place, m_info.duration - beforeEnd);
    return std::max(0.0, place);
}

Feeder::Sought Feeder::seekTo(double place) {
    m_nextLook = 0;
    if (m_decoder->seek(heldPlace(place))) {
        m_ended = false;
        m_stands = 0;
        return Sought::Done;
    }
    if (!m_decoder->seekable()) {
        {
            const std::scoped_lock lock{m_shared->mutex};
            m_shared->seekable = false;
        }
        tellRefusal(*m_shared);
        return Sought::Refused;
    }
    fail("can't go to another place in it");
    return Sought::Failed;
}

void Feeder::refuse() {
    {
        const std::scoped_lock lock{m_shared->mutex};
        if (m_shared->generation != m_generation) return; // its successor will be told
        m_shared->refusal = Refusal{.at = m_stands, .ended = m_ended};
    }
    tellMainThread();
}

bool Feeder::changeDecoder() {
    if (m_stays || !m_decoder->seekable()) return false;
    DecoderChoice wanted{};
    std::size_t track = 0;
    {
        const std::scoped_lock lock{m_shared->mutex};
        wanted = m_shared->wantedDecoder;
        track = m_shared->soundTrack;
    }
    // Tried once: what fails now fails at the next seek too.
    if (std::exchange(m_choice, wanted) == wanted || !m_info.hasVideo || !m_shared->decoders.mayUseGpu()) return false;
    std::unique_ptr<Decoder> other = m_shared->decoders.make(wanted);
    Decoder* const next = other.get();
    next->setPace(this);
    {
        const std::scoped_lock lock{m_shared->mutex};
        if (m_shared->closed) return false;
        m_shared->opening = std::move(other);
    }
    const auto opened = next->open(m_shared->source);
    std::string why;
    if (!opened)
        why = opened.error();
    else if (!opened->hasVideo || opened->hasAudio != m_info.hasAudio ||
             opened->soundTracks.size() != m_info.soundTracks.size())
        why = "it doesn't play all of it";
    else if (m_info.hasAudio && track != opened->soundTrack && !next->chooseSound(track))
        why = "it doesn't play its sound";
    else if (!next->seek(heldPlace(m_from)))
        why = "it can't go to the place";
    {
        const std::scoped_lock lock{m_shared->mutex};
        if (m_shared->closed) return false; // both go with the thread
        if (why.empty()) {
            std::swap(m_shared->decoder, m_shared->opening);
            m_shared->seekable = next->seekable();
        }
        other = std::move(m_shared->opening);
    }
    if (!why.empty()) {
        log::warn("video: '{}' goes on with the decoder it has, the other one doesn't take it: {}",
                  m_shared->source.name, why);
        return false;
    }
    m_decoder = next;
    m_pictured = false;
    m_begun = steadySeconds(); // opening took its time
    m_info.planes = opened->planes;
    m_loading = m_shared->source.kind == MediaSource::Kind::Url;
    m_nextLook = 0;
    m_ended = false;
    m_stands = 0;
    return true;
}

std::optional<std::size_t> Feeder::changeTrack() {
    std::optional<std::size_t> wanted;
    std::size_t track = 0;
    {
        const std::scoped_lock lock{m_shared->mutex};
        wanted = m_shared->wantedTrack;
        track = m_shared->soundTrack;
    }
    if (!wanted) return std::nullopt;
    const bool another = *wanted != track && *wanted < m_info.soundTracks.size();
    if (another && !m_decoder->seekable()) tellRefusal(*m_shared);
    const bool changed = another && m_decoder->seekable() && m_decoder->chooseSound(*wanted);
    const std::scoped_lock lock{m_shared->mutex};
    if (changed) m_shared->soundTrack = *wanted;
    if (m_shared->wantedTrack == wanted) m_shared->wantedTrack.reset();
    return changed ? std::optional{track} : std::nullopt;
}

void Feeder::changeTrackBack(std::size_t before) {
    if (!m_decoder->chooseSound(before)) return;
    const std::scoped_lock lock{m_shared->mutex};
    m_shared->soundTrack = before;
}

bool Feeder::switchTrack() {
    const auto before = changeTrack();
    if (!before) return true;
    double from = soundPaces() ? m_ring->writtenUntil() : m_lastEnd;
    if (m_info.hasVideo) from = std::min(from, std::max(m_seenPicture, m_from));
    const Sought sought = seekTo(from - m_offset);
    if (sought == Sought::Refused) changeTrackBack(*before);
    return sought != Sought::Failed;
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
    const bool decoderIsThere = changeDecoder();
    const auto trackBefore = changeTrack();
    const bool atStart = std::exchange(m_untouched, false) && m_from <= 0;
    if (((!atStart && !decoderIsThere) || trackBefore) && !m_stays) {
        const Sought sought = seekTo(m_from);
        if (sought == Sought::Failed) return false;
        if (sought == Sought::Refused) {
            if (trackBefore) changeTrackBack(*trackBefore);
            refuse();
            return true;
        }
    }
    if (m_stays && m_ended && look()) { // nothing comes after the end
        (void)takeEnd();
        return !m_failed;
    }
    while (!m_over && look()) {
        if (m_wishes.track && !switchTrack()) return false;
        auto item = m_decoder->next();
        if (item) {
            if (const auto* frame = std::get_if<Frame>(&*item))
                m_stands = std::max(m_stands, frame->time + m_info.frameInterval);
            else if (const auto* sound = std::get_if<SoundChunk>(&*item))
                m_stands = std::max(m_stands, endOf(*sound));
            else
                m_ended = true;
        }
        if (!look()) break; // it may have taken long
        if (!item) {
            fail(std::move(item.error()));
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
    lookAtDecoding();
    m_pictured = true;
    frame.time += m_offset;
    if (frame.time <= m_seenPicture) return true; // again, after switchTrack()
    m_seenPicture = frame.time;
    m_lastEnd = std::max(m_lastEnd, frame.time + m_info.frameInterval);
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
        fed(frame.time + m_info.frameInterval);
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
        switch (m_shared->queue->pushConverted(frame, m_generation, m_info.planes)) {
        case FrameQueue::Push::Queued:
            m_pictureCost = steadySeconds() - begun;
            m_lastPicture = frame.time;
            pushed();
            fed(frame.time + m_info.frameInterval);
            return true;
        case FrameQueue::Push::Full: {
            // The sound goes on when the main thread doesn't (a long frame): late pictures make room then.
            const bool paced = m_wishes.playing && soundPaces();
            if (m_ring) m_ring->setWriterWaits(true);
            (void)m_shared->queue->waitWhileFull(m_generation, paced ? queuePoll : idle());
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
        waitForChange(m_wishes.playing ? ringPoll : idle());
    }
    return look() && soundPaces();
}

bool Feeder::waitForClock(double time) {
    const double from = time - unpacedAhead;
    while (!m_info.hasVideo && !soundPaces() && m_wishes.clock < from) {
        waitForChange(idle(), from);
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
    const double until = endOf(chunk) + m_offset;
    m_lastEnd = std::max(m_lastEnd, until);
    if (until <= m_from) return true;
    if (!soundPaces()) {
        if (!waitForClock(time)) return false;
        if (!m_info.hasVideo) fed(until);
        return true;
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
    return !soundPaces() || writeSound(samples);
}

bool Feeder::takeEnd() {
    if (!deliverCandidate()) return false;
    if (m_info.hasVideo && !m_pictured && !m_stays) {
        fail("none of its pictures could be decoded");
        return false;
    }
    if (const auto last = std::exchange(m_leftOut, std::nullopt); last && !deliver(*last)) return false;
    if (!m_info.hasVideo && !m_info.hasAudio) m_lastEnd = std::max(m_lastEnd, m_info.duration + m_offset);
    if (soundPaces()) {
        m_lastEnd = std::max(m_lastEnd, m_ring->writtenUntil());
        if (!writeSilenceUntil(m_lastEnd)) return false;
    }
    if (!look()) return false;
    fed(m_lastEnd);
    // Rounds with nothing in them would go by faster than the clock, and the one that plays be forgotten.
    if (m_wishes.loop && !waitForClock(m_lastEnd)) return false;
    if (m_wishes.loop && m_lastEnd - m_from > shortestRound && m_decoder->seek(0)) {
        m_ended = false;
        m_stands = 0;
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
        if (m_shared->generation != m_generation) return true;
        m_shared->end = m_lastEnd;
        m_shared->loaded = infinite; // all of it was read
    }
    tellMainThread();
    return true;
}

} // namespace

void runFeeder(const std::shared_ptr<PlayerState>& shared, DecoderChoice choice) { Feeder{shared, choice}.run(); }

} // namespace imlui::video
