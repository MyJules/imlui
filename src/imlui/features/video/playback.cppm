// What plays a video under the Video element (imlui.features.video.video). One implementation unit per kind of platform
// in playback/, chosen by this folder's CMakeLists.txt, says what openPlayback() makes: where imlui decodes, a Player
// (imlui.features.video.player: a decoder on a thread, the audio feature's mixer, a clock); in a browser one of its own
// video elements, which decodes, sounds and keeps the time by itself. The program links the one it uses alone.
export module imlui.features.video.playback;

import std;

import imgui;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.picture;
import imlui.image.shader_picture;

export namespace imlui::video {

/// One video being played. Main thread only.
class Playback {
public:
    enum class Status {
        Loading,
        Ready,
        Buffering, ///< playing, with nothing to play yet
        Error      ///< error() says what; for good
    };
    struct Options {
        double start = 0; ///< seconds
        bool loop = false;
        float gain = 1;
        double rate = 1; ///< audio::heldRate()
        bool pictures = true; ///< false: sound alone (a terminal)
        std::optional<std::size_t> soundTrack{}; ///< setSoundTrack()
        DecoderChoice decoder = DecoderChoice::Auto; ///< setDecoder()
    };
    struct Picture {
        ImTextureRef texture{}; ///< good for this frame
        Rotation rotation = Rotation::None;
        bool shown = false; ///< false: there is none yet
        /// What `texture` is drawn with, given `constants`; null: it is RGB.
        const ShaderPicture* shader = nullptr;
        ShaderPicture::Constants constants{};
    };

    Playback() = default;
    virtual ~Playback() = default;
    Playback(const Playback&) = delete;
    Playback& operator=(const Playback&) = delete;
    Playback(Playback&&) = delete;
    Playback& operator=(Playback&&) = delete;

    /// Playing at the end starts over.
    virtual void setPlaying(bool playing) = 0;
    virtual void setLoop(bool loop) = 0;
    virtual void setGain(float gain) = 0;
    /// Faster or slower from here on, the sound's pitch kept (audio::heldRate()).
    virtual void setRate(double rate) = 0;
    /// Which of info().soundTracks is heard; nullopt: the file's default. One that isn't there or can't be decoded
    /// changes nothing.
    virtual void setSoundTrack(std::optional<std::size_t> track) = 0;
    /// What decodes the pictures from here on: the video is opened again behind the scenes and goes on where it is. One
    /// that can't seek goes on as it is, and so does one in a browser, which chooses by itself.
    virtual void setDecoder(DecoderChoice /*choice*/) {}
    /// Goes to `seconds`, held to the video's length, and shows the picture there, also while paused. A source that
    /// can't (a live stream) stays where it is, as position() then says; the log tells it once. A Player's sound track
    /// stays as well then.
    virtual void seek(double seconds) = 0;
    /// Whether it can, as far as it is known: true until it is opened, and a source may show that it can't by refusing.
    [[nodiscard]] virtual bool seekable() const = 0;

    /// In each tick of the app, rendered or not.
    virtual void update(double now) = 0;
    /// In each frame that shows the video, before it is drawn: the picture of this moment. `maxTextureSize`: the
    /// renderer's longest side in pixels, 0 when it isn't known.
    virtual Picture present(int maxTextureSize) = 0;
    /// A copy of the picture the last present() gave. The message when there is none.
    [[nodiscard]] virtual std::expected<ShownPicture, std::string> capture() const = 0;

    [[nodiscard]] virtual Status status() const = 0;
    [[nodiscard]] virtual const std::string& error() const = 0;
    [[nodiscard]] virtual bool playing() const = 0;
    /// The place asked for until its picture is there, then where it plays. At the end the duration.
    [[nodiscard]] virtual double position() const = 0;
    /// The one of info().soundTracks that is heard, or about to be.
    [[nodiscard]] virtual std::size_t soundTrack() const = 0;
    /// Up to where it is loaded from position() on, seconds; the duration for what is no URL. 0 until it is opened.
    [[nodiscard]] virtual double loadedUntil() const = 0;
    /// What made the last picture (Decoder::decoding()); Unknown until there is one, and where the browser plays it.
    [[nodiscard]] virtual Decoding decoding() const { return Decoding::Unknown; }
    /// Empty until it is opened.
    [[nodiscard]] virtual const MediaInfo& info() const = 0;
    /// Whether it played to its end since the last call: it is paused there then.
    [[nodiscard]] virtual bool takeEnded() = 0;
    /// Whether it is at its end and its source can't go back: only opened again it plays again.
    [[nodiscard]] virtual bool mustReopen() const = 0;
    /// Whether something else than setPlaying() paused it since the last call (a browser that refuses to play, or its
    /// user's media keys). No error: setPlaying(true) tries again.
    [[nodiscard]] virtual bool takeStopped() = 0;
};

/// Opens `source`, paused. It never fails here: the playback's status says so.
[[nodiscard]] std::unique_ptr<Playback> openPlayback(MediaSource source, const Playback::Options& options);
/// The program ends: what the playbacks left running (Player's threads) ends too.
void shutdownPlaybacks();

} // namespace imlui::video
