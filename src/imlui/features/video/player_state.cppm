// PlayerState: what a player's main thread (imlui.features.video.player) and its decode thread
// (imlui.features.video.feeder) share, and how each tells the other.
//
// The main thread writes what it wants (tellThread()): each change is a revision, which wakes the decode thread
// wherever it waits. The decode thread copies the wishes between two items, writes what it did, and asks for a frame of
// the app's where that is news (tellMainThread()): the main thread looks at it in its next update. Neither holds the
// mutex for longer than the copy.
//
// A generation (the queue's) is a place to play from. The decode thread writes for the one it works for, and nothing
// once the main thread started another. It can be refused (Refusal): then it is over without having begun, and the main
// thread starts one where the decoder is.
export module imlui.features.video.player_state;

import std;

import imlui.features.video.decoder;
import imlui.features.video.decoder_maker;
import imlui.features.video.playback_clock;
import imlui.features.video.queue;
import imlui.features.video.sound_ring;
import imlui.log;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;

export namespace imlui::video {

inline constexpr double infinite = std::numeric_limits<double>::infinity();
/// Decoders refuse a place at or after the end.
inline constexpr double beforeEnd = 0.001;

/// The decoder couldn't go where a generation starts.
struct Refusal {
    double at = 0;      ///< in the video: where what it gave so far ends
    bool ended = false; ///< that was all
};

/// The last to let go destroys it.
struct PlayerState {
    /// `showsPictures`: Playback::Options::pictures. Main thread.
    PlayerState(MediaSource&& from, bool showsPictures)
        : source{std::move(from)}, pictures{showsPictures}, decoders{showsPictures} {}

    // Not changed once the thread runs.
    std::shared_ptr<FrameQueue> queue = std::make_shared<FrameQueue>();
    MediaSource source;
    bool pictures;
    DecoderMaker decoders;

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
    double clock = 0;                                  ///< of the last update(), for a thread nothing else holds back
    double wakeAt = infinite;                          ///< that thread sleeps until the clock is there
    std::optional<std::size_t> wantedTrack;            ///< another sound, until the thread did it
    DecoderChoice wantedDecoder = DecoderChoice::Auto; ///< from the next generation on

    // What the decode thread did.
    std::optional<MediaInfo> info;
    std::string error;
    double fedUntil = 0;
    std::optional<double> end;
    std::vector<PlaybackClock::Round> rounds;
    std::size_t soundTrack = 0;
    double loaded = 0;                     ///< Decoder::loadedUntil(), of a URL
    Decoding decoding = Decoding::Unknown; ///< what made the last picture
    bool seekable = true;
    bool loopEnds = false;          ///< a loop was asked for, and there can be no other round
    std::optional<Refusal> refusal; ///< of `generation`, which is over with it
    bool refusalTold = false;       ///< in the log, by either thread

    std::atomic<bool> finished = false; ///< the thread is about to return
};

/// Seconds on a steady clock. Any thread.
[[nodiscard]] double steadySeconds();

// ---- the main thread

/// Changes what it wants, and has the decode thread look at it.
void tellThread(PlayerState& state, const std::function<void(PlayerState&)>& change);
/// The player is closed: the decode thread is to end, a call of its decoder that stalls too.
void tellThreadToEnd(PlayerState& state);

// ---- the decode thread

/// There is news: asks for a frame of the app's, whose update looks at it.
void tellMainThread();
/// Why the video can't be played; "" has a message too. For good, and nobody is told once the player is closed.
void tellError(PlayerState& state, std::string_view message);

// ---- either

/// What was asked for isn't done, as the source can't seek: a line in the log, the first time.
void tellRefusal(PlayerState& state);

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

void askFrameForPlayer() { requestFrame(); }

} // namespace

double steadySeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void tellThread(PlayerState& state, const std::function<void(PlayerState&)>& change) {
    {
        const std::scoped_lock lock{state.mutex};
        change(state);
        ++state.revision;
    }
    state.changed.notify_all();
    state.queue->nudge();
}

void tellThreadToEnd(PlayerState& state) {
    {
        const std::scoped_lock lock{state.mutex};
        state.closed = true;
        ++state.revision;
        for (const auto* decoder : {&state.decoder, &state.opening})
            if (*decoder) (*decoder)->cancel();
    }
    state.changed.notify_all();
    state.queue->close();
}

void tellMainThread() { post(&askFrameForPlayer); }

void tellError(PlayerState& state, std::string_view message) {
    {
        const std::scoped_lock lock{state.mutex};
        if (state.closed) return; // cancelled: nobody to tell
        state.error = message.empty() ? "can't play it" : message;
    }
    tellMainThread();
}

void tellRefusal(PlayerState& state) {
    {
        const std::scoped_lock lock{state.mutex};
        if (std::exchange(state.refusalTold, true)) return;
    }
    log::warn("video: '{}' can't go to another place (a live stream, or its server can't): it goes on where it is",
              state.source.name);
}

} // namespace imlui::video
