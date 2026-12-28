// What takes a video apart: a platform's decoder (imlui.features.video.platform), or a test's. The player
// (imlui.features.video.player) runs one on a thread of its own and does the rest: the queues, the clock, the loop,
// what a seek skips.
export module imlui.features.video.decoder;

import std;

import imlui.features.video.frame;

export namespace imlui::video {

/// Where a video comes from.
struct MediaSource {
    enum class Kind {
        File,  ///< `path`
        Url,   ///< `name`, http or https, on Android also a content:// URI
        Memory ///< `bytes`, which `keepAlive` holds
    };
    Kind kind = Kind::File;
    std::string name; ///< as the app named it: for messages, and its extension says what the bytes are
    std::filesystem::path path{};
    std::span<const std::byte> bytes{};
    std::shared_ptr<const void> keepAlive{};
};

/// One of a file's sounds: a language's, a commentary.
struct SoundTrack {
    std::string language{}; ///< as the file or the system names it (languageTag()); "" when neither does
    std::string label{};    ///< its title
    int channels = 0;       ///< 0 when it isn't known
};

struct MediaInfo {
    /// The size to show it at, before the rotation: the stored picture's, one side stretched where its pixels aren't
    /// square (displaySize()). A Frame has the stored one.
    int width = 0;
    int height = 0;
    Rotation rotation = Rotation::None;
    double duration = 0;             ///< seconds; 0 when unknown (a live stream)
    double frameInterval = 1.0 / 30; ///< seconds a frame lasts, about: the last one has no next to end it
    bool hasVideo = false;
    bool hasAudio = false;
    std::vector<SoundTrack> soundTracks{}; ///< in the file's order; none without hasAudio
    /// The one that plays unless chooseSound() says otherwise: the file's default, or the first that can be decoded.
    std::size_t soundTrack = 0;
    /// Its frames may reach the renderer with their planes as they are (NV12, P010, I420...), for a shader to convert
    /// where there is one. False: they are converted on the decode thread, everywhere.
    bool planes = false;
};

/// What is to decode a video's pictures.
enum class DecoderChoice {
    Auto,    ///< the GPU where it can, else software
    Software ///< never the GPU, where the platform has a decoder without it
};

/// What decodes a video's pictures.
enum class Decoding {
    Unknown, ///< the platform doesn't tell, or no picture was read yet
    Gpu,
    Software
};

/// Sound in the mixer's format: stereo floats, interleaved, 48 kHz.
struct SoundChunk {
    double time = 0; ///< of its first sample
    std::vector<float> samples{};
};

/// Nothing comes after it, but a seek.
struct MediaEnd {};

using MediaItem = std::variant<Frame, SoundChunk, MediaEnd>;

/// What a player tells its decoder about the sound that plays, for one slower than the video: asked on the decode
/// thread, at any time in a next().
class Pace {
public:
    Pace() = default;
    virtual ~Pace() = default;
    Pace(const Pace&) = delete;
    Pace& operator=(const Pace&) = delete;
    Pace(Pace&&) = delete;
    Pace& operator=(Pace&&) = delete;

    /// The sound is about to run out for want of a picture: it is to come now, before the pictures that aren't ready.
    /// Also when another place is wanted: whatever comes now goes nowhere, so the picture isn't worth the wait.
    [[nodiscard]] virtual bool soundFirst() = 0;
    /// Where the sound is, in the decoder's time, once it went ahead of the pictures: those before it come too late.
    /// Minus infinity as long as it didn't.
    [[nodiscard]] virtual double late() const = 0;
};

/// Used and destroyed on the decode thread, but for the constructor and cancel().
class Decoder {
public:
    Decoder() = default;
    virtual ~Decoder() = default;
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;
    Decoder(Decoder&&) = delete;
    Decoder& operator=(Decoder&&) = delete;

    /// Opens `source`, whose memory the caller keeps, once; it starts at its beginning. The message says why it can't.
    [[nodiscard]] virtual std::expected<MediaInfo, std::string> open(const MediaSource& source) = 0;
    /// The next picture or sound, **in the order of their times** across both streams: the player takes a picture as
    /// word that no earlier sound is missing, and waits for room for one with the other behind it. A backend that gets
    /// them in another order holds one of each and gives the earlier. Only where the Pace says so sound comes before
    /// the pictures of its time.
    [[nodiscard]] virtual std::expected<MediaItem, std::string> next() = 0;
    /// Before open(), and it outlives the decoder's use. One that follows it leaves out the pictures up to a key frame
    /// that is late already, so that it catches up, and those left when the sound is over; one that doesn't is waited
    /// for, its sound too.
    virtual void setPace(Pace* /*pace*/) {}
    /// Goes to `seconds` or before it, each stream where it can (a picture's key frame, a sound's packet): the player
    /// skips up to it. True where there is nothing to give (a silent video after dropPictures()). False with
    /// seekable() false afterwards: the source can't, nothing changed, and next() goes on where it was. False
    /// otherwise: an error, and it can't go on.
    [[nodiscard]] virtual bool seek(double seconds) = 0;
    /// False when the source can only be played on (a live stream, a server that gives no parts of a file), as far as
    /// it is known: it may be found out by a seek(), and change on the way.
    [[nodiscard]] virtual bool seekable() const { return true; }
    /// Has another of MediaInfo::soundTracks be the sound, from the next seek() on, which comes before the next next().
    /// False when there is no decoder for it: the one before stays, and nothing else changed.
    [[nodiscard]] virtual bool chooseSound(std::size_t track) = 0;
    /// Up to where next() can go on without waiting for a connection, seconds, as well as it is known; infinite when
    /// that is the end. It never waits.
    [[nodiscard]] virtual double loadedUntil() = 0;
    /// No pictures from here on, sound alone (a terminal).
    virtual void dropPictures() = 0;
    /// What made the last picture. It may change on the way: a GPU that fails gives way to software.
    [[nodiscard]] virtual Decoding decoding() const { return Decoding::Unknown; }
    /// Any thread, never waiting: a call that stalls (a connection) returns an error soon, as every later one does.
    virtual void cancel() = 0;
};

} // namespace imlui::video
