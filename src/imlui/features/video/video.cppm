// Video: a video (or sound alone, without a picture) as an element: a file, one of the app's resources or a URL, played
// by a Playback (imlui.features.video.playback) and drawn like an Image. Its properties follow AudioPlayer's
// (imlui.features.audio.player) where they mean the same, and its controls are the same transport.
//
// It ticks from its creation, rendered or not, as AudioPlayer does: its sound goes on in a hidden page. A container that
// drops it pauses it. In a terminal it is its sound and its `alt`: the pictures aren't decoded.
//
// Full screen (imlui.features.video.full_screen) it is drawn over the window instead, its place in the app kept.
export module imlui.features.video.video;

import std;

import imgui;
import lua;
import imlui.color;
import imlui.features.audio.files;
import imlui.features.audio.time_stretch;
import imlui.features.audio.transport;
import imlui.features.video.awake;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.full_screen;
import imlui.features.video.language;
import imlui.features.video.picture;
import imlui.features.video.picture_object;
import imlui.features.video.picture_store;
import imlui.features.video.playback;
import imlui.features.video.subtitle_file;
import imlui.features.video.subtitle_view;
import imlui.features.video.subtitles;
import imlui.image.fill_mode;
import imlui.image.image_cache;
import imlui.image.shader_picture;
import imlui.lua.errors;
import imlui.lua.resources;
import imlui.resources;
import imlui.resources.name;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.text.text;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.future;
import imlui.types.lua_convert;
import imlui.types.task;
import imlui.types.type_builder;
import imlui.ui.enum_names;
import imlui.widgets.surface;

export namespace imlui::video {

/// One of a video's sounds, as Lua sees it.
struct AudioTrack {
    int index = 0; ///< from 1
    std::string language{};
    std::string label{};
    int channels = 0;
    bool operator==(const AudioTrack&) const = default;
};
/// `audioTrack`: the file's own choice, or an AudioTrack's index.
enum class DefaultTrack { Default };
using AudioTrackChoice = std::variant<DefaultTrack, int>;

/// A video as an element.
///
/// Props:   source = "" (positional; a resource name, relative ones resolved against the creating script's folder, a
///          full path of a file, or an http(s) URL), fillMode = "fit" ("stretch", "crop", "tile"), rounding = 0 (dp),
///          poster = "" (an image resource, until it first plays), subtitles = "" (an .srt or .vtt file),
///          playbackRate = 1 (0.25 to 4), decoder = "auto" ("software"), loop = false,
///          autoplay = false, controls = false, alt = "" (a terminal's text)
/// Two-way: playing, position (seconds; a write seeks), volume = 1, muted = false (the transport's), showSubtitles =
/// true,
///          fullscreen = false (over the window, and the window over the screen),
///          audioTrack = "default" (or an index in `audioTracks`: written as soon as they are known)
/// Read-only: status ("empty", "loading", "ready", "buffering", "error"), duration, videoWidth, videoHeight,
///          subtitleText (the current cues'), audioTracks, bufferedPosition, decoding ("unknown", "gpu", "software")
/// Raw:     width, height (dp), __base (the creating script), __terminal
/// Signals: onEnded(self), onError(self, message)
class Video final : public Element {
public:
    enum class Status { Empty, Loading, Ready, Buffering, Error };

    static void declare(TypeBuilder<Video>& type);

    Video();

    void render(imlui::Frame& frame) override;
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const imlui::Frame& frame, float maxWidth) override;
    void tick(double now) override;
    void dropped() override;
    void destroyed() override;

    [[nodiscard]] const std::string& source() const { return m_source; }
    void setSource(std::string source);
    [[nodiscard]] FillMode fillMode() const { return m_fillMode; }
    void setFillMode(FillMode fillMode) { m_fillMode = fillMode; }
    [[nodiscard]] float rounding() const { return m_rounding; }
    void setRounding(float rounding) { m_rounding = rounding; }
    [[nodiscard]] const std::string& poster() const { return m_poster; }
    void setPoster(std::string poster);
    [[nodiscard]] bool fullscreen() const { return m_fullscreen; }
    void setFullscreen(bool fullscreen);
    [[nodiscard]] const std::string& subtitles() const { return m_subtitles; }
    void setSubtitles(std::string subtitles);
    [[nodiscard]] bool showSubtitles() const { return m_showSubtitles; }
    void setShowSubtitles(bool show) { m_showSubtitles = show; }
    [[nodiscard]] const std::string& subtitleText() const { return m_subtitleText; }
    [[nodiscard]] double volume() const { return m_volume; }
    void setVolume(double volume);
    [[nodiscard]] bool muted() const { return m_muted; }
    void setMuted(bool muted);
    [[nodiscard]] double playbackRate() const { return m_playbackRate; }
    void setPlaybackRate(double rate);
    [[nodiscard]] AudioTrackChoice audioTrack() const { return m_audioTrack; }
    void setAudioTrack(AudioTrackChoice track);
    [[nodiscard]] DecoderChoice decoder() const { return m_decoder; }
    void setDecoder(DecoderChoice decoder);
    [[nodiscard]] bool loop() const { return m_loop; }
    void setLoop(bool loop);
    [[nodiscard]] bool autoplay() const { return m_autoplay; }
    void setAutoplay(bool autoplay) { m_autoplay = autoplay; }
    [[nodiscard]] bool controls() const { return m_controls; }
    void setControls(bool controls) { m_controls = controls; }
    [[nodiscard]] const std::string& alt() const { return m_alt; }
    void setAlt(std::string alt) { m_alt = std::move(alt); }

    [[nodiscard]] bool playing() const { return m_playing; }
    void setPlaying(bool playing);
    [[nodiscard]] double position() const { return m_position; }
    /// Seeks there, held to the video.
    void setPosition(double seconds);
    [[nodiscard]] double duration() const { return m_duration; }
    [[nodiscard]] int videoWidth() const { return m_videoWidth; }
    [[nodiscard]] int videoHeight() const { return m_videoHeight; }
    [[nodiscard]] Status status() const { return m_status; }
    [[nodiscard]] const std::vector<AudioTrack>& audioTracks() const { return m_audioTracks; }
    [[nodiscard]] double bufferedPosition() const { return m_bufferedPosition; }
    [[nodiscard]] Decoding decoding() const { return m_decoding; }

    void play() { setPlayingFromHere(true); }
    void pause() { setPlayingFromHere(false); }
    void stop();
    /// The picture on screen, to keep.
    [[nodiscard]] Future<std::shared_ptr<const Picture>> capture();

private:
    /// The element's own field `name` as a string, or `otherwise`.
    [[nodiscard]] std::string rawString(const char* name, std::string_view otherwise) const;
    void load();
    /// Brings the playback to what the properties say and the properties to what it did.
    void update(double now);
    /// The sound tracks, once they are known, and which one it is.
    void updateTracks();
    /// `audioTrack` for the playback: nullopt is the file's own.
    [[nodiscard]] std::optional<std::size_t> wantedTrack() const;
    void fail(const std::string& message);
    void loadSubtitles();
    /// Makes the cues of `position` the current ones, and asks for the frame in which others are.
    void followSubtitles();
    /// `playing`, unless it ended while it is a function binding that still returns true.
    [[nodiscard]] bool wantsToPlay() const { return m_playing && !m_stoppedUnderBinding; }
    [[nodiscard]] bool isFunction(const char* property) const;
    void setPlayingFromHere(bool playing);
    [[nodiscard]] bool wantsFullscreen() const { return m_fullscreen && !m_leftUnderBinding; }
    void setFullscreenFromHere(bool fullscreen);
    template <class T>
    void set(T Video::* member, const T& value, std::string_view property);
    [[nodiscard]] float gain() const;

    struct Layout {
        ImVec2 picture{0.0f, 0.0f};
        float width = 0.0f; ///< of the whole
        float bar = 0.0f;   ///< the transport's height; 0 without
    };
    [[nodiscard]] Layout layout(const imlui::Frame& frame, float width, float height);
    /// The poster while it is in the picture's place (or would be, with one); null when there is none to draw.
    [[nodiscard]] const ImageCache::Image* posterImage(const imlui::Frame& frame);
    [[nodiscard]] bool posterShows() const {
        return !m_poster.empty() && !(m_posterName && m_posterName->empty()) && !(m_started && m_pictureShown);
    }
    void renderAlt(const imlui::Frame& frame);
    /// A terminal's line for the subtitles: there while there may be some, so that nothing moves as they come and go.
    [[nodiscard]] bool hasCueLine() const { return m_showSubtitles && !m_subtitles.empty(); }
    void renderCueLine(const imlui::Frame& frame, float width);
    /// The subtitles over the picture in the box from `min` to `max`.
    void drawSubtitles(const imlui::Frame& frame, ImVec2 min, ImVec2 max);
    /// The picture or the poster at `pos`, filled into `size`.
    void drawPicture(const imlui::Frame& frame, ImVec2 pos, ImVec2 size, FillMode fillMode, float rounding,
                     const Playback::Picture& picture);
    void renderFullscreen(imlui::Frame& frame, const Playback::Picture& picture);
    void renderControls(const imlui::Frame& frame, float width);

    std::string m_source;
    FillMode m_fillMode = FillMode::Fit;
    float m_rounding = 0.0f;
    std::string m_poster;
    bool m_fullscreen = false;
    std::string m_subtitles;
    bool m_showSubtitles = true;
    std::string m_subtitleText;
    double m_volume = 1.0;
    bool m_muted = false;
    double m_playbackRate = 1.0;
    DecoderChoice m_decoder = DecoderChoice::Auto;
    bool m_loop = false;
    bool m_autoplay = false;
    bool m_controls = false;
    std::string m_alt;
    bool m_playing = false;
    double m_position = 0.0;
    double m_duration = 0.0;
    int m_videoWidth = 0;
    int m_videoHeight = 0;
    Status m_status = Status::Empty;
    AudioTrackChoice m_audioTrack = DefaultTrack::Default;
    std::vector<AudioTrack> m_audioTracks;
    double m_bufferedPosition = 0.0;
    Decoding m_decoding = Decoding::Unknown;

    std::unique_ptr<Playback> m_playback;
    bool m_ticked = false;
    bool m_sourceChanged = false;
    bool m_seekPending = false;         ///< `position` was set: seek there
    bool m_trackPending = false;        ///< `audioTrack` was set: choose it
    bool m_stoppedUnderBinding = false; ///< wantsToPlay()
    double m_nextPoll = 0.0;            ///< the app clock time the position is read again
    bool m_started = false;             ///< it played or was sought since it was opened or stopped: no poster then
    bool m_pictureShown = false;        ///< at the last render
    bool m_terminal = false;            ///< no pictures are decoded
    std::optional<std::string> m_posterName; ///< the poster's full name, once looked for; "": there is none
    bool m_leftUnderBinding = false; ///< full screen ended while `fullscreen` is a function that still returns true
    FullScreen m_screen;
    bool m_barHovered = false; ///< the pointer was on the full screen's controls
    ScreenHold m_awake;
    int m_ticksUnseen = 0; ///< since the last render
    bool m_subtitlesChanged = false;
    bool m_subtitlesThere = false; ///< loaded: their button shows, also while others take their place
    Task m_subtitlesLoad;
    SubtitleView m_cues;
};

} // namespace imlui::video

template <>
struct imlui::EnumNames<imlui::video::Video::Status> {
    static constexpr std::string_view name = "VideoStatus";
    static constexpr std::string_view doc =
        "Where a Video is: empty (no source), loading, ready, buffering (playing, but nothing has come yet) or error.";
    static constexpr std::pair<imlui::video::Video::Status, std::string_view> values[] = {
        {imlui::video::Video::Status::Empty, "empty"},
        {imlui::video::Video::Status::Loading, "loading"},
        {imlui::video::Video::Status::Ready, "ready"},
        {imlui::video::Video::Status::Buffering, "buffering"},
        {imlui::video::Video::Status::Error, "error"},
    };
};

template <>
struct imlui::EnumNames<imlui::video::DecoderChoice> {
    static constexpr std::string_view name = "VideoDecoder";
    static constexpr std::string_view doc =
        "What is to decode a Video's pictures: auto (the GPU where it can, else software) or software.";
    static constexpr std::pair<imlui::video::DecoderChoice, std::string_view> values[] = {
        {imlui::video::DecoderChoice::Auto, "auto"},
        {imlui::video::DecoderChoice::Software, "software"},
    };
};

template <>
struct imlui::EnumNames<imlui::video::Decoding> {
    static constexpr std::string_view name = "VideoDecoding";
    static constexpr std::string_view doc =
        "What decodes a Video's pictures: gpu, software, or unknown (no picture yet, or the system doesn't tell).";
    static constexpr std::pair<imlui::video::Decoding, std::string_view> values[] = {
        {imlui::video::Decoding::Unknown, "unknown"},
        {imlui::video::Decoding::Gpu, "gpu"},
        {imlui::video::Decoding::Software, "software"},
    };
};

template <>
struct imlui::EnumNames<imlui::video::DefaultTrack> {
    static constexpr std::pair<imlui::video::DefaultTrack, std::string_view> values[] = {
        {imlui::video::DefaultTrack::Default, "default"},
    };
};

template <>
struct imlui::LuaFields<imlui::video::AudioTrack> {
    using T = imlui::video::AudioTrack;
    static constexpr std::string_view name = "VideoAudioTrack";
    static constexpr std::string_view doc = "One of the sounds a video's file has: a language's, a commentary.";
    static constexpr std::tuple fields{
        field("index", &T::index).doc("Its place in the list, from 1: what `audioTrack` takes."),
        field("language", &T::language)
            .doc("Its language as a short tag (`\"de\"`, `\"pt-BR\"`), `\"\"` when the file doesn't say."),
        field("label", &T::label).doc("Its title in the file, `\"\"` when there is none, or the system doesn't tell."),
        field("channels", &T::channels).doc("1 for mono, 2 for stereo, 6 for 5.1; `0` when it isn't known."),
    };
};

module :private;

namespace imlui::video {

namespace {

/// How often a video that plays tells its position, as AudioPlayer.
constexpr double positionPoll = 1.0 / 15.0;
constexpr TextStyle videoAltStyle = TextStyle::BodyMedium;
/// The soonest a frame is asked for a cue: the clock's steps may leave it a hair before.
constexpr double cueLeastWait = 0.001;
/// The base a relative source resolves against without `__base` (an element made outside a script).
constexpr std::string_view videoDefaultBase = "app:/";

/// The quads a Video draws, kept from frame to frame as Image's.
std::vector<ImageQuad> videoQuads;

bool isUrl(std::string_view source) {
    const auto starts = [&](std::string_view scheme) {
        return source.size() > scheme.size() &&
               std::ranges::equal(source.substr(0, scheme.size()), scheme, {},
                                  [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    };
    return starts("http://") || starts("https://") || starts("content://");
}

/// What `source` names, seen from the script `base`. The message when nothing.
std::expected<MediaSource, std::string> findMedia(const Resources* resources, std::string_view base,
                                                  const std::string& source) {
    if (isUrl(source)) return MediaSource{.kind = MediaSource::Kind::Url, .name = source};
    if (audio::isFullPath(source)) {
        auto path = audio::filePath(source);
        if (!path) return std::unexpected{std::string{"a source that isn't valid UTF-8"}};
        return MediaSource{.kind = MediaSource::Kind::File, .name = source, .path = std::move(*path)};
    }
    const auto name = resolveName(base, source);
    if (!name) return std::unexpected{"invalid source '" + source + "'"};
    if (!resources) return std::unexpected{std::string{"no resource system (the library runs without an engine)"}};
    // From the disk where it is there: a long video isn't read into memory.
    if (auto path = resources->diskFile(*name))
        return MediaSource{.kind = MediaSource::Kind::File, .name = *name, .path = std::move(*path)};
    const auto data = resources->read(*name);
    if (!data) return std::unexpected{"resource '" + *name + "' not found"};
    // The bytes live as long as their handle and the mount that served them.
    auto keep = std::make_shared<std::pair<Resources, ResourceData>>(*resources, *data);
    const std::span<const std::byte> bytes = keep->second.bytes();
    return MediaSource{
        .kind = MediaSource::Kind::Memory, .name = *name, .bytes = bytes, .keepAlive = std::move(keep)};
}

/// The bar of a full screen's controls keeps this much around them (dp).
constexpr float barPadding = 12.0f;

/// The point of the stored picture seen at `uv` of the upright one.
ImVec2 inStored(ImVec2 uv, Rotation rotation) {
    switch (rotation) {
    case Rotation::None: break;
    case Rotation::Clockwise90: return {uv.y, 1.0f - uv.x};
    case Rotation::Clockwise180: return {1.0f - uv.x, 1.0f - uv.y};
    case Rotation::Clockwise270: return {1.0f - uv.y, uv.x};
    }
    return uv;
}

/// AddImageRounded, for a picture that is turned.
void drawTurned(ImDrawList* dl, ImTextureRef texture, const ImageQuad& q, Rotation rotation, ImU32 color,
                float radius) {
    dl->PushTexture(texture);
    const int first = dl->VtxBuffer.Size;
    dl->PathRect(q.min, q.max, radius);
    dl->PathFillConvex(color);
    const ImVec2 size{q.max.x - q.min.x, q.max.y - q.min.y};
    for (int i = first; i < dl->VtxBuffer.Size; ++i) {
        ImDrawVert& v = dl->VtxBuffer[i];
        // Clamped: the antialiased edge lies half a pixel outside.
        const float x = std::clamp((v.pos.x - q.min.x) / size.x, 0.0f, 1.0f);
        const float y = std::clamp((v.pos.y - q.min.y) / size.y, 0.0f, 1.0f);
        v.uv = inStored({q.uvMin.x + x * (q.uvMax.x - q.uvMin.x), q.uvMin.y + y * (q.uvMax.y - q.uvMin.y)}, rotation);
    }
    dl->PopTexture();
}

/// A cue's lines after each other, for a terminal's one line.
std::string oneLine(std::string cue) {
    std::ranges::replace(cue, '\n', ' ');
    return cue;
}

/// How wide that line is where `width` is given, or 0.
float cueLineWidth(const std::string& cue, float width) {
    return width > 0.0f ? width : text::textSize(oneLine(cue), videoAltStyle).value_or(ImVec2{}).x;
}

Video::Status statusOf(Playback::Status status) {
    switch (status) {
    case Playback::Status::Loading: return Video::Status::Loading;
    case Playback::Status::Ready: return Video::Status::Ready;
    case Playback::Status::Buffering: return Video::Status::Buffering;
    case Playback::Status::Error: break;
    }
    return Video::Status::Error;
}

} // namespace

void Video::declare(TypeBuilder<Video>& type) {
    type.doc(
            "A video, played by the system's own decoder (H.264 and AAC in an MP4 play wherever videos do) and drawn "
            "like an `Image`: a file, one of the app's resources or a URL. `controls = true` puts a play / pause "
            "button, the time and a position slider below the picture. It plays on where it isn't rendered (a hidden "
            "page), sound alone, and pauses when it leaves the tree. A terminal has its sound and its `alt`. A file of "
            "sound alone plays too, without a picture.\n"
            "`Video { \"intro.mp4\" }` sets `source`. Natural size: the video's pixels as dp; with only `width` or "
            "`height` set, the other follows the aspect ratio.")
        .property("source", &Video::source, &Video::setSource)
        .doc(
            "The positional value: a resource name (`\"app:/intro.mp4\"`, or relative to the folder of the script that "
            "created the `Video`), the full path of a file (`\"C:/clips/a.mp4\"`) or an `http(s)://` URL. A change "
            "stops the old video; `\"\"`: none.")
        .property("fillMode", &Video::fillMode, &Video::setFillMode)
        .doc("How the picture fills its size when the aspect ratios differ, as `Image`'s: `\"fit\"` (default: inside, "
             "centered), `\"stretch\"`, `\"crop\"` (covers it, centered and cut off) or `\"tile\"`.")
        .property("rounding", &Video::rounding, &Video::setRounding)
        .doc("The picture's corner radius (dp); not applied to `\"tile\"`.")
        .property("poster", &Video::poster, &Video::setPoster)
        .doc("An image shown in the picture's place until the video first plays (or is sought) and has a picture, also "
             "while it loads, and again after `stop()`: a resource, as `Image`'s `source`. It is filled and rounded as "
             "the picture, and gives the size until the video's is known. A file of sound alone keeps it. `\"\"`: the "
             "video's first picture.")
        .property("fullscreen", &Video::fullscreen, &Video::setFullscreen)
        .doc(
            "**Two-way** (the transport's button sets it, Escape and Back leave). Shown over the whole window, and the "
            "window over the whole screen, until it is `false` again; then the window is as it was. The picture fits "
            "inside, and `controls` lie over it at the bottom while the pointer or a key moves, or it is paused. It "
            "ends "
            "when the window leaves full screen another way and when the `Video` isn't shown any more. Nothing in a "
            "terminal.")
        .property("subtitles", &Video::subtitles, &Video::setSubtitles)
        .doc(
            "The subtitles' file, SubRip (`.srt`) or WebVTT (`.vtt`): a resource, or the full path of a file, as "
            "`source` (not a URL). They are drawn over the picture at the bottom, above full screen's `controls`; in a "
            "terminal they are a line of text. Set another file for another language. One that can't be read is a "
            "script error, and the video plays without. `\"\"`: none.")
        .property("showSubtitles", &Video::showSubtitles, &Video::setShowSubtitles)
        .doc("**Two-way** (the transport's button sets it). Draws the `subtitles` (`true`). `false` hides them; "
             "`subtitleText` still follows.")
        .property("subtitleText", &Video::subtitleText)
        .doc("Read-only: what the `subtitles` say at `position`, without markup, lines parted by `\\n`; `\"\"` when "
             "nothing. For an app that draws them itself (with `showSubtitles = false`).")
        .property("volume", &Video::volume, &Video::setVolume)
        .doc("**Two-way** (the transport's slider sets it). The sound's gain, `1` (default) as recorded, `0` silent; "
             "more than 1 amplifies (not in a browser). Not negative.")
        .property("muted", &Video::muted, &Video::setMuted)
        .doc("**Two-way** (the transport's button sets it). Silent, keeping `volume` (`false`).")
        .property("playbackRate", &Video::playbackRate, &Video::setPlaybackRate)
        .doc("How fast it plays, `1` (default) as recorded: `2` twice as fast, `0.5` half. The sound keeps its pitch. "
             "Held to `0.25` to `4`. `position` and `duration` stay the video's own seconds.")
        .property("audioTrack", &Video::audioTrack, &Video::setAudioTrack)
        .doc(
            "**Two-way.** Which of `audioTracks` is heard: its `index`, or `\"default\"` (default), the file's own "
            "choice, which becomes that one's `index` once the video is known. Changed while it plays, the pictures go "
            "on and the sound follows after a moment. One that isn't there, or that the system can't decode, changes "
            "nothing, nor does any on a source that can't seek (a live stream). Another `source` starts with its "
            "default, unless this is set with it.")
        .property("decoder", &Video::decoder, &Video::setDecoder)
        .doc("What is to decode the pictures: `\"auto\"` (default), the GPU where it can and software where it can't, "
             "or "
             "`\"software\"` alone, the way out when a GPU's driver shows wrong pictures. `decoding` says what does. "
             "Changed while a video is open, it goes on from where it is after a moment; one that can't seek (a live "
             "stream) follows when it is opened again. A browser chooses by itself.")
        .property("loop", &Video::loop, &Video::setLoop)
        .doc("Starts over at the end instead of ending (`false`). A looping video never sends `onEnded`, but for a "
             "live stream, which can't start over and ends.")
        .property("autoplay", &Video::autoplay, &Video::setAutoplay)
        .doc("Starts playing as soon as it is there (`false`), and again whenever `source` changes.")
        .property("controls", &Video::controls, &Video::setControls)
        .doc(
            "Draws a transport below the picture (`false`), as `AudioPlayer`'s: a play / pause button, the time, a "
            "position slider, the length, mute, a volume slider where it is wide enough, subtitles where there are "
            "some, and full screen, from the skin's own controls. After an error its button tries again. The slider is "
            "disabled then, and for a source that can't seek (a live stream), where it only shows the position. "
            "`height` counts it in.")
        .property("alt", &Video::alt, &Video::setAlt)
        .doc("The line of text a terminal shows in place of the picture; without it the picture takes no space there. "
             "Not shown in a window.")
        .property("playing", &Video::playing, &Video::setPlaying)
        .doc("**Two-way.** Whether it plays: set it to play or pause. It turns `false` at the end (with `onEnded`) and "
             "with an error, and in a browser when that refuses to play it (with sound, before the user's first click "
             "or "
             "key). Played again at the end, it starts over; after an error, it opens its `source` again.")
        .property("position", &Video::position, &Video::setPosition)
        .animatable(false)
        .doc("**Two-way.** Seconds from the start, read about 15 times a second while playing; setting it seeks (held "
             "to the video) and shows the picture there, also while paused. At the end it is the `duration`, the last "
             "picture shown. A source that can't seek (a live stream) plays on, and this goes back to where it is.")
        .property("duration", &Video::duration)
        .doc("Read-only: the video's length in seconds, `0` until it is known.")
        .property("videoWidth", &Video::videoWidth)
        .doc("Read-only: the video's width in pixels, upright; `0` until it is known, and for sound alone.")
        .property("videoHeight", &Video::videoHeight)
        .doc("Read-only: the video's height in pixels, upright; `0` until it is known, and for sound alone.")
        .property("audioTracks", &Video::audioTracks)
        .doc("Read-only: the sounds the file has, in its order: `{ index, language, label, channels }` each. Empty "
             "until "
             "they are known, without sound, and in a browser that doesn't tell (Chrome and Firefox don't).")
        .property("bufferedPosition", &Video::bufferedPosition)
        .doc("Read-only: up to where the video is loaded from `position` on, in seconds, for a seek bar: a URL's as it "
             "comes, also while paused; the `duration` of a file or a resource. `0` until it is known.")
        .property("decoding", &Video::decoding)
        .doc("Read-only: what decodes the pictures, `\"gpu\"` or `\"software\"`, to show it. `\"unknown\"` until the "
             "first one is there, for sound alone, in a terminal, and where the system doesn't tell (a browser). It "
             "changes while the video plays when the GPU fails and software takes over.")
        .property("status", &Video::status)
        .doc(
            "Read-only: `\"empty\"` (no source), `\"loading\"`, `\"ready\"`, `\"buffering\"` (playing, but nothing has "
            "come yet: a slow connection) or `\"error\"`.")
        .defaultProperty("source")
        .method("play", &Video::play)
        .doc("`playing = true`. After an error it tries again, from where it was.")
        .method("pause", &Video::pause)
        .doc("`playing = false`, keeping the position.")
        .method("stop", &Video::stop)
        .doc("Stops and goes back to the start: `playing = false`, `position = 0`. No `onEnded`.")
        .method("capture", &Video::capture)
        .doc("Takes the picture that is on screen, upright and at the video's size (`videoWidth` x `videoHeight`), "
             "without subtitles, poster or controls. The future's value is a `Picture`: `source` for an `Image` (while "
             "the `Picture` is kept), `width`, `height`, `save(path)`, `encode(format)`. It fails when there is no "
             "picture yet, in a terminal and for sound alone.")
        .signal<>("onEnded")
        .doc("Called when the video played to its end (not after `stop()`, a pause or a `source` change).")
        .signal<std::string>("onError", {"message"})
        .doc("Called when the video can't be played, or not further: the file is missing, damaged or of a kind the "
             "system has no decoder for. Without a handler the message is reported as a script error.");
}

Video::Video() { setTicking(true); }

void Video::dropped() {
    if (m_playback) m_playback->setPlaying(false);
    setPlayingFromHere(false);
}

void Video::destroyed() {
    m_playback.reset();
    m_screen.leave();
    m_awake.hold(false);
    setTicking(false);
}

void Video::tick(double now) {
    if (m_status == Status::Error && !m_sourceChanged && wantsToPlay()) { // played again: another try, from there
        m_seekPending = m_trackPending = true;
        m_sourceChanged = true;
    }
    if (m_sourceChanged) load();
    // The Lua part took a source it was made with for one that loads: it was a binding to none, or is gone.
    if (!std::exchange(m_ticked, true) && m_status == Status::Empty && rawString("status", "") != "empty")
        notify("status");
    m_screen.follow();
    if (m_screen.takeEnded()) setFullscreenFromHere(false);
    update(now);
    if (std::exchange(m_subtitlesChanged, false)) loadSubtitles();
    followSubtitles();
    // Seen: rendered since the tick before this one. In a minimized window only ticks go on, and only those asked for.
    ++m_ticksUnseen;
    const bool watched = m_playback && m_playback->playing() && m_status != Status::Error && m_videoWidth > 0 &&
                         !m_terminal && m_ticksUnseen <= 2;
    m_awake.hold(watched);
    if (watched && m_ticksUnseen > 1) requestFrame();
}

std::string Video::rawString(const char* name, std::string_view otherwise) const {
    std::string value{otherwise};
    lua::State* state = luaState();
    if (!state || !pushSelf()) return value;
    if (lua::getfield(state, -1, name) == lua::Type::String) value = lua::tostring(state, -1);
    lua::pop(state, 2);
    return value;
}

void Video::load() {
    m_sourceChanged = false;
    m_playback.reset();
    m_nextPoll = 0.0;
    if (m_status == Status::Error) m_stoppedUnderBinding = false; // it stopped for what failed
    // `position` set along with the source: where it starts.
    if (!std::exchange(m_seekPending, false)) {
        set(&Video::m_position, 0.0, "position");
        m_started = false;
    }
    m_pictureShown = false;
    set(&Video::m_duration, 0.0, "duration");
    set(&Video::m_videoWidth, 0, "videoWidth");
    set(&Video::m_videoHeight, 0, "videoHeight");
    set(&Video::m_audioTracks, {}, "audioTracks");
    set(&Video::m_bufferedPosition, 0.0, "bufferedPosition");
    set(&Video::m_decoding, Decoding::Unknown, "decoding");
    if (!std::exchange(m_trackPending, false) && !isFunction("audioTrack"))
        set(&Video::m_audioTrack, AudioTrackChoice{DefaultTrack::Default}, "audioTrack");
    lua::State* state = luaState();
    if (m_source.empty() || !state) {
        set(&Video::m_status, Status::Empty, "status");
        return;
    }
    if (pushSelf()) {
        lua::getfield(state, -1, "__terminal");
        m_terminal = lua::toboolean(state, -1);
        lua::pop(state, 2);
    }
    auto media = findMedia(luaui::resourcesOf(state), rawString("__base", videoDefaultBase), m_source);
    if (!media) {
        fail(media.error());
        return;
    }
    m_playback = openPlayback(
        std::move(*media), Playback::Options{.start = std::isfinite(m_position) ? std::max(0.0, m_position) : 0.0,
                                             .loop = m_loop,
                                             .gain = gain(),
                                             .rate = m_playbackRate,
                                             .pictures = !m_terminal,
                                             .soundTrack = wantedTrack(),
                                             .decoder = m_decoder});
    set(&Video::m_status, Status::Loading, "status");
    if (m_autoplay && !m_playing) setPlayingFromHere(true);
}

void Video::fail(const std::string& message) {
    set(&Video::m_status, Status::Error, "status");
    setPlayingFromHere(false);
    if (!emit("onError", message)) luaui::reportError("Video: " + message);
}

void Video::loadSubtitles() {
    m_subtitlesLoad.cancel();
    m_cues.set({});
    lua::State* state = luaState();
    if (m_subtitles.empty() || !state) {
        m_subtitlesThere = false;
        return;
    }
    const auto failed = [this](const std::string& why) {
        m_subtitlesThere = false;
        luaui::reportError("Video: subtitles: " + why);
    };
    auto file = findMedia(luaui::resourcesOf(state), rawString("__base", videoDefaultBase), m_subtitles);
    if (!file) return failed(file.error());
    m_subtitlesLoad = runAsync([file = std::move(*file)] { return readSubtitles(file); },
                               [this, failed](std::expected<Subtitles, std::string> read) {
                                   requestFrame();
                                   if (!read) return failed(read.error());
                                   m_cues.set(std::move(*read));
                                   m_subtitlesThere = true;
                               });
}

void Video::followSubtitles() {
    const bool there = m_playback && (m_status == Status::Ready || m_status == Status::Buffering);
    const double place = there ? m_playback->position() : 0.0;
    m_cues.follow(there ? std::optional{place} : std::nullopt);
    set(&Video::m_subtitleText, m_cues.text(), "subtitleText");
    if (!there || !m_playback->playing() || m_cues.subtitles().empty()) return;
    // For where no picture asks for frames: a terminal, a hidden page.
    double next = m_cues.subtitles().nextChange(place);
    if (m_loop && m_duration > place) next = std::min(next, m_duration);
    requestFrameAfter(std::max((next - place) / audio::heldRate(m_playbackRate), cueLeastWait)); // infinite: no request
}

Future<std::shared_ptr<const Picture>> Video::capture() {
    auto shown = m_playback ? m_playback->capture()
                            : std::expected<ShownPicture, std::string>{std::unexpect, noPictureYet};
    if (!shown) {
        auto [promise, future] = makePromise<std::shared_ptr<const Picture>>();
        promise.reject("Video:capture: " + shown.error());
        return future;
    }
    return runAsync([shown = std::move(*shown)] mutable { return holdPicture(makePicture(std::move(shown))); });
}

void Video::update(double now) {
    if (!m_playback || m_status == Status::Error) {
        if (m_playing) setPlayingFromHere(false);
        return;
    }
    Playback& playback = *m_playback;
    if (wantsToPlay() && playback.mustReopen()) { // played again at the end: the next tick opens it
        m_sourceChanged = m_trackPending = true;
        requestFrame();
        return;
    }
    const bool sought = std::exchange(m_seekPending, false);
    if (sought) playback.seek(m_position);
    const bool toggled = playback.playing() != wantsToPlay();
    if (wantsToPlay()) m_started = true;
    playback.setPlaying(wantsToPlay());
    if (std::exchange(m_trackPending, false)) playback.setSoundTrack(wantedTrack());
    playback.update(now);

    const MediaInfo& info = playback.info();
    const bool sideways = info.rotation == Rotation::Clockwise90 || info.rotation == Rotation::Clockwise270;
    set(&Video::m_videoWidth, sideways ? info.height : info.width, "videoWidth");
    set(&Video::m_videoHeight, sideways ? info.width : info.height, "videoHeight");
    set(&Video::m_duration, info.duration, "duration");
    set(&Video::m_decoding, playback.decoding(), "decoding");
    if (playback.status() == Playback::Status::Error) {
        fail(playback.error());
        return;
    }
    set(&Video::m_status, statusOf(playback.status()), "status");
    updateTracks();
    const bool ended = playback.takeEnded();
    if (sought || toggled || ended || !playback.playing() || now >= m_nextPoll) {
        m_nextPoll = now + positionPoll;
        set(&Video::m_position, playback.position(), "position");
        set(&Video::m_bufferedPosition, playback.loadedUntil(), "bufferedPosition");
    }
    if (playback.takeStopped()) setPlayingFromHere(false);
    if (!ended) return;
    setPlayingFromHere(false);
    emit("onEnded");
}

void Video::updateTracks() {
    if (m_status == Status::Loading) return;
    const std::vector<SoundTrack>& tracks = m_playback->info().soundTracks;
    if (m_audioTracks.size() != tracks.size()) {
        std::vector<AudioTrack> list;
        for (const SoundTrack& track : tracks)
            list.push_back({.index = static_cast<int>(list.size()) + 1,
                            .language = languageTag(track.language),
                            .label = track.label,
                            .channels = track.channels});
        set(&Video::m_audioTracks, list, "audioTracks");
    }
    // A function says the same again at every sync: that isn't another wish.
    const AudioTrackChoice heard = tracks.empty()
                                       ? AudioTrackChoice{DefaultTrack::Default}
                                       : AudioTrackChoice{static_cast<int>(m_playback->soundTrack()) + 1};
    if (heard != m_audioTrack && !isFunction("audioTrack")) set(&Video::m_audioTrack, heard, "audioTrack");
}

std::optional<std::size_t> Video::wantedTrack() const {
    const int* const index = std::get_if<int>(&m_audioTrack);
    if (!index) return std::nullopt;
    return static_cast<std::size_t>(std::max(*index, 0)) - 1; // 0: none has such a number
}

template <class T>
void Video::set(T Video::* member, const T& value, std::string_view property) {
    if (this->*member == value) return;
    this->*member = value;
    notify(property);
}

bool Video::isFunction(const char* property) const {
    lua::State* state = luaState();
    if (!state || !pushSelf()) return false;
    const bool function = lua::getfield(state, -1, property) == lua::Type::Function;
    lua::pop(state, 2);
    return function;
}

void Video::setPlayingFromHere(bool playing) {
    if (playing == wantsToPlay()) return;
    if (!playing && m_playing && isFunction("playing")) {
        // The function returns its own value at every sync: remember the stop until it returns false.
        m_stoppedUnderBinding = true;
        emit("onPlayingChanged", false);
        return;
    }
    m_stoppedUnderBinding = false;
    m_playing = playing;
    notify("playing");
}

void Video::setFullscreenFromHere(bool fullscreen) {
    if (fullscreen == wantsFullscreen()) return;
    requestFrame();
    if (!fullscreen && isFunction("fullscreen")) { // as `playing`
        m_leftUnderBinding = true;
        emit("onFullscreenChanged", false);
        return;
    }
    m_leftUnderBinding = false;
    m_fullscreen = fullscreen;
    notify("fullscreen");
}

void Video::stop() {
    setPlayingFromHere(false);
    m_seekPending = m_playback != nullptr;
    set(&Video::m_position, 0.0, "position");
    m_started = false;
    requestFrame();
}

float Video::gain() const {
    if (m_muted) return 0.0f;
    return std::isfinite(m_volume) ? static_cast<float>(std::max(0.0, m_volume)) : 1.0f;
}

void Video::setSource(std::string source) {
    if (source == m_source) return;
    m_source = std::move(source);
    m_sourceChanged = true;
}
void Video::setPoster(std::string poster) {
    if (poster == m_poster) return;
    m_poster = std::move(poster);
    m_posterName.reset();
}
void Video::setFullscreen(bool fullscreen) {
    if (!fullscreen) m_leftUnderBinding = false;
    m_fullscreen = fullscreen; // render() follows it
}
void Video::setSubtitles(std::string subtitles) {
    if (subtitles == m_subtitles) return;
    m_subtitles = std::move(subtitles);
    m_subtitlesChanged = true;
}
void Video::setVolume(double volume) {
    m_volume = volume;
    if (m_playback) m_playback->setGain(gain());
}
void Video::setMuted(bool muted) {
    m_muted = muted;
    if (m_playback) m_playback->setGain(gain());
}
void Video::setPlaybackRate(double rate) {
    if (rate == m_playbackRate) return;
    m_playbackRate = rate;
    if (m_playback) m_playback->setRate(rate);
}
void Video::setAudioTrack(AudioTrackChoice track) {
    m_audioTrack = track;
    m_trackPending = true;
}
void Video::setDecoder(DecoderChoice decoder) {
    m_decoder = decoder;
    if (m_playback) m_playback->setDecoder(decoder);
}
void Video::setLoop(bool loop) {
    m_loop = loop;
    if (m_playback) m_playback->setLoop(loop);
}
void Video::setPlaying(bool playing) {
    if (!playing) m_stoppedUnderBinding = false;
    m_playing = playing;
}
void Video::setPosition(double seconds) {
    if (seconds != m_position) m_started = true;
    m_position = seconds; // held to the video by update(), which writes it back
    m_seekPending = true;
}

// ---- drawing

const ImageCache::Image* Video::posterImage(const imlui::Frame& frame) {
    if (!posterShows() || frame.characters() || !frame.images()) return nullptr;
    if (!m_posterName) {
        const auto name = resolveName(rawString("__base", videoDefaultBase), m_poster);
        if (!name) luaui::reportError("Video: invalid poster '" + m_poster + "'");
        m_posterName = name.value_or("");
    }
    if (m_posterName->empty()) return nullptr;
    const ImageCache::Image& image = frame.images()->get(*m_posterName);
    if (image.ready()) return &image;
    if (!image.loading()) { // told once: the picture alone from now on
        luaui::reportError("Video: poster: " + image.error());
        m_posterName = "";
    }
    return nullptr;
}

Video::Layout Video::layout(const imlui::Frame& frame, float width, float height) {
    Layout l;
    if (m_controls) l.bar = audio::transportSize(width > 0.0f ? width : audio::transportNaturalWidth()).y;
    if (!frame.characters()) {
        ImVec2 natural{static_cast<float>(m_videoWidth), static_cast<float>(m_videoHeight)};
        if (m_videoWidth == 0)
            if (const ImageCache::Image* poster = posterImage(frame))
                natural = {static_cast<float>(poster->width()), static_cast<float>(poster->height())};
        l.picture = imageSize(natural, frame.dp(1.0f), width, height > 0.0f ? std::max(height - l.bar, 1.0f) : 0.0f);
    }
    l.width = l.picture.x;
    if (m_controls && l.width <= 0.0f) l.width = width > 0.0f ? width : audio::transportNaturalWidth();
    return l;
}

std::optional<ImVec2> Video::intrinsicSize(const imlui::Frame& frame, float maxWidth) {
    const float height = frame.size("height");
    if (height < 0) return std::nullopt; // fills a height known only where it renders
    const float width = frame.widthIn(maxWidth);
    const Layout l = layout(frame, width, height);
    if (!frame.characters()) return ImVec2{l.width, l.picture.y + l.bar};
    ImVec2 below{l.width, l.bar};
    if (hasCueLine()) {
        below.x = std::max(below.x, cueLineWidth(m_subtitleText, l.width));
        below.y += text::textInSize({}, videoAltStyle, 0.0f).y;
    }
    if (m_alt.empty()) return below;
    const std::optional<ImVec2> alt = width > 0.0f ? text::textInSize(m_alt, videoAltStyle, width)
                                                   : text::textSize(m_alt, videoAltStyle);
    if (!alt) return std::nullopt;
    return ImVec2{std::max(below.x, alt->x), alt->y + below.y};
}

void Video::render(imlui::Frame& frame) {
    m_ticksUnseen = 0;
    if (m_screen.takeEnded()) setFullscreenFromHere(false); // another took over in this frame
    if (wantsFullscreen() && !frame.characters())
        m_screen.enter();
    else
        m_screen.leave();

    const Layout l = layout(frame, frame.resolvedWidth(0.0f), frame.resolvedHeight(0.0f));
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::BeginGroup();
    if (frame.characters()) {
        renderAlt(frame);
        float barTop = pos.y + ImGui::GetItemRectSize().y;
        if (hasCueLine()) {
            ImGui::SetCursorScreenPos({pos.x, barTop});
            renderCueLine(frame, l.width);
            barTop += ImGui::GetItemRectSize().y;
        }
        // Seen by its controls alone, which its position moves; without them nothing asks for a frame.
        if (m_playback && m_controls) (void)m_playback->present(0);
        if (m_controls) {
            ImGui::SetCursorScreenPos({pos.x, barTop});
            renderControls(frame, l.width);
        }
        ImGui::EndGroup();
        return;
    }
    Playback::Picture picture;
    if (m_playback) picture = m_playback->present(frame.images() ? frame.images()->maxTextureSize() : 0);
    m_pictureShown = picture.shown;
    if (m_screen.on()) {
        ImGui::Dummy({l.width, l.picture.y + l.bar}); // its place, for when it is back
        renderFullscreen(frame, picture);
    } else {
        m_screen.giveFocusBack();
        ImGui::Dummy(l.picture);
        drawPicture(frame, pos, l.picture, m_fillMode, frame.dp(m_rounding), picture);
        drawSubtitles(frame, pos, {pos.x + l.picture.x, pos.y + l.picture.y});
        if (m_controls) {
            ImGui::SetCursorScreenPos({pos.x, pos.y + l.picture.y});
            renderControls(frame, l.width);
        }
    }
    ImGui::EndGroup();
}

void Video::renderFullscreen(imlui::Frame& frame, const Playback::Picture& picture) {
    const FullScreen::Cover c = m_screen.begin(m_controls && (!wantsToPlay() || m_barHovered));
    drawPicture(frame, c.min, {c.max.x - c.min.x, c.max.y - c.min.y}, FillMode::Fit, 0.0f, picture);
    m_barHovered = false;
    float textBottom = c.workMax.y;
    if (m_controls && c.controls) {
        const float pad = frame.dp(barPadding);
        const float width = std::max(c.workMax.x - c.workMin.x - 2.0f * pad, 1.0f);
        const float top = c.workMax.y - audio::transportSize(width).y - 2.0f * pad;
        textBottom = top;
        const Color surface = frame.scheme().surfaceContainer;
        // Down to the edge, under a phone's bar.
        ImGui::GetWindowDrawList()->AddRectFilled({c.min.x, top}, c.max, surface.u32());
        // A finger leaves the pointer where it was lifted.
        const ImGuiIO& io = ImGui::GetIO();
        m_barHovered = io.MouseSource != ImGuiMouseSource_TouchScreen && ImGui::IsMousePosValid() && io.MousePos.y >= top;
        ImGui::SetCursorScreenPos({c.workMin.x + pad, top + pad});
        widgets::pushSurface(surface);
        renderControls(frame, width);
        widgets::popSurface();
    }
    drawSubtitles(frame, c.workMin, {c.workMax.x, textBottom});
    m_screen.end();
    if (c.dismissed) setFullscreenFromHere(false);
}

void Video::renderAlt(const imlui::Frame& frame) {
    const float width = frame.resolvedWidth(0.0f);
    const Color color = frame.scheme().onSurfaceVariant;
    if (m_alt.empty())
        ImGui::Dummy({0.0f, 0.0f});
    else if (width > 0.0f)
        text::textIn(m_alt, videoAltStyle, color, width, 0.0f);
    else
        text::text(m_alt, videoAltStyle, color);
}

void Video::renderCueLine(const imlui::Frame&, float width) {
    text::textIn(oneLine(m_subtitleText), videoAltStyle, std::nullopt, cueLineWidth(m_subtitleText, width));
}

void Video::drawSubtitles(const imlui::Frame& frame, ImVec2 min, ImVec2 max) {
    if (!m_showSubtitles || (posterShows() && !m_started)) return;
    m_cues.draw(frame, min, max);
}

void Video::drawPicture(const imlui::Frame& frame, ImVec2 pos, ImVec2 size, FillMode fillMode, float rounding,
                        const Playback::Picture& picture) {
    if (size.x <= 0.0f || size.y <= 0.0f) return;
    const Color color{1.0f, 1.0f, 1.0f, ImGui::GetStyle().Alpha}; // as Image's
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (posterShows()) {
        const ImageCache::Image* image = posterImage(frame);
        if (!image) return; // it loads: nothing, rather than the video's picture for a moment
        placeImage(pos, size, {static_cast<float>(image->width()), static_cast<float>(image->height())}, frame.dp(1.0f),
                   fillMode, videoQuads);
        // Its part of an atlas page.
        const ImVec2 from = image->uvMin(), to = image->uvMax();
        const auto inTexture = [&](ImVec2 uv) {
            return ImVec2{from.x + uv.x * (to.x - from.x), from.y + uv.y * (to.y - from.y)};
        };
        const float radius = videoQuads.size() == 1 ? rounding : 0.0f;
        for (const ImageQuad& q : videoQuads)
            dl->AddImageRounded(image->texture(), q.min, q.max, inTexture(q.uvMin), inTexture(q.uvMax), color.u32(),
                                radius);
        return;
    }
    if (!picture.shown) return;
    placeImage(pos, size, {static_cast<float>(m_videoWidth), static_cast<float>(m_videoHeight)}, frame.dp(1.0f),
               fillMode, videoQuads);
    const float radius = videoQuads.size() == 1 ? rounding : 0.0f;
    if (picture.shader) picture.shader->begin(*dl, picture.constants);
    for (const ImageQuad& q : videoQuads)
        drawTurned(dl, picture.texture, q, picture.rotation, color.u32(), radius);
    if (picture.shader) ShaderPicture::end(*dl);
}

void Video::renderControls(const imlui::Frame& frame, float width) {
    // Of sound alone there is nothing to see.
    const bool toSee = !m_playback || m_status == Status::Loading || m_videoWidth > 0 || !m_poster.empty();
    const audio::TransportState shown{.playing = wantsToPlay(),
                                      .position = m_position,
                                      .duration = m_duration,
                                      .enabled = m_playback || m_status == Status::Error,
                                      .seekable = m_status != Status::Error && (!m_playback || m_playback->seekable()),
                                      .volume = m_volume,
                                      .muted = m_muted,
                                      .subtitles = m_subtitlesThere ? std::optional{m_showSubtitles} : std::nullopt,
                                      .fullscreen = !frame.characters() && (toSee || wantsFullscreen())
                                                        ? std::optional{wantsFullscreen()}
                                                        : std::nullopt,
                                      .characters = frame.characters()};
    const audio::TransportResult r = audio::transport("##transport", shown, width, &frame);
    if (r.muted && *r.muted != m_muted) {
        setMuted(*r.muted);
        notify("muted");
    }
    if (r.volume && *r.volume != m_volume) {
        setVolume(*r.volume);
        notify("volume");
    }
    if (r.subtitles) set(&Video::m_showSubtitles, *r.subtitles, "showSubtitles");
    if (r.fullscreen) setFullscreenFromHere(*r.fullscreen);
    if (!r.toggled && !r.seekTo) return;
    if (r.seekTo) {
        m_seekPending = m_started = true;
        set(&Video::m_position, *r.seekTo, "position");
    }
    if (r.toggled) setPlayingFromHere(!wantsToPlay());
    if (m_status != Status::Error) update(clockTime()); // else the next tick tries again
    requestFrame();
}

} // namespace imlui::video
