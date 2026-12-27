// The video feature's own Decoder, for sound alone: a file of the formats the audio feature decodes (WAV, Ogg Vorbis,
// MP3, FLAC: imlui.features.audio.decoders), on every platform. It stands behind the platform's (withOwnSound()), whose
// codecs may lack one: Media Foundation doesn't open an Ogg.
//
// The platform's comes first, not the one whose format the first bytes tell: it reads a file as it plays, where this one
// has it in memory whole, and an Ogg may hold a video, which only the platform's plays. A file it refuses costs its
// refusal, and 64 bytes read to see that it is no sound.
export module imlui.features.video.sound_decoder;

import std;

import imlui.features.audio.decoders;
import imlui.features.audio.files;
import imlui.features.audio.mixer;
import imlui.features.video.decoder;

export namespace imlui::video {

/// A decoder that opens a source with `platform` (or the message why there is none), and with the audio feature's
/// decoders what that can't open. The message when neither can is the platform's; for a sound, the other's too.
[[nodiscard]] std::unique_ptr<Decoder> withOwnSound(std::expected<std::unique_ptr<Decoder>, std::string> platform);

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

/// A file or a resource with nothing but sound in it.
class SoundDecoder final : public Decoder {
public:
    /// An empty message: it isn't a sound's file, or can't be read.
    std::expected<MediaInfo, std::string> open(const MediaSource& source) override;
    std::expected<MediaItem, std::string> next() override;
    bool seek(double seconds) override;
    bool chooseSound(std::size_t track) override { return track == 0; }
    double loadedUntil() override { return std::numeric_limits<double>::infinity(); }
    void dropPictures() override {}
    void cancel() override { m_cancelled = true; }

    [[nodiscard]] bool cancelled() const { return m_cancelled; }

private:
    /// Samples in a chunk, for each channel: 43 ms.
    static constexpr std::size_t chunkFrames = 2048;

    std::unique_ptr<audio::Decoder> m_decoder;
    std::uint64_t m_frame = 0; ///< the next one's number
    std::atomic<bool> m_cancelled = false;
};

std::expected<MediaInfo, std::string> SoundDecoder::open(const MediaSource& source) {
    std::vector<std::byte> bytes;
    if (source.kind == MediaSource::Kind::File) {
        auto read = audio::readSoundFile(source.path, &m_cancelled);
        if (!read) return std::unexpected{std::string{}};
        bytes = std::move(*read);
    } else {
        if (!audio::detectFormat(source.bytes)) return std::unexpected{std::string{}}; // a URL has none
        bytes.assign(source.bytes.begin(), source.bytes.end());
    }
    auto opened = audio::openDecoder(std::make_shared<const std::vector<std::byte>>(std::move(bytes)),
                                     {.channels = audio::mixChannels, .rate = audio::mixRate});
    if (!opened) return std::unexpected{std::move(opened.error())};
    m_decoder = std::move(*opened);
    return MediaInfo{.duration = static_cast<double>(m_decoder->frames().value_or(0)) / audio::mixRate,
                     .hasAudio = true,
                     .soundTracks = std::vector<SoundTrack>(1)};
}

std::expected<MediaItem, std::string> SoundDecoder::next() {
    if (m_cancelled) return std::unexpected{std::string{"cancelled"}};
    constexpr auto channels = static_cast<std::size_t>(audio::mixChannels);
    SoundChunk chunk{.time = static_cast<double>(m_frame) / audio::mixRate};
    chunk.samples.resize(chunkFrames * channels);
    const std::size_t got = m_decoder->read(chunk.samples.data(), chunkFrames);
    if (got == 0) return MediaEnd{};
    chunk.samples.resize(got * channels);
    m_frame += got;
    return chunk;
}

bool SoundDecoder::seek(double seconds) {
    if (m_cancelled) return false;
    auto frame = static_cast<std::uint64_t>(std::max(0.0, seconds) * audio::mixRate);
    if (const auto frames = m_decoder->frames()) frame = std::min(frame, *frames);
    if (!m_decoder->seek(frame)) return false;
    m_frame = frame;
    return true;
}

class WithOwnSound final : public Decoder {
public:
    explicit WithOwnSound(std::expected<std::unique_ptr<Decoder>, std::string> platform)
        : m_platform{std::move(platform)} {}

    std::expected<MediaInfo, std::string> open(const MediaSource& source) override {
        if (m_platform) m_opened = m_platform->get();
        auto opened = m_platform ? m_opened->open(source)
                                 : std::expected<MediaInfo, std::string>{std::unexpect, m_platform.error()};
        if (opened || m_sound.cancelled()) return opened;
        auto sound = m_sound.open(source);
        if (sound) {
            m_opened = &m_sound;
            return sound;
        }
        if (sound.error().empty()) return opened;
        return std::unexpected{opened.error() + "; " + sound.error()};
    }
    std::expected<MediaItem, std::string> next() override { return m_opened->next(); }
    void setPace(Pace* pace) override {
        if (m_platform) (*m_platform)->setPace(pace);
    }
    bool seek(double seconds) override { return m_opened->seek(seconds); }
    bool seekable() const override { return !m_opened || m_opened->seekable(); }
    bool chooseSound(std::size_t track) override { return m_opened->chooseSound(track); }
    double loadedUntil() override { return m_opened->loadedUntil(); }
    void dropPictures() override { m_opened->dropPictures(); }
    Decoding decoding() const override { return m_opened ? m_opened->decoding() : Decoding::Unknown; }
    /// Both, whichever open() is at.
    void cancel() override {
        m_sound.cancel();
        if (m_platform) (*m_platform)->cancel();
    }

private:
    std::expected<std::unique_ptr<Decoder>, std::string> m_platform; ///< kept when it refused: cancel() may be in it
    SoundDecoder m_sound;
    Decoder* m_opened = nullptr; ///< the one that did
};

} // namespace

std::unique_ptr<Decoder> withOwnSound(std::expected<std::unique_ptr<Decoder>, std::string> platform) {
    return std::make_unique<WithOwnSound>(std::move(platform));
}

} // namespace imlui::video
