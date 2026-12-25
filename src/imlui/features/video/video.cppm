// Video: a video (or sound alone, without a picture) as an element: a file, one of the app's resources or a URL, played
// by a Playback (imlui.features.video.playback) and drawn like an Image. Its properties follow AudioPlayer's
// (imlui.features.audio.player) where they mean the same, and its controls are the same transport.
//
// It ticks from its creation, rendered or not, as AudioPlayer does: its sound goes on in a hidden page. A container that
// drops it pauses it. In a terminal it is its sound and its `alt`: the pictures aren't decoded.
export module imlui.features.video.video;

import std;

import imgui;
import lua;
import imlui.color;
import imlui.features.audio.files;
import imlui.features.audio.transport;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.playback;
import imlui.image.fill_mode;
import imlui.image.image_cache;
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
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.enum_names;

export namespace imlui::video {

/// A video as an element.
///
/// Props:   source = "" (positional; a resource name, relative ones resolved against the creating script's folder, a
///          full path of a file, or an http(s) URL), fillMode = "fit" ("stretch", "crop", "tile"), rounding = 0 (dp),
///          playbackRate = 1 (0.25 to 4), loop = false, autoplay = false, controls = false, alt = "" (a terminal's text)
/// Two-way: playing, position (seconds; a write seeks), volume = 1, muted = false (the transport's)
/// Read-only: status ("empty", "loading", "ready", "buffering", "error"), duration, videoWidth, videoHeight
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
    [[nodiscard]] double volume() const { return m_volume; }
    void setVolume(double volume);
    [[nodiscard]] bool muted() const { return m_muted; }
    void setMuted(bool muted);
    [[nodiscard]] double playbackRate() const { return m_playbackRate; }
    void setPlaybackRate(double rate);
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

    void play() { setPlayingFromHere(true); }
    void pause() { setPlayingFromHere(false); }
    void stop();

private:
    /// The element's own field `name` as a string, or `otherwise`.
    [[nodiscard]] std::string rawString(const char* name, std::string_view otherwise) const;
    void load();
    /// Brings the playback to what the properties say and the properties to what it did.
    void update(double now);
    void fail(const std::string& message);
    /// `playing`, unless it ended while it is a function binding that still returns true.
    [[nodiscard]] bool wantsToPlay() const { return m_playing && !m_stoppedUnderBinding; }
    [[nodiscard]] bool playingIsFunction() const;
    void setPlayingFromHere(bool playing);
    template <class T>
    void set(T Video::* member, const T& value, std::string_view property);
    [[nodiscard]] float gain() const;

    struct Layout {
        ImVec2 picture{0.0f, 0.0f};
        float width = 0.0f; ///< of the whole
        float bar = 0.0f;   ///< the transport's height; 0 without
    };
    [[nodiscard]] Layout layout(const imlui::Frame& frame, float width, float height) const;
    void renderAlt(const imlui::Frame& frame);
    void renderPicture(imlui::Frame& frame, ImVec2 size, const Playback::Picture& picture);
    void renderControls(float width);

    std::string m_source;
    FillMode m_fillMode = FillMode::Fit;
    float m_rounding = 0.0f;
    double m_volume = 1.0;
    bool m_muted = false;
    double m_playbackRate = 1.0;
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

    std::unique_ptr<Playback> m_playback;
    bool m_ticked = false;
    bool m_sourceChanged = false;
    bool m_seekPending = false;         ///< `position` was set: seek there
    bool m_stoppedUnderBinding = false; ///< wantsToPlay()
    double m_nextPoll = 0.0;            ///< the app clock time the position is read again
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

module :private;

namespace imlui::video {

namespace {

/// How often a video that plays tells its position, as AudioPlayer.
constexpr double positionPoll = 1.0 / 15.0;
constexpr TextStyle videoAltStyle = TextStyle::BodyMedium;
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
    return starts("http://") || starts("https://");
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
    type.doc("A video, played by the system's own decoder (H.264 and AAC in an MP4 play wherever videos do) and drawn "
             "like an `Image`: a file, one of the app's resources or a URL. `controls = true` puts a play / pause "
             "button, the time and a position slider below the picture. It plays on where it isn't rendered (a hidden "
             "page), sound alone, and pauses when it leaves the tree. A terminal has its sound and its `alt`. A file of "
             "sound alone plays too, without a picture.\n"
             "`Video { \"intro.mp4\" }` sets `source`. Natural size: the video's pixels as dp; with only `width` or "
             "`height` set, the other follows the aspect ratio.")
        .property("source", &Video::source, &Video::setSource)
        .doc("The positional value: a resource name (`\"app:/intro.mp4\"`, or relative to the folder of the script that "
             "created the `Video`), the full path of a file (`\"C:/clips/a.mp4\"`) or an `http(s)://` URL. A change "
             "stops the old video; `\"\"`: none.")
        .property("fillMode", &Video::fillMode, &Video::setFillMode)
        .doc("How the picture fills its size when the aspect ratios differ, as `Image`'s: `\"fit\"` (default: inside, "
             "centered), `\"stretch\"`, `\"crop\"` (covers it, centered and cut off) or `\"tile\"`.")
        .property("rounding", &Video::rounding, &Video::setRounding)
        .doc("The picture's corner radius (dp); not applied to `\"tile\"`.")
        .property("volume", &Video::volume, &Video::setVolume)
        .doc("**Two-way** (the transport's slider sets it). The sound's gain, `1` (default) as recorded, `0` silent; "
             "more than 1 amplifies (not in a browser). Not negative.")
        .property("muted", &Video::muted, &Video::setMuted)
        .doc("**Two-way** (the transport's button sets it). Silent, keeping `volume` (`false`).")
        .property("playbackRate", &Video::playbackRate, &Video::setPlaybackRate)
        .doc("How fast it plays, `1` (default) as recorded: `2` twice as fast, `0.5` half. The sound keeps its pitch. "
             "Held to `0.25` to `4`. `position` and `duration` stay the video's own seconds.")
        .property("loop", &Video::loop, &Video::setLoop)
        .doc("Starts over at the end instead of ending (`false`). A looping video never sends `onEnded`.")
        .property("autoplay", &Video::autoplay, &Video::setAutoplay)
        .doc("Starts playing as soon as it is there (`false`), and again whenever `source` changes.")
        .property("controls", &Video::controls, &Video::setControls)
        .doc("Draws a transport below the picture (`false`), as `AudioPlayer`'s: a play / pause button, the time, a "
             "position slider and the length, from the skin's own controls. After an error its button tries again. "
             "`height` counts it in.")
        .property("alt", &Video::alt, &Video::setAlt)
        .doc("The line of text a terminal shows in place of the picture; without it the picture takes no space there. "
             "Not shown in a window.")
        .property("playing", &Video::playing, &Video::setPlaying)
        .doc("**Two-way.** Whether it plays: set it to play or pause. It turns `false` at the end (with `onEnded`) and "
             "with an error, and in a browser when that refuses to play it (with sound, before the user's first click or "
             "key). Played again at the end, it starts over; after an error, it opens its `source` again.")
        .property("position", &Video::position, &Video::setPosition)
        .animatable(false)
        .doc("**Two-way.** Seconds from the start, read about 15 times a second while playing; setting it seeks (held "
             "to the video) and shows the picture there, also while paused. At the end it is the `duration`, the last "
             "picture shown.")
        .property("duration", &Video::duration)
        .doc("Read-only: the video's length in seconds, `0` until it is known.")
        .property("videoWidth", &Video::videoWidth)
        .doc("Read-only: the video's width in pixels, upright; `0` until it is known, and for sound alone.")
        .property("videoHeight", &Video::videoHeight)
        .doc("Read-only: the video's height in pixels, upright; `0` until it is known, and for sound alone.")
        .property("status", &Video::status)
        .doc("Read-only: `\"empty\"` (no source), `\"loading\"`, `\"ready\"`, `\"buffering\"` (playing, but nothing has "
             "come yet: a slow connection) or `\"error\"`.")
        .defaultProperty("source")
        .method("play", &Video::play)
        .doc("`playing = true`. After an error it tries again, from where it was.")
        .method("pause", &Video::pause)
        .doc("`playing = false`, keeping the position.")
        .method("stop", &Video::stop)
        .doc("Stops and goes back to the start: `playing = false`, `position = 0`. No `onEnded`.")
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
    setTicking(false);
}

void Video::tick(double now) {
    if (m_status == Status::Error && !m_sourceChanged && wantsToPlay()) { // played again: another try, from there
        m_seekPending = true;
        m_sourceChanged = true;
    }
    if (m_sourceChanged) load();
    // The Lua part took a source it was made with for one that loads: it was a binding to none, or is gone.
    if (!std::exchange(m_ticked, true) && m_status == Status::Empty && rawString("status", "") != "empty")
        notify("status");
    update(now);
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
    if (!std::exchange(m_seekPending, false)) set(&Video::m_position, 0.0, "position");
    set(&Video::m_duration, 0.0, "duration");
    set(&Video::m_videoWidth, 0, "videoWidth");
    set(&Video::m_videoHeight, 0, "videoHeight");
    lua::State* state = luaState();
    if (m_source.empty() || !state) {
        set(&Video::m_status, Status::Empty, "status");
        return;
    }
    bool terminal = false;
    if (pushSelf()) {
        lua::getfield(state, -1, "__terminal");
        terminal = lua::toboolean(state, -1);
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
                                             .pictures = !terminal});
    set(&Video::m_status, Status::Loading, "status");
    if (m_autoplay && !m_playing) setPlayingFromHere(true);
}

void Video::fail(const std::string& message) {
    set(&Video::m_status, Status::Error, "status");
    setPlayingFromHere(false);
    if (!emit("onError", message)) luaui::reportError("Video: " + message);
}

void Video::update(double now) {
    if (!m_playback || m_status == Status::Error) {
        if (m_playing) setPlayingFromHere(false);
        return;
    }
    Playback& playback = *m_playback;
    const bool sought = std::exchange(m_seekPending, false);
    if (sought) playback.seek(m_position);
    const bool toggled = playback.playing() != wantsToPlay();
    playback.setPlaying(wantsToPlay());
    playback.update(now);

    const MediaInfo& info = playback.info();
    const bool sideways = info.rotation == Rotation::Clockwise90 || info.rotation == Rotation::Clockwise270;
    set(&Video::m_videoWidth, sideways ? info.height : info.width, "videoWidth");
    set(&Video::m_videoHeight, sideways ? info.width : info.height, "videoHeight");
    set(&Video::m_duration, info.duration, "duration");
    if (playback.status() == Playback::Status::Error) {
        fail(playback.error());
        return;
    }
    set(&Video::m_status, statusOf(playback.status()), "status");
    const bool ended = playback.takeEnded();
    if (sought || toggled || ended || !playback.playing() || now >= m_nextPoll) {
        m_nextPoll = now + positionPoll;
        set(&Video::m_position, playback.position(), "position");
    }
    if (playback.takeStopped()) setPlayingFromHere(false);
    if (!ended) return;
    setPlayingFromHere(false);
    emit("onEnded");
}

template <class T>
void Video::set(T Video::* member, const T& value, std::string_view property) {
    if (this->*member == value) return;
    this->*member = value;
    notify(property);
}

bool Video::playingIsFunction() const {
    lua::State* state = luaState();
    if (!state || !pushSelf()) return false;
    const bool function = lua::getfield(state, -1, "playing") == lua::Type::Function;
    lua::pop(state, 2);
    return function;
}

void Video::setPlayingFromHere(bool playing) {
    if (playing == wantsToPlay()) return;
    if (!playing && m_playing && playingIsFunction()) {
        // The function returns its own value at every sync: remember the stop until it returns false.
        m_stoppedUnderBinding = true;
        emit("onPlayingChanged", false);
        return;
    }
    m_stoppedUnderBinding = false;
    m_playing = playing;
    notify("playing");
}

void Video::stop() {
    setPlayingFromHere(false);
    m_seekPending = m_playback != nullptr;
    set(&Video::m_position, 0.0, "position");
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
void Video::setLoop(bool loop) {
    m_loop = loop;
    if (m_playback) m_playback->setLoop(loop);
}
void Video::setPlaying(bool playing) {
    if (!playing) m_stoppedUnderBinding = false;
    m_playing = playing;
}
void Video::setPosition(double seconds) {
    m_position = seconds; // held to the video by update(), which writes it back
    m_seekPending = true;
}

// ---- drawing

Video::Layout Video::layout(const imlui::Frame& frame, float width, float height) const {
    Layout l;
    if (m_controls) l.bar = audio::transportSize(width > 0.0f ? width : audio::transportNaturalWidth()).y;
    if (!frame.characters())
        l.picture = imageSize({static_cast<float>(m_videoWidth), static_cast<float>(m_videoHeight)}, frame.dp(1.0f),
                              width, height > 0.0f ? std::max(height - l.bar, 1.0f) : 0.0f);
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
    if (m_alt.empty()) return ImVec2{l.width, l.bar};
    const std::optional<ImVec2> alt = width > 0.0f ? text::textInSize(m_alt, videoAltStyle, width)
                                                   : text::textSize(m_alt, videoAltStyle);
    if (!alt) return std::nullopt;
    return ImVec2{std::max(l.width, alt->x), alt->y + l.bar};
}

void Video::render(imlui::Frame& frame) {
    const Layout l = layout(frame, frame.resolvedWidth(0.0f), frame.resolvedHeight(0.0f));
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::BeginGroup();
    float barTop = pos.y + l.picture.y;
    if (frame.characters()) {
        renderAlt(frame);
        barTop = pos.y + ImGui::GetItemRectSize().y;
        // Seen by its controls alone, which its position moves; without them nothing asks for a frame.
        if (m_playback && m_controls) (void)m_playback->present(0);
    } else {
        Playback::Picture picture;
        if (m_playback) picture = m_playback->present(frame.images() ? frame.images()->maxTextureSize() : 0);
        renderPicture(frame, l.picture, picture);
    }
    if (m_controls) {
        ImGui::SetCursorScreenPos({pos.x, barTop});
        renderControls(l.width);
    }
    ImGui::EndGroup();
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

void Video::renderPicture(imlui::Frame& frame, ImVec2 size, const Playback::Picture& picture) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    if (!picture.shown || size.x <= 0.0f || size.y <= 0.0f) return;

    const Color color{1.0f, 1.0f, 1.0f, ImGui::GetStyle().Alpha}; // as Image's
    ImDrawList* dl = frame.drawList();
    placeImage(pos, size, {static_cast<float>(m_videoWidth), static_cast<float>(m_videoHeight)}, frame.dp(1.0f),
               m_fillMode, videoQuads);
    const float radius = videoQuads.size() == 1 ? frame.dp(m_rounding) : 0.0f;
    for (const ImageQuad& q : videoQuads)
        drawTurned(dl, picture.texture, q, picture.rotation, color.u32(), radius);
}

void Video::renderControls(float width) {
    const audio::TransportState shown{.playing = wantsToPlay(),
                                      .position = m_position,
                                      .duration = m_duration,
                                      .enabled = m_playback || m_status == Status::Error,
                                      .seekable = m_status != Status::Error,
                                      .volume = m_volume,
                                      .muted = m_muted};
    const audio::TransportResult r = audio::transport("##transport", shown, width);
    if (r.muted && *r.muted != m_muted) {
        setMuted(*r.muted);
        notify("muted");
    }
    if (r.volume && *r.volume != m_volume) {
        setVolume(*r.volume);
        notify("volume");
    }
    if (!r.toggled && !r.seekTo) return;
    if (r.seekTo) {
        m_seekPending = true;
        set(&Video::m_position, *r.seekTo, "position");
    }
    if (r.toggled) setPlayingFromHere(!wantsToPlay());
    if (m_status != Status::Error) update(clockTime()); // else the next tick tries again
    requestFrame();
}

} // namespace imlui::video
