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
};

/// Sound in the mixer's format: stereo floats, interleaved, 48 kHz.
struct SoundChunk {
    double time = 0; ///< of its first sample
    std::vector<float> samples{};
};

/// Nothing comes after it, but a seek.
struct MediaEnd {};

using MediaItem = std::variant<Frame, SoundChunk, MediaEnd>;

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
    /// them in another order holds one of each and gives the earlier.
    [[nodiscard]] virtual std::expected<MediaItem, std::string> next() = 0;
    /// Goes to `seconds` or before it, each stream where it can (a picture's key frame, a sound's packet): the player
    /// skips up to it. False when the source can't.
    [[nodiscard]] virtual bool seek(double seconds) = 0;
    /// No pictures from here on, sound alone (a terminal).
    virtual void dropPictures() = 0;
    /// Any thread, never waiting: a call that stalls (a connection) returns an error soon, as every later one does.
    virtual void cancel() = 0;
};

} // namespace imlui::video
