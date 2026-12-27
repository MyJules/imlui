// SourceReader: a player's video as its decode thread has it open: the decoder it is read with, and what becomes of the
// decoder when the main thread wants another place, another sound track or another way to decode
// (imlui.features.video.player_state). What is read is the feeder's to hand on (imlui.features.video.feeder).
//
// A source that can't seek (Decoder::seekable()) refuses a place. Nothing is lost then: the decoder is where it was,
// the sound track goes back to the one before, and refuse() tells the main thread where that is, for a generation from
// there (Refusal). A seek that fails on one that can is an error.
//
// Another way to decode is another decoder, which opens the source, takes the sound track and goes to the place before
// it takes the old one's. When it can't, the old one goes on, and it isn't tried again. For that moment there are two
// (PlayerState::opening).
//
// It tells the main thread what is read: how far a URL has loaded, asked now and then, and what decodes the pictures.
export module imlui.features.video.source_reader;

import std;

import imlui.features.audio.mixer;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.player_state;
import imlui.features.video.sound_ring;
import imlui.log;

export namespace imlui::video {

/// The decode thread's.
class SourceReader {
public:
    enum class Sought {
        Done,
        Refused, ///< the source can't: the decoder is where it was
        Failed   ///< over, after an error
    };

    /// Reads with PlayerState::decoder, made for `choice`. `pace` outlives it: every decoder's.
    SourceReader(std::shared_ptr<PlayerState> shared, DecoderChoice choice, Pace& pace);

    /// False: over, after an error.
    [[nodiscard]] bool open();
    /// Empty before open().
    [[nodiscard]] const MediaInfo& info() const { return m_info; }
    /// Decoder::next().
    [[nodiscard]] std::expected<MediaItem, std::string> next();
    /// Where a chunk's sound ends, in the video.
    [[nodiscard]] static double endOf(const SoundChunk& chunk);
    /// The decoder gave all, since the last seek.
    [[nodiscard]] bool ended() const { return m_ended; }

    /// Has the decoder go to a place in the video, held to it.
    [[nodiscard]] Sought seekTo(double place);
    /// To the start, for another round. False: it can't.
    [[nodiscard]] bool startOver();
    /// `generation` can't start where it should: the main thread is told where another can.
    void refuse(std::uint64_t generation);
    /// Puts another decoder in place when another way is wanted, at `place` already. False: the one there stays.
    [[nodiscard]] bool changeDecoder(double place);
    /// Has the decoder take the sound track that is wanted: the one before, when it is to seek for it; nullopt when it
    /// goes on as it is.
    std::optional<std::size_t> changeTrack();
    /// The seek for it was refused: back to the one before.
    void changeTrackBack(std::size_t before);

    /// Asks the decoder how far a URL has loaded, now and then, for `generation`.
    void lookAtLoaded(std::uint64_t generation);
    /// Tells what made the picture that came, when it isn't what made the one before.
    void lookAtDecoding();
    /// How long a wait lasts that nothing but the main thread ends.
    [[nodiscard]] double idle() const;

private:
    /// A place in the video a decoder takes.
    [[nodiscard]] double heldPlace(double place) const;

    std::shared_ptr<PlayerState> m_shared;
    Pace* m_pace;
    Decoder* m_decoder; ///< PlayerState::decoder
    DecoderChoice m_choice;
    MediaInfo m_info;
    bool m_ended = false;
    double m_stands = 0;                     ///< in the video: where what it gave since the last seek ends
    bool m_loading = false;                  ///< a URL, not there to its end as far as is known
    double m_nextLook = 0;                   ///< lookAtLoaded()'s
    Decoding m_decoding = Decoding::Unknown; ///< lookAtDecoding()'s last
};

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

/// How often the thread asks the decoder how much of a URL has loaded, and what of it a paused video has the app
/// render for, seconds.
constexpr double loadedInterval = 0.25;
constexpr double loadedStep = 0.1;

} // namespace

SourceReader::SourceReader(std::shared_ptr<PlayerState> shared, DecoderChoice choice, Pace& pace)
    : m_shared{std::move(shared)}, m_pace{&pace}, m_decoder{m_shared->decoder.get()}, m_choice{choice} {}

bool SourceReader::open() {
    m_decoder->setPace(m_pace);
    auto opened = m_decoder->open(m_shared->source);
    if (!opened) {
        tellError(*m_shared, std::move(opened.error()));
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

std::expected<MediaItem, std::string> SourceReader::next() {
    auto item = m_decoder->next();
    if (item) {
        if (const auto* frame = std::get_if<Frame>(&*item))
            m_stands = std::max(m_stands, frame->time + m_info.frameInterval);
        else if (const auto* sound = std::get_if<SoundChunk>(&*item))
            m_stands = std::max(m_stands, endOf(*sound));
        else
            m_ended = true;
    }
    return item;
}

double SourceReader::endOf(const SoundChunk& chunk) {
    return chunk.time + static_cast<double>(chunk.samples.size() / sampleCount(1)) / audio::mixRate;
}

double SourceReader::idle() const { return m_loading ? loadedInterval : infinite; }

void SourceReader::lookAtLoaded(std::uint64_t generation) {
    if (m_shared->source.kind != MediaSource::Kind::Url || steadySeconds() < m_nextLook) return;
    m_nextLook = steadySeconds() + loadedInterval;
    const double loaded = m_decoder->loadedUntil();
    m_loading = loaded != infinite;
    bool tell = false;
    {
        const std::scoped_lock lock{m_shared->mutex};
        m_shared->seekable = m_decoder->seekable();
        if (m_shared->generation != generation) return; // of another place
        const bool news = loaded != m_shared->loaded && !(std::abs(loaded - m_shared->loaded) < loadedStep);
        const bool unasked = m_shared->playing || m_shared->hidden; // renders anyway, or nobody sees it
        if (news || unasked) m_shared->loaded = loaded;
        tell = news && !unasked;
    }
    if (tell) tellMainThread();
}

void SourceReader::lookAtDecoding() {
    const Decoding decoding = m_decoder->decoding();
    if (std::exchange(m_decoding, decoding) == decoding) return;
    {
        const std::scoped_lock lock{m_shared->mutex};
        m_shared->decoding = decoding;
    }
    tellMainThread();
}

double SourceReader::heldPlace(double place) const {
    if (m_info.duration > 0) place = std::min(place, m_info.duration - beforeEnd);
    return std::max(0.0, place);
}

SourceReader::Sought SourceReader::seekTo(double place) {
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
    tellError(*m_shared, "can't go to another place in it");
    return Sought::Failed;
}

bool SourceReader::startOver() {
    if (!m_decoder->seek(0)) return false;
    m_ended = false;
    m_stands = 0;
    return true;
}

void SourceReader::refuse(std::uint64_t generation) {
    {
        const std::scoped_lock lock{m_shared->mutex};
        if (m_shared->generation != generation) return; // its successor will be told
        m_shared->refusal = Refusal{.at = m_stands, .ended = m_ended};
    }
    tellMainThread();
}

bool SourceReader::changeDecoder(double place) {
    if (!m_decoder->seekable()) return false;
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
    next->setPace(m_pace);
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
    else if (!next->seek(heldPlace(place)))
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
    m_info.planes = opened->planes;
    m_loading = m_shared->source.kind == MediaSource::Kind::Url;
    m_nextLook = 0;
    m_ended = false;
    m_stands = 0;
    return true;
}

std::optional<std::size_t> SourceReader::changeTrack() {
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

void SourceReader::changeTrackBack(std::size_t before) {
    if (!m_decoder->chooseSound(before)) return;
    const std::scoped_lock lock{m_shared->mutex};
    m_shared->soundTrack = before;
}

} // namespace imlui::video
