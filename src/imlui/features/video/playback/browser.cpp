// In a browser: a <video> element nobody sees, per playback. The browser fetches, decodes, sounds and keeps the time;
// web/video.lib.js follows the element's events and puts its pictures into a WebGL texture of the app's context (no pixel
// comes to the app). Here is what the app's side needs: the frames asked for, the app's volume, and whether anybody sees
// it.
//
// The events ask for frames (imlui_web_video_changed()), and each new picture does while the video is seen. Unseen, the
// video goes on without them.
module;

#include <emscripten/emscripten.h>
#include <stddef.h>
#include <stdint.h>

// web/video.lib.js
extern "C" {
/// The video's number, from 1. `kind`: MediaSource::Kind's; `source`: a path or a URL, and for bytes their name.
int imlui_web_video_open(int kind, const char* source, const void* bytes, size_t size);
void imlui_web_video_close(int video);
void imlui_web_video_play(int video, bool on);
void imlui_web_video_seek(int video, double seconds);
void imlui_web_video_loop(int video, bool on);
void imlui_web_video_volume(int video, double volume);
void imlui_web_video_rate(int video, double rate);
void imlui_web_video_seen(int video, bool on);
/// Fills `numbers` (Numbers) and returns StateBits. The news among them are told once.
int imlui_web_video_state(int video, double* numbers);
/// Its sound tracks, once it is opened: a line with the language and one with the label for each, a string to free().
char* imlui_web_video_tracks(int video);
void imlui_web_video_choose_track(int video, int index);
/// Why it can't be played: a string to free().
char* imlui_web_video_error(int video);
/// The GL texture with the picture of this moment; 0 without one.
uint32_t imlui_web_video_picture(int video, int maxTextureSize);
/// The size of the picture in that texture, into `size` (two ints); 0 x 0 without one.
void imlui_web_video_picture_size(int video, int* size);
/// Reads its pixels, RGBA, into `pixels`; false when the browser doesn't give them.
bool imlui_web_video_picture_read(int video, void* pixels);
}

module imlui.features.video.playback;

import std;

import imgui;
import imlui.features.audio.service;
import imlui.features.audio.time_stretch;
import imlui.features.video.frame;
import imlui.features.video.picture;
import imlui.log;
import imlui.runtime.frame_request;

namespace imlui::video {

namespace {

enum StateBits : int {
    Opened = 1,         ///< its length and size are known
    Starved = 2,        ///< it should play and has nothing to
    Ended = 4,          ///< news
    Stopped = 8,        ///< news: paused, not by the app
    Refused = 16,       ///< with Stopped: the browser didn't let it start
    Failed = 32,        ///< for good
    TellsPictures = 64, ///< the browser says when a new picture is there
    SeekRefused = 128,  ///< news: it can't go to the place asked for, and is where it was
    Seekable = 256      ///< it can go to another place, once it is opened
};

struct Numbers {
    double position = 0;
    double duration = 0;
    double width = 0;
    double height = 0;
    double loaded = 0; ///< up to where it is loaded, from `position` on
    double track = -1; ///< the sound that is heard; -1: the browser doesn't say
};

/// It had nothing to play for this long: buffering, as Player.
constexpr double bufferingAfter = 0.3;
/// Updates without a present() before it counts as hidden, as Player.
constexpr int unseenUpdates = 2;
/// How often a video that plays and is seen asks for a frame when no new picture does: its position on a slider.
constexpr double positionInterval = 1.0 / 15;
/// And its next picture, in a browser that doesn't tell of it.
constexpr double pictureInterval = 1.0 / 30;

class BrowserPlayback final : public Playback {
public:
    BrowserPlayback(const MediaSource& source, const Options& options);
    ~BrowserPlayback() override { imlui_web_video_close(m_video); }
    BrowserPlayback(const BrowserPlayback&) = delete;
    BrowserPlayback& operator=(const BrowserPlayback&) = delete;
    BrowserPlayback(BrowserPlayback&&) = delete;
    BrowserPlayback& operator=(BrowserPlayback&&) = delete;

    void setPlaying(bool playing) override;
    void setLoop(bool loop) override { imlui_web_video_loop(m_video, loop); }
    void setGain(float gain) override;
    void setRate(double rate) override { imlui_web_video_rate(m_video, audio::heldRate(rate)); }
    void setSoundTrack(std::optional<std::size_t> track) override;
    void seek(double seconds) override;
    [[nodiscard]] bool seekable() const override { return !m_opened || m_seekable; }
    void update(double now) override;
    Picture present(int maxTextureSize) override;
    [[nodiscard]] std::expected<ShownPicture, std::string> capture() const override;

    [[nodiscard]] Status status() const override;
    [[nodiscard]] const std::string& error() const override { return m_error; }
    [[nodiscard]] bool playing() const override { return m_playing; }
    [[nodiscard]] double position() const override { return m_position; }
    [[nodiscard]] std::size_t soundTrack() const override { return m_soundTrack; }
    [[nodiscard]] double loadedUntil() const override { return m_opened ? std::max(m_loaded, m_position) : 0.0; }
    [[nodiscard]] const MediaInfo& info() const override { return m_info; }
    [[nodiscard]] bool takeEnded() override { return std::exchange(m_endedNews, false); }
    [[nodiscard]] bool mustReopen() const override { return false; } // play() goes back as well as the browser can
    [[nodiscard]] bool takeStopped() override { return std::exchange(m_stoppedNews, false); }

private:
    void readState();
    void readTracks(double heard);
    void applyVolume();

    int m_video = 0;
    std::string m_name; ///< for messages
    MediaInfo m_info;
    std::string m_error;
    double m_position = 0;
    double m_loaded = 0;
    std::size_t m_soundTrack = 0;
    std::optional<std::size_t> m_wantedTrack; ///< before it is opened
    double m_starvedFor = 0; ///< seconds
    double m_lastUpdate = 0;
    float m_gain = 1;
    float m_volume = -1; ///< what the browser was told; -1: nothing yet
    int m_updatesUnseen = 0;
    bool m_opened = false;
    bool m_seekable = true;
    bool m_playing = false;
    bool m_starved = false;
    bool m_atEnd = false;
    bool m_hidden = false;
    bool m_tellsPictures = false;
    bool m_endedNews = false;
    bool m_stoppedNews = false;
    bool m_refusalTold = false;
};

BrowserPlayback::BrowserPlayback(const MediaSource& source, const Options& options)
    : m_name{source.name}, m_wantedTrack{options.soundTrack}, m_gain{options.gain} {
    const std::u8string path = source.path.generic_u8string();
    const std::string where =
        source.kind == MediaSource::Kind::File ? std::string{path.begin(), path.end()} : source.name;
    // The bytes are copied: `source` may go.
    m_video = imlui_web_video_open(static_cast<int>(source.kind), where.c_str(), source.bytes.data(),
                                   source.bytes.size());
    applyVolume();
    setLoop(options.loop);
    setRate(options.rate);
    if (options.start > 0) seek(options.start);
}

void BrowserPlayback::setPlaying(bool playing) {
    if (playing == m_playing || !m_error.empty()) return;
    m_playing = playing;
    m_atEnd = false;
    m_starvedFor = 0;
    applyVolume(); // before: whether it is silent decides whether it may start
    imlui_web_video_play(m_video, playing);
    if (playing) readState(); // from the end it is at the start now
    requestFrame();
}

void BrowserPlayback::setGain(float gain) {
    m_gain = gain;
    applyVolume();
}

/// The app's volume (`audio.volume`) counts, though the sound doesn't go through its mixer.
void BrowserPlayback::applyVolume() {
    const float volume = std::clamp(m_gain * audio::masterGain(), 0.0F, 1.0F); // a page can't amplify
    if (volume == m_volume) return;
    m_volume = volume;
    imlui_web_video_volume(m_video, static_cast<double>(volume));
}

void BrowserPlayback::seek(double seconds) {
    if (!m_error.empty()) return;
    double place = std::isfinite(seconds) ? std::max(0.0, seconds) : 0.0;
    if (m_info.duration > 0) place = std::min(place, m_info.duration);
    m_position = place;
    m_atEnd = false;
    imlui_web_video_seek(m_video, place);
}

void BrowserPlayback::setSoundTrack(std::optional<std::size_t> track) {
    if (!m_opened) {
        m_wantedTrack = track;
        return;
    }
    const std::size_t chosen = track.value_or(m_info.soundTrack);
    if (chosen == m_soundTrack || chosen >= m_info.soundTracks.size()) return;
    m_soundTrack = chosen;
    imlui_web_video_choose_track(m_video, static_cast<int>(chosen));
}

void BrowserPlayback::readTracks(double heard) {
    if (heard < 0) return;
    const std::unique_ptr<char, decltype(&std::free)> text{imlui_web_video_tracks(m_video), &std::free};
    std::istringstream lines{text.get()};
    for (SoundTrack track; std::getline(lines, track.language) && std::getline(lines, track.label);)
        m_info.soundTracks.push_back(track);
    m_info.soundTrack = m_soundTrack = static_cast<std::size_t>(heard);
}

void BrowserPlayback::readState() {
    Numbers numbers;
    const int state = imlui_web_video_state(m_video, &numbers.position);
    if ((state & Failed) != 0) {
        const std::unique_ptr<char, decltype(&std::free)> why{imlui_web_video_error(m_video), &std::free};
        m_error = std::format("can't play '{}': {}", m_name, why.get());
        m_playing = false;
        return;
    }
    if ((state & Ended) != 0) {
        m_playing = false;
        m_atEnd = true;
        m_endedNews = true;
    }
    if ((state & Stopped) != 0) {
        m_playing = false;
        m_stoppedNews = true;
        if ((state & Refused) != 0)
            log::warn("video: the browser doesn't let '{}' start by itself: play it from a click or a key, or `muted`",
                      m_name);
    }
    if ((state & SeekRefused) != 0 && !std::exchange(m_refusalTold, true))
        log::warn("video: '{}' can't go to another place (a live stream, or its server can't): it goes on where it is",
                  m_name);
    m_tellsPictures = (state & TellsPictures) != 0;
    m_starved = (state & Starved) != 0;
    m_seekable = (state & Seekable) != 0;
    if ((state & Opened) == 0) return;
    if (!std::exchange(m_opened, true)) {
        readTracks(numbers.track);
        setSoundTrack(m_wantedTrack);
    }
    m_info.hasAudio = true; // it doesn't say
    m_info.hasVideo = numbers.width > 0;
    m_info.width = static_cast<int>(numbers.width); // upright, as its pictures are
    m_info.height = static_cast<int>(numbers.height);
    m_info.duration = numbers.duration;
    m_loaded = numbers.loaded;
    m_position = m_atEnd                 ? m_info.duration
                 : m_info.duration > 0.0 ? std::min(numbers.position, m_info.duration)
                                         : numbers.position;
}

Playback::Status BrowserPlayback::status() const {
    if (!m_error.empty()) return Status::Error;
    if (!m_opened) return Status::Loading;
    return m_starvedFor > bufferingAfter && !m_hidden ? Status::Buffering : Status::Ready;
}

void BrowserPlayback::update(double now) {
    const double elapsed = std::max(0.0, now - std::exchange(m_lastUpdate, now));
    if (!m_error.empty()) return;
    if (!m_hidden && ++m_updatesUnseen > unseenUpdates) {
        m_hidden = true;
        imlui_web_video_seen(m_video, false);
    }
    applyVolume(); // the app's may have changed
    const bool wasStarved = m_starved && m_playing;
    readState();
    m_starvedFor = m_starved && m_playing ? m_starvedFor + (wasStarved ? elapsed : 0.0) : 0.0;
    if (m_starved && m_playing && !m_hidden && m_starvedFor <= bufferingAfter) requestFrameAfter(positionInterval);
}

Playback::Picture BrowserPlayback::present(int maxTextureSize) {
    m_updatesUnseen = 0;
    if (m_hidden) {
        m_hidden = false;
        imlui_web_video_seen(m_video, true);
    }
    if (!m_error.empty() || !m_opened) return {};
    if (m_playing) {
        if (!m_info.hasVideo)
            requestFrameAfter(positionInterval);
        else if (!m_tellsPictures)
            requestFrameAfter(pictureInterval);
    }
    const std::uint32_t texture = imlui_web_video_picture(m_video, maxTextureSize);
    if (texture == 0) return {};
    return {.texture = ImTextureRef{static_cast<ImTextureID>(texture)}, .rotation = Rotation::None, .shown = true};
}

/// From the texture, not from the browser's video, which may be a picture ahead of what is on screen. It is upright.
/// Where the pixels aren't square Chrome's texture has the stored size, not the one to show it at, and nothing tells:
/// what is read past its edges stays as it was, transparent, and a video's picture is opaque.
std::expected<ShownPicture, std::string> BrowserPlayback::capture() const {
    std::array<int, 2> size{};
    imlui_web_video_picture_size(m_video, size.data());
    const auto [width, height] = size;
    if (width <= 0 || height <= 0) return std::unexpected{std::string{noPictureYet}};
    ShownPicture shown{.width = width, .height = height, .shownWidth = width, .shownHeight = height};
    shown.pixels.resize(rgbaBytes(width, height));
    if (!imlui_web_video_picture_read(m_video, shown.pixels.data()))
        return std::unexpected{std::string{"the browser doesn't give the picture's pixels"}};
    const std::size_t row = rgbaBytes(width, 1);
    const auto isThere = [&](int x, int y) {
        return shown.pixels[static_cast<std::size_t>(y) * row + rgbaBytes(x, 1) + 3] != 0;
    };
    while (shown.width > 1 && !isThere(shown.width - 1, 0))
        --shown.width;
    while (shown.height > 1 && !isThere(0, shown.height - 1))
        --shown.height;
    const std::size_t stored = rgbaBytes(shown.width, 1);
    for (int y = 1; stored < row && y < shown.height; ++y)
        std::memmove(shown.pixels.data() + static_cast<std::size_t>(y) * stored,
                     shown.pixels.data() + static_cast<std::size_t>(y) * row, stored);
    shown.pixels.resize(rgbaBytes(shown.width, shown.height));
    return shown;
}

} // namespace

std::unique_ptr<Playback> openPlayback(MediaSource source, const Playback::Options& options) {
    return std::make_unique<BrowserPlayback>(source, options);
}

void shutdownPlaybacks() {}

} // namespace imlui::video

/// Called by web/video.lib.js: something is new about a video.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_video_changed() { imlui::requestFrame(); }
