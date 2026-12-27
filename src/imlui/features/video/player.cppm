// Player: plays one video, without drawing it: a decoder on a thread of its own, its frames through a FrameQueue to a
// FramePresenter, its sound through a SoundRing to the audio feature's mixer. The Video element
// (imlui.features.video.video) is its look; a platform adds a Decoder and nothing else, and what sound that can't open
// the audio feature's decoders play (imlui.features.video.sound_decoder).
//
// The clock. With sound that plays, the picture follows it (SoundRing::time()) and never the other way round. Without
// (no sound track, no output device) the app's clock drives the picture, held while the decoder is late. Both are the
// video's time and run at its rate: the ring stretches the sound. What is asked for in real time (the next frame, a
// wait) is divided by it. A pause holds the clock where it is (m_heldClock): the ring's own runs on through the sound
// the device had already taken.
//
// A decoder slower than the video. One that follows the player's Pace lets the sound go ahead when it is about to run
// out, and leaves out pictures from key frame to key frame: the sound plays on with fewer pictures, shown late rather
// than not at all, those before the place of a seek too. With one that doesn't, or without sound, the clock waits.
// After a seek the sound waits a second (soundPatience) for the first picture. As long as a place has none, the status
// is Buffering.
//
// A place in the video is a generation (the queue's): a seek starts one, with a ring of its own, and what the decoder
// still makes for the one before goes nowhere. The decoder lands at or before the place, and the thread skips what lies
// between. Seeks don't pile up: while one's first picture isn't there, only the last place asked for waits (a slider
// dragged shows as many pictures as the decoder manages). A loop needs none: the thread goes back to the start by
// itself and the times rise on, `rounds` telling where in the video they are.
//
// Another sound track goes on in the same ring: the decoder is sent back to where the sound written ends, or to the
// last picture it gave if that is before, and what came already is skipped. The pictures that wait are shown meanwhile,
// so only one far behind its key frame, or a slow server, is noticed. Paused, it is a seek to where it stands.
//
// Another way to decode (setDecoder()) is a seek to where it stands with another decoder: the thread opens the source
// with that one first, and goes on with the old one if it can't.
//
// A source that can't seek (Decoder::seekable(): a live stream) refuses, and the video plays on: at once where that is
// known, so nothing is lost. What starts a generation all the same (a decoder that finds out by trying, a video shown
// again) gets the place the decoder stands at from the thread (Refusal), and a generation from there that doesn't seek.
//
// Not rendered (a hidden page, culled), a video goes on with its sound as an AudioPlayer does, without a picture
// converted or a frame of the app's asked for, but one at its end. Its silent like has nothing to decode for: the clock
// runs, and it seeks there when it is rendered again (one that can't seek waits instead).
//
// Closing never waits for a decoder that stalls on a connection: it is cancelled, and its thread goes to a list
// (closingThreads) that joins it when it says it is done.
export module imlui.features.video.player;

import std;

import imlui.diag.cache_registry;
import imlui.features.audio.mixer;
import imlui.features.audio.service;
import imlui.features.audio.time_stretch;
import imlui.features.video.convert;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.platform;
import imlui.features.video.playback;
import imlui.features.video.picture;
import imlui.features.video.planes;
import imlui.features.video.presenter;
import imlui.features.video.queue;
import imlui.features.video.sound_decoder;
import imlui.features.video.sound_ring;
import imlui.image.stream_texture;
import imlui.log;
import imlui.platform.leak_report;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;

export namespace imlui::video {

/// Main thread only, as everything here.
class Player final : public Playback {
public:
    /// Opens `source`, paused.
    Player(MediaSource source, const Options& options);
    ~Player() override;
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    Player(Player&&) = delete;
    Player& operator=(Player&&) = delete;

    void setPlaying(bool playing) override;
    void setLoop(bool loop) override;
    void setGain(float gain) override;
    void setRate(double rate) override;
    void setSoundTrack(std::optional<std::size_t> track) override;
    void setDecoder(DecoderChoice choice) override;
    void seek(double seconds) override;

    void update(double now) override;
    Picture present(int maxTextureSize) override;
    [[nodiscard]] std::expected<ShownPicture, std::string> capture() const override;
    void present();

    [[nodiscard]] Status status() const override;
    [[nodiscard]] const std::string& error() const override { return m_error; }
    [[nodiscard]] bool playing() const override { return m_playing; }
    [[nodiscard]] double position() const override;
    [[nodiscard]] std::size_t soundTrack() const override { return m_wantedTrack.value_or(m_soundTrack); }
    [[nodiscard]] double loadedUntil() const override;
    [[nodiscard]] Decoding decoding() const override { return m_decoding; }
    [[nodiscard]] double duration() const { return m_info.duration; }
    [[nodiscard]] const MediaInfo& info() const override { return m_info; }
    [[nodiscard]] FramePresenter& picture() { return m_presenter; }
    /// The sound that is decoded and not played yet, seconds of the video: what it can go on with when the decoder
    /// stalls.
    [[nodiscard]] double soundAhead() const;
    [[nodiscard]] bool takeEnded() override { return std::exchange(m_endedNews, false); }
    [[nodiscard]] bool mustReopen() const override { return m_atEnd && !m_seekable && m_error.empty(); }
    [[nodiscard]] bool takeStopped() override { return false; } // nobody else does

    /// A stretch of the clock along which the video's time goes on: from the generation's start, then one per loop.
    struct Round {
        double at = 0;    ///< on the clock
        double place = 0; ///< in the video
    };
    /// The decoder couldn't go where a generation starts.
    struct Refusal {
        double at = 0;      ///< in the video: where what it gave so far ends
        bool ended = false; ///< that was all
    };
    struct Shared;

private:
    /// `stays`: the decoder goes on where it is, which is `target`.
    void start(double target, bool stays = false);
    void goOnAfter(const Refusal& refusal);
    /// setDecoder(), once it is known whether the source can seek.
    void changeDecoder();
    void command(const std::function<void(Shared&)>& change);
    void takeFeed();
    [[nodiscard]] bool settled() const;
    [[nodiscard]] bool soundPaces() const { return m_info.hasAudio && !m_silent; }
    [[nodiscard]] double clock() const;
    [[nodiscard]] double placeAt(double clock) const;
    void hide();
    void show();
    void followVoice();
    void stopVoice();
    void goSilent();
    void advance(double seconds);
    [[nodiscard]] double end() const;
    void finishAtEnd();
    void fail(std::string message);
    void lookAgain(double seconds);

    std::shared_ptr<Shared> m_shared;
    FramePresenter m_presenter;
    std::shared_ptr<SoundRing> m_ring;
    audio::VoiceId m_voice = 0;
    MediaInfo m_info;
    std::string m_error;

    // The decoder's word on the generation that plays, as of the last takeFeed().
    double m_fedUntil = 0;
    std::optional<double> m_feedEnd;
    std::vector<Round> m_rounds;
    std::size_t m_soundTrack = 0;
    std::optional<std::size_t> m_wantedTrack; ///< until the thread did it, or can't
    double m_loaded = 0;
    Decoding m_decoding = Decoding::Unknown;
    std::optional<Refusal> m_refusal;
    bool m_seekable = true;

    std::uint64_t m_generation = 0;
    double m_target = 0;                 ///< where the generation starts
    std::optional<double> m_wantedPlace; ///< the next seek's, waiting for this one's picture
    double m_steadyClock = 0;            ///< the clock without sound
    std::optional<double> m_heldClock;   ///< where a pause stopped it, until it plays or seeks
    double m_lastUpdate = 0;
    double m_lastClock = 0;
    double m_clockMovedAt = 0; ///< app time
    double m_startedAt = 0;    ///< app time: the generation, or when it was opened
    double m_lookAt = 0;       ///< the app time lookAgain() asked for
    int m_updatesUnseen = 0;   ///< since present()
    float m_gain = 1;
    double m_rate = 1;
    bool m_opened = false;
    bool m_playing = false;
    bool m_loop = false;
    DecoderChoice m_decoder = DecoderChoice::Auto;
    bool m_decoderPending = false; ///< setDecoder(), until changeDecoder()
    bool m_silent = false;       ///< no output device took its sound
    bool m_hidden = false;
    bool m_movedHidden = false;  ///< the picture shown isn't the place's any more
    bool m_atEnd = false;
    bool m_endedNews = false;
};

/// `gpu`: DecoderOptions::gpu.
using DecoderFactory = std::function<std::unique_ptr<Decoder>(bool gpu)>;
/// Tests: what makes the decoders of the players from now on, on any thread, in platformDecoder()'s place; empty: that
/// one.
void setDecoderFactory(DecoderFactory factory);
/// Whether a picture is left out for the sound's sake, on a PC too slow for every one: getting one ready takes `cost`
/// seconds of the thread that also feeds the sound, `ahead` is how long what is fed lasts, `sinceLast` how much of the
/// video passed since the last one shown. Some always come: at most every other moment goes into them.
[[nodiscard]] constexpr bool pictureGivesWay(double ahead, double sinceLast, double cost) {
    const double bounded = std::min(cost, 0.25);
    return ahead < bounded * 1.5 && sinceLast < bounded * 2;
}
/// The threads of closed players that aren't done yet.
[[nodiscard]] std::size_t closingThreadCount();
/// The program ends: closes every player's decoder and waits for the threads, a second at most; one that hangs in a
/// call of the OS is left to the process's end.
void shutdownPlayers();

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

constexpr double infinite = std::numeric_limits<double>::infinity();
/// How often a video that plays and is seen asks for a frame at least: its position on a slider.
constexpr double positionInterval = 1.0 / 15;
/// A frame that is due when the clock doesn't move (a device that stopped) is asked for this seldom.
constexpr double heldInterval = 1.0 / 30;
/// The clock stood this long while playing: buffering.
constexpr double bufferingAfter = 0.3;
/// With less sound than this ahead, seconds, it goes before the pictures: a little more than a ring that ran dry needs.
constexpr double soundReserve = 0.15;
/// How long the sound waits for the first picture of a new place, seconds.
constexpr double soundPatience = 1;
/// Ticks without a present() before it counts as hidden: a tick comes before its frame's rendering.
constexpr int unseenUpdates = 2;
/// How long a video that plays takes at most to notice that it isn't rendered any more.
constexpr double unseenInterval = 0.25;
/// How far a chunk's time may be from the sound before it, seconds, and still be joined to it: files round them.
constexpr double soundJitter = 0.02;
/// How long the decode thread sleeps between looks at the ring, which the audio thread empties without a word.
constexpr double ringPoll = 0.02;
constexpr double queuePoll = 0.01;
/// Without anything that holds it back (sound alone, no device), the thread stays this far ahead of the clock.
constexpr double unpacedAhead = 0.5;
/// Decoders refuse a place at or after the end.
constexpr double beforeEnd = 0.001;
/// A round of a loop shorter than this isn't gone through: the file has nothing to play.
constexpr double shortestRound = 0.01;
/// How many rounds are kept: more than the ring holds of the shortest video worth looping.
constexpr std::size_t keptRounds = 32;
constexpr double closeWait = 1.0;
/// How often the thread asks the decoder how much of a URL has loaded, and what of it a paused video has the app
/// render for, seconds.
constexpr double loadedInterval = 0.25;
constexpr double loadedStep = 0.1;

double steadySeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

DecoderFactory& decoderFactory() {
    static DecoderFactory factory;
    return factory;
}

void askFrameForPlayer() { requestFrame(); }

/// Where a chunk's sound ends, in the video.
double endOf(const SoundChunk& chunk) {
    return chunk.time + static_cast<double>(chunk.samples.size() / sampleCount(1)) / audio::mixRate;
}

/// IMLUI_VIDEO_DECODING=software: every video as with DecoderChoice::Software, to tell whether a problem is the GPU's.
bool softwareByEnvironment() {
    // MSVC's CRT deprecates getenv in favor of _dupenv_s; nothing changes the environment.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const char* const asked = std::getenv("IMLUI_VIDEO_DECODING");
#pragma clang diagnostic pop
    return asked && std::string_view{asked} == "software";
}

} // namespace

/// What the main thread and the decode thread share; the last to let go destroys it.
struct Player::Shared {
    std::shared_ptr<FrameQueue> queue = std::make_shared<FrameQueue>();
    MediaSource source;
    bool pictures = true;
    bool mayUseGpu = true;  ///< there are pictures, and the environment doesn't say otherwise
    DecoderFactory factory; ///< setDecoderFactory()'s when it was opened

    std::mutex mutex; ///< guards what follows, but for `finished`
    std::condition_variable changed;
    /// The decode thread's; under the mutex for cancel() alone, and to let it go.
    std::unique_ptr<Decoder> decoder;
    std::unique_ptr<Decoder> opening; ///< the one to take its place, as long as it isn't known whether it can

    // What the main thread wants.
    std::uint64_t revision = 0; ///< of these
    bool closed = false;
    bool abandoned = false; ///< the program is over: no more posts
    bool playing = false;
    bool loop = false;
    bool silent = false;
    bool hidden = false;
    std::uint64_t generation = 0;
    double target = 0;
    bool stays = false; ///< the decoder is there: no seek
    double rate = 1;
    std::shared_ptr<SoundRing> ring;
    double clock = 0; ///< of the last update(), for a thread nothing else holds back
    double wakeAt = std::numeric_limits<double>::infinity(); ///< that thread sleeps until the clock is there
    std::optional<std::size_t> wantedTrack; ///< another sound, until the thread did it
    DecoderChoice wantedDecoder = DecoderChoice::Auto; ///< from the next generation on

    // What the decode thread did.
    std::optional<MediaInfo> info;
    std::string error;
    double fedUntil = 0;
    std::optional<double> end;
    std::vector<Round> rounds;
    std::size_t soundTrack = 0;
    double loaded = 0; ///< Decoder::loadedUntil(), of a URL
    Decoding decoding = Decoding::Unknown; ///< what made the last picture
    bool seekable = true;
    std::optional<Refusal> refusal; ///< of `generation`, which is over with it
    bool refusalTold = false;       ///< in the log, by either thread

    std::atomic<bool> finished = false; ///< the thread is about to return
};

namespace {

using Shared = Player::Shared;

std::unique_ptr<Decoder> makeDecoder(const Shared& shared, DecoderChoice choice) {
    const bool gpu = shared.mayUseGpu && choice == DecoderChoice::Auto;
    return withOwnSound(shared.factory ? shared.factory(gpu) : platformDecoder({.gpu = gpu}));
}

/// What was asked for isn't done, as the source can't seek: a line in the log, the first time.
void tellRefusal(Shared& shared) {
    {
        const std::scoped_lock lock{shared.mutex};
        if (std::exchange(shared.refusalTold, true)) return;
    }
    log::warn("video: '{}' can't go to another place (a live stream, or its server can't): it goes on where it is",
              shared.source.name);
}

/// The decode thread.
class Feeder final : public Pace {
public:
    /// `choice`: what the decoder there was made for.
    Feeder(std::shared_ptr<Shared> shared, DecoderChoice choice)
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
    /// Puts another decoder in place when another way is wanted, at the generation's start already. False: the one there
    /// stays.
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

    std::shared_ptr<Shared> m_shared;
    Decoder* m_decoder; ///< Shared::decoder
    DecoderChoice m_choice;
    MediaInfo m_info;
    Wishes m_wishes;
    std::uint64_t m_generation = 0;
    std::shared_ptr<SoundRing> m_ring;
    bool m_untouched = true; ///< the decoder is at the start, nothing read
    bool m_over = false;     ///< the generation's feed is done: its end, or an error
    bool m_failed = false;
    bool m_stays = false;    ///< the generation starts where the decoder is
    bool m_ended = false;    ///< the decoder gave all, since the last seek
    double m_stands = 0;     ///< in the video: where what it gave since then ends
    double m_from = 0;       ///< the round's start on the clock: what is before is skipped
    double m_offset = 0;     ///< from the video's time to the clock's
    double m_lastEnd = 0;    ///< where what came so far ends
    /// The last picture at or before m_from: the one to see there, once the next is known to be after it.
    std::optional<Frame> m_candidate;
    /// The last picture left out (pictureGivesWay()): shown after all when it is the video's last.
    std::optional<Frame> m_leftOut;
    double m_pictureCost = 0; ///< seconds the last one's conversion took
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
    post(&askFrameForPlayer);
    return true;
}

void Feeder::fail(std::string message) {
    m_failed = true;
    {
        const std::scoped_lock lock{m_shared->mutex};
        if (m_shared->closed) return; // cancelled: nobody to tell
        m_shared->error = message.empty() ? "can't play it" : std::move(message);
    }
    post(&askFrameForPlayer);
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
    if (tell) post(&askFrameForPlayer);
}

void Feeder::lookAtDecoding() {
    const Decoding decoding = m_decoder->decoding();
    if (std::exchange(m_decoding, decoding) == decoding) return;
    {
        const std::scoped_lock lock{m_shared->mutex};
        m_shared->decoding = decoding;
    }
    post(&askFrameForPlayer);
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
        m_shared->refusal = Player::Refusal{.at = m_stands, .ended = m_ended};
    }
    post(&askFrameForPlayer);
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
    if (std::exchange(m_choice, wanted) == wanted || !m_info.hasVideo || !m_shared->mayUseGpu) return false;
    std::unique_ptr<Decoder> other = makeDecoder(*m_shared, wanted);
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
    const double ahead =
        soundPaces() ? m_ring->writtenUntil() - m_ring->handedUntil() : frame.time - m_wishes.clock;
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
    post(&askFrameForPlayer);
    return true;
}

// ---- the threads of closed players

struct DecodeThread {
    std::thread thread;
    std::shared_ptr<Shared> shared;
};

/// Never deleted: a thread still in it at the program's end must not be destroyed joinable.
std::vector<DecodeThread>& closingThreads() {
    static auto* const list = platform::newUntilExit<std::vector<DecodeThread>>();
    return *list;
}

std::vector<DecodeThread>& runningThreads() {
    static auto* const list = platform::newUntilExit<std::vector<DecodeThread>>();
    return *list;
}

const bool closingRegistered = diag::registerCache(
    "video.closing", diag::Bound::drained(),
    [](const diag::CacheContext&) { return diag::CacheSize{.entries = closingThreads().size()}; });
const bool runningRegistered = diag::registerCache(
    "video.threads", diag::Bound::ownedByElement(),
    [](const diag::CacheContext&) { return diag::CacheSize{.entries = runningThreads().size()}; });

void joinFinished() {
    std::erase_if(closingThreads(), [](DecodeThread& closing) {
        if (!closing.shared->finished.load()) return false;
        closing.thread.join(); // it is returning
        return true;
    });
}

void decodeThread(const std::shared_ptr<Shared>& shared, DecoderChoice choice) {
    Feeder{shared, choice}.run();
    std::unique_ptr<Decoder> decoder;
    std::unique_ptr<Decoder> opening;
    bool tell = false;
    {
        const std::scoped_lock lock{shared->mutex};
        decoder = std::move(shared->decoder);
        opening = std::move(shared->opening);
    }
    decoder.reset(); // on this thread, as it was opened
    opening.reset();
    {
        const std::scoped_lock lock{shared->mutex};
        tell = !shared->abandoned;
    }
    shared->finished = true;
    if (tell) post(&joinFinished);
}

/// Tells the thread to end and leaves it to closingThreads().
void close(const std::shared_ptr<Shared>& shared) {
    {
        const std::scoped_lock lock{shared->mutex};
        shared->closed = true;
        ++shared->revision;
        for (const auto* decoder : {&shared->decoder, &shared->opening})
            if (*decoder) (*decoder)->cancel();
    }
    shared->changed.notify_all();
    shared->queue->close();
    const auto it = std::ranges::find(runningThreads(), shared, &DecodeThread::shared);
    if (it == runningThreads().end()) return;
    closingThreads().push_back({.thread = std::move(it->thread), .shared = shared});
    runningThreads().erase(it);
    joinFinished();
}

} // namespace

void setDecoderFactory(DecoderFactory factory) { decoderFactory() = std::move(factory); }

std::size_t closingThreadCount() { return closingThreads().size(); }

void shutdownPlayers() {
    while (!runningThreads().empty()) {
        const std::shared_ptr<Shared> shared = runningThreads().back().shared;
        close(shared);
    }
    const double until = steadySeconds() + closeWait;
    joinFinished();
    while (!closingThreads().empty() && steadySeconds() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds{2});
        joinFinished();
    }
    for (DecodeThread& closing : closingThreads()) {
        {
            const std::scoped_lock lock{closing.shared->mutex};
            closing.shared->abandoned = true;
        }
        log::warn("video: '{}' doesn't let go of its decoder", closing.shared->source.name);
        closing.thread.detach();
    }
    closingThreads().clear();
}

Player::Player(MediaSource source, const Options& options)
    : m_shared{std::make_shared<Shared>()}, m_presenter{m_shared->queue}, m_lastUpdate{clockTime()},
      m_clockMovedAt{m_lastUpdate}, m_gain{options.gain}, m_rate{audio::heldRate(options.rate)}, m_loop{options.loop},
      m_decoder{options.decoder} {
    m_shared->source = std::move(source);
    m_shared->pictures = options.pictures;
    m_shared->loop = options.loop;
    m_shared->rate = m_rate;
    m_shared->wantedTrack = m_wantedTrack = options.soundTrack;
    m_shared->wantedDecoder = options.decoder;
    m_shared->mayUseGpu = options.pictures && !softwareByEnvironment();
    m_shared->factory = decoderFactory();
    m_shared->decoder = makeDecoder(*m_shared, options.decoder);
    start(std::max(0.0, options.start));
    runningThreads().push_back({.thread = std::thread{&decodeThread, m_shared, options.decoder}, .shared = m_shared});
}

Player::~Player() {
    stopVoice();
    close(m_shared);
}

void Player::command(const std::function<void(Shared&)>& change) {
    {
        const std::scoped_lock lock{m_shared->mutex};
        change(*m_shared);
        ++m_shared->revision;
    }
    m_shared->changed.notify_all();
    m_shared->queue->nudge();
}

void Player::start(double target, bool stays) {
    stopVoice();
    m_wantedPlace.reset();
    m_refusal.reset();
    m_atEnd = false;
    m_target = target;
    m_heldClock.reset();
    m_steadyClock = target;
    m_fedUntil = target;
    m_feedEnd.reset();
    m_rounds.assign(1, {.at = target, .place = target});
    m_lastClock = target;
    m_clockMovedAt = m_startedAt = clockTime();
    if (m_hidden) m_movedHidden = true;
    m_ring = std::make_shared<SoundRing>(target, audio::isOffline() ? &clockTime : &steadySeconds);
    m_ring->setRate(m_rate);
    m_generation = m_shared->queue->newGeneration();
    command([&](Shared& shared) {
        shared.generation = m_generation;
        shared.target = target;
        shared.stays = stays;
        shared.refusal.reset();
        shared.ring = m_ring;
        shared.silent = m_silent;
        shared.clock = target;
        shared.fedUntil = target;
        shared.loaded = target;
        shared.end.reset();
        shared.rounds.assign(1, {.at = target, .place = target});
    });
}

void Player::goOnAfter(const Refusal& refusal) {
    const bool atEnd = m_atEnd || (refusal.ended && !m_playing);
    start(refusal.at, true);
    m_atEnd = atEnd;
}

void Player::fail(std::string message) {
    m_heldClock = clock();
    m_error = std::move(message);
    m_playing = false;
    stopVoice();
}

void Player::takeFeed() {
    const std::scoped_lock lock{m_shared->mutex};
    if (!m_opened && m_shared->info) {
        m_opened = true;
        m_startedAt = m_lastUpdate;
        m_info = *m_shared->info;
    }
    if (!m_shared->error.empty() && m_error.empty()) m_error = m_shared->error;
    m_fedUntil = m_shared->fedUntil;
    m_feedEnd = m_shared->end;
    m_rounds = m_shared->rounds;
    m_soundTrack = m_shared->soundTrack;
    m_wantedTrack = m_shared->wantedTrack;
    m_loaded = m_shared->loaded;
    m_decoding = m_shared->decoding;
    m_seekable = m_shared->seekable;
    m_refusal = m_shared->refusal;
    if (m_feedEnd && m_info.duration <= 0) m_info.duration = placeAt(*m_feedEnd);
    m_shared->clock = clock();
    if (m_shared->clock >= m_shared->wakeAt) m_shared->changed.notify_all();
}

double Player::clock() const {
    if (m_heldClock) return *m_heldClock;
    return soundPaces() && m_ring ? m_ring->time() : m_steadyClock;
}

double Player::placeAt(double clock) const {
    Round now = m_rounds.empty() ? Round{} : m_rounds.front();
    for (const Round& round : m_rounds)
        if (round.at <= clock) now = round;
    return now.place + std::max(0.0, clock - now.at);
}

double Player::position() const {
    if (m_wantedPlace) return *m_wantedPlace;
    if (!m_opened) return m_target;
    if (m_atEnd) return m_info.duration;
    const double place = placeAt(clock());
    if (m_info.duration <= 0) return place;
    // A silent one that isn't seen runs on past the round the decoder waits in.
    if (m_hidden && m_loop && place > m_info.duration) return std::fmod(place, m_info.duration);
    return std::min(place, m_info.duration);
}

double Player::loadedUntil() const {
    if (!m_opened) return 0;
    const double place = position();
    if (m_info.duration <= 0) return std::isfinite(m_loaded) ? std::max(m_loaded, place) : place;
    if (m_shared->source.kind != MediaSource::Kind::Url) return m_info.duration;
    return std::clamp(m_loaded, place, m_info.duration);
}

Player::Status Player::status() const {
    if (!m_error.empty()) return Status::Error;
    if (!m_opened) return Status::Loading;
    if (m_playing && !m_hidden && m_lastUpdate - m_clockMovedAt > bufferingAfter) return Status::Buffering;
    if (!settled() && m_lastUpdate - m_startedAt > bufferingAfter) return Status::Buffering;
    return Status::Ready;
}

bool Player::settled() const {
    if (m_feedEnd || m_hidden) return true;
    if (m_info.hasVideo) return m_presenter.shownGeneration() == m_generation;
    return m_fedUntil > m_target;
}

void Player::seek(double seconds) {
    if (!m_error.empty()) return;
    if (m_opened && !m_seekable) {
        tellRefusal(*m_shared);
        return;
    }
    double place = std::isfinite(seconds) ? std::max(0.0, seconds) : 0.0;
    if (m_info.duration > 0) place = std::min(place, m_info.duration);
    m_atEnd = false;
    if (m_opened && !settled())
        m_wantedPlace = place;
    else
        start(place);
}

void Player::setPlaying(bool playing) {
    if (playing == m_playing || !m_error.empty()) return;
    const bool wasSilent = m_silent;
    const double place = position();
    if (playing)
        m_heldClock.reset();
    else
        m_heldClock = clock();
    m_playing = playing;
    m_clockMovedAt = clockTime();
    if (playing) {
        m_silent = false; // an output may be there by now
        if (m_opened && m_info.duration > 0 && place >= m_info.duration - beforeEnd)
            start(0);
        else if (wasSilent)
            start(place);
    } else {
        stopVoice();
    }
    if (m_hidden) m_movedHidden = true;
    command([&](Shared& shared) { shared.playing = playing; });
    requestFrame();
}

void Player::setLoop(bool loop) {
    if (loop == m_loop) return;
    const double place = position();
    m_loop = loop;
    command([&](Shared& shared) { shared.loop = loop; });
    if (!m_opened || m_atEnd || !m_error.empty()) return;
    takeFeed();
    if (!m_seekable) return; // it ends then
    // Decoded past the video's end already, the other way: again from here.
    if (loop ? m_feedEnd.has_value() : m_rounds.back().at > clock()) start(place);
}

void Player::setGain(float gain) {
    m_gain = gain;
    if (m_voice) audio::fade(m_voice, gain, 0);
}

void Player::setRate(double rate) {
    rate = audio::heldRate(rate);
    if (rate == m_rate) return;
    m_rate = rate;
    m_ring->setRate(rate);
    command([&](Shared& shared) { shared.rate = rate; });
    requestFrame(); // the next picture is due at another time
}

void Player::setSoundTrack(std::optional<std::size_t> track) {
    if (!m_error.empty()) return;
    if (m_opened) { // else the thread sees what there is
        if (!track) track = m_info.soundTrack;
        if (*track == soundTrack() || *track >= m_info.soundTracks.size()) return;
        if (!m_seekable) {
            tellRefusal(*m_shared);
            return;
        }
    }
    m_wantedTrack = track;
    command([&](Shared& shared) { shared.wantedTrack = track; });
    // What waits in the ring is the other's: heard to its end while it plays, but there may come nothing more.
    if (m_opened && !m_atEnd && (!m_playing || m_feedEnd)) start(position());
}

void Player::setDecoder(DecoderChoice choice) {
    if (choice == m_decoder || !m_error.empty()) return;
    m_decoder = choice;
    m_decoderPending = m_shared->mayUseGpu; // else both are software
    command([&](Shared& shared) { shared.wantedDecoder = choice; });
    requestFrame();
}

void Player::changeDecoder() {
    m_decoderPending = false;
    if (!m_info.hasVideo) return;
    if (!m_seekable) {
        log::info("video: '{}' can't go to another place: it is decoded another way when it is opened again",
                  m_shared->source.name);
        return;
    }
    const bool atEnd = m_atEnd;
    start(position());
    m_atEnd = atEnd;
}

void Player::stopVoice() {
    if (m_voice) audio::stop(std::exchange(m_voice, 0), 0);
}

void Player::goSilent() {
    m_steadyClock = clock();
    m_silent = true;
    stopVoice();
    command([](Shared& shared) { shared.silent = true; });
}

/// The voice is there while it plays: a paused one's would hold the ring, and a new one goes on in it as well.
void Player::followVoice() {
    if (!m_playing || !soundPaces()) {
        stopVoice();
        return;
    }
    if (m_voice) {
        if (!audio::hasOutput()) {
            goSilent(); // the device went, and no other took over
            return;
        }
        // Gone without its end: a script's reload that failed stopped every voice, and this script plays on.
        const auto info = audio::voiceInfo(m_voice);
        if (!info || !info->playing) m_voice = 0;
    }
    if (m_voice || m_ring->drained()) return;
    audio::Mixer::PlayOptions options;
    options.gain = m_gain;
    if (const auto voice = audio::play(soundSource(m_ring), options))
        m_voice = *voice;
    else
        goSilent();
}

/// Without sound: the clock goes on, no further than the pictures that came unless nobody sees them and it can seek to
/// where it got.
void Player::advance(double seconds) {
    if (!m_playing || soundPaces() || seconds <= 0) return;
    const double next = m_steadyClock + seconds * m_rate;
    m_steadyClock = m_hidden && m_seekable ? next : std::clamp(m_fedUntil, m_steadyClock, next);
}

/// Where the clock ends; infinite when it isn't known or doesn't.
double Player::end() const {
    if (m_feedEnd) return *m_feedEnd;
    if (m_loop || soundPaces() || !m_hidden || m_info.duration <= 0) return infinite;
    return m_rounds.back().at + m_info.duration - m_rounds.back().place; // the decoder waits: it won't say
}

void Player::finishAtEnd() {
    m_playing = false;
    m_atEnd = true;
    m_endedNews = true;
    stopVoice();
    if (m_hidden) m_movedHidden = true;
    command([](Shared& shared) { shared.playing = false; });
}

void Player::hide() {
    m_hidden = true;
    m_movedHidden = m_playing || !settled();
    command([](Shared& shared) { shared.hidden = true; });
    if (soundPaces() && m_playing) m_shared->queue->clear();
}

void Player::show() {
    const double place = position();
    const bool atEnd = m_atEnd;
    m_hidden = false;
    command([](Shared& shared) { shared.hidden = false; });
    if (!m_opened || !m_error.empty() || !std::exchange(m_movedHidden, false)) return;
    if (soundPaces() && m_playing) {
        m_shared->queue->clear();
        m_presenter.showNextAtOnce();
        return;
    }
    if (!m_seekable && !soundPaces()) return; // its clock and its pictures waited
    start(place);
    m_atEnd = atEnd;
}

void Player::update(double now) {
    const double elapsed = std::max(0.0, now - std::exchange(m_lastUpdate, now));
    if (!m_error.empty()) return;
    if (!m_hidden && ++m_updatesUnseen > unseenUpdates) hide();
    takeFeed();
    if (!m_error.empty()) {
        fail(std::move(m_error));
        return;
    }
    if (!m_opened) {
        m_clockMovedAt = now;
        return;
    }
    if (m_refusal) goOnAfter(Refusal{*m_refusal});
    if (m_decoderPending) changeDecoder();
    if (m_wantedPlace && settled()) start(*m_wantedPlace);
    followVoice();
    advance(elapsed);
    // To tell that it waits for its picture, which wakes the app itself when it comes.
    if (!settled() && now - m_startedAt <= bufferingAfter) lookAgain(m_startedAt + bufferingAfter + 0.01 - now);
    if (!m_playing) return; // nothing moves: no frames
    const double clockNow = clock();
    if (clockNow != std::exchange(m_lastClock, clockNow)) m_clockMovedAt = now;
    if (clockNow >= end() - FrameQueue::dueTolerance) {
        finishAtEnd();
        return;
    }
    if (!m_hidden) {
        // The updates that find it hidden, should this frame's rendering leave it out.
        lookAgain(m_updatesUnseen > 1 ? positionInterval : unseenInterval);
        return;
    }
    // One frame, at the end: as soon as it is known, or when the file says.
    double left = end() - clockNow;
    if (!std::isfinite(left) && !m_loop && m_info.duration > 0) left = m_info.duration - position();
    if (std::isfinite(left)) lookAgain(std::max(left / m_rate, positionInterval));
}

Playback::Picture Player::present(int maxTextureSize) {
    m_presenter.setMaxTextureSize(maxTextureSize);
    present();
    return {.texture = m_presenter.image(),
            .rotation = m_presenter.rotation(),
            .shown = m_presenter.shown(),
            .shader = m_presenter.shader(),
            .constants = m_presenter.constants()};
}

std::expected<ShownPicture, std::string> Player::capture() const {
    if (!m_presenter.shown()) return std::unexpected{std::string{noPictureYet}};
    if (const StoredFrame* planes = m_presenter.planes())
        return ShownPicture{.width = planes->width,
                            .height = planes->height,
                            .shownWidth = m_info.width,
                            .shownHeight = m_info.height,
                            .rotation = planes->rotation,
                            .convert = [frame = *planes] {
                                std::vector<std::uint8_t> rgba(rgbaBytes(frame.width, frame.height));
                                if (!convertToRgba(planesOf(frame), rgba)) rgba.clear();
                                return rgba;
                            }};
    const StreamTexture& texture = m_presenter.texture();
    return ShownPicture{.width = texture.width(),
                        .height = texture.height(),
                        .pixels = {std::from_range, texture.pixels()},
                        .shownWidth = m_info.width,
                        .shownHeight = m_info.height,
                        .rotation = m_presenter.rotation()};
}

void Player::present() {
    m_updatesUnseen = 0;
    if (m_hidden) show();
    if (!m_error.empty() || !m_opened) return;
    const double clockNow = clock();
    m_presenter.present(clockNow, false);
    if (!m_presenter.error().empty()) {
        fail("its picture can't be shown: " + m_presenter.error());
        requestFrame(); // whoever asks for the status does so before a frame is drawn
        return;
    }
    if (m_wantedPlace && settled()) requestFrame();
    if (!m_playing) return;
    const double next = m_shared->queue->secondsUntilNext(clockNow) / m_rate;
    if (m_clockMovedAt != m_lastUpdate)
        lookAgain(heldInterval);
    else if (next < positionInterval)
        requestFrameAfter(next);
    else
        lookAgain(positionInterval);
}

/// One request at a time: a frame rendered for something else doesn't start another row of them.
void Player::lookAgain(double seconds) {
    const double then = m_lastUpdate + seconds;
    if (m_lookAt <= m_lastUpdate || then < m_lookAt) m_lookAt = then;
    requestFrameAfter(m_lookAt - m_lastUpdate);
}

double Player::soundAhead() const { return soundPaces() ? m_ring->writtenUntil() - m_ring->handedUntil() : 0; }

} // namespace imlui::video
