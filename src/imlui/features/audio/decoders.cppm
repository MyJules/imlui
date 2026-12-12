// Module wrapper around the audio decoders (external/CMakeLists.txt, "audio decoders"): stb_vorbis (Ogg Vorbis) and
// dr_libs' dr_wav, dr_mp3 and dr_flac, decoding from memory. A Decoder reads a file's samples as interleaved floats
// in the file's own channel count and rate, from the start or from a frame it seeks to; the mixer's format comes later
// (imlui.features.audio.service converts). The format is told by the file's first bytes, not by its name.
module;

#include "dr_flac.h"
#include "dr_mp3.h"
#include "dr_wav.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

export module imlui.features.audio.decoders;

import std;

export namespace imlui::audio {

enum class Format { Wav, Vorbis, Mp3, Flac };

/// What `bytes` start like: a RIFF/WAVE, an Ogg, a FLAC, an MP3 (an ID3 tag, or an MPEG audio frame's sync word).
/// nullopt for anything else.
[[nodiscard]] std::optional<Format> detectFormat(std::span<const std::byte> bytes);
[[nodiscard]] std::string_view formatName(Format format);

/// A file's samples, read in order from a position.
class Decoder {
public:
    virtual ~Decoder() = default;
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    [[nodiscard]] int channels() const { return m_channels; }
    [[nodiscard]] int rate() const { return m_rate; }
    /// The number of frames in the file, when the format tells it (all four do for a well-formed file).
    [[nodiscard]] std::optional<std::uint64_t> frames() const { return m_frames; }
    /// Reads up to `frames` frames into `out` (channels() floats each, interleaved); fewer at the end, 0 after it.
    virtual std::size_t read(float* out, std::size_t frames) = 0;
    /// Goes to `frame` (clamped to the end). False when the decoder can't.
    virtual bool seek(std::uint64_t frame) = 0;

protected:
    Decoder() = default;
    int m_channels = 0;
    int m_rate = 0;
    std::optional<std::uint64_t> m_frames;
};

/// A decoder for `bytes`, which it keeps alive; the message when the format is unknown or the file is damaged.
[[nodiscard]] std::expected<std::unique_ptr<Decoder>, std::string>
openDecoder(std::shared_ptr<const std::vector<std::byte>> bytes);

} // namespace imlui::audio

module :private;

namespace imlui::audio {

namespace {

bool startsWith(std::span<const std::byte> bytes, std::string_view magic, std::size_t at = 0) {
    if (bytes.size() < at + magic.size()) return false;
    for (std::size_t i = 0; i < magic.size(); ++i)
        if (bytes[at + i] != static_cast<std::byte>(magic[i])) return false;
    return true;
}

/// The most channels a decoder hands on: the mixer folds more to stereo, and a file claiming hundreds is damaged.
constexpr int maxChannels = 8;

bool usable(int channels, int rate) { return channels >= 1 && channels <= maxChannels && rate >= 1000 && rate <= 384000; }

class WavDecoder final : public Decoder {
public:
    explicit WavDecoder(std::shared_ptr<const std::vector<std::byte>> bytes) : m_bytes{std::move(bytes)} {}
    ~WavDecoder() override {
        if (m_open) drwav_uninit(&m_wav);
    }
    bool open() {
        m_open = drwav_init_memory(&m_wav, m_bytes->data(), m_bytes->size(), nullptr) != 0;
        if (!m_open) return false;
        m_channels = static_cast<int>(m_wav.channels);
        m_rate = static_cast<int>(m_wav.sampleRate);
        m_frames = m_wav.totalPCMFrameCount;
        return true;
    }
    std::size_t read(float* out, std::size_t frames) override {
        return static_cast<std::size_t>(drwav_read_pcm_frames_f32(&m_wav, frames, out));
    }
    bool seek(std::uint64_t frame) override {
        return drwav_seek_to_pcm_frame(&m_wav, std::min<std::uint64_t>(frame, m_wav.totalPCMFrameCount)) != 0;
    }

private:
    std::shared_ptr<const std::vector<std::byte>> m_bytes;
    drwav m_wav{};
    bool m_open = false;
};

class Mp3Decoder final : public Decoder {
public:
    explicit Mp3Decoder(std::shared_ptr<const std::vector<std::byte>> bytes) : m_bytes{std::move(bytes)} {}
    ~Mp3Decoder() override {
        if (m_open) drmp3_uninit(&m_mp3);
    }
    bool open() {
        m_open = drmp3_init_memory(&m_mp3, m_bytes->data(), m_bytes->size(), nullptr) != 0;
        if (!m_open) return false;
        m_channels = static_cast<int>(m_mp3.channels);
        m_rate = static_cast<int>(m_mp3.sampleRate);
        // Counting decodes the whole file once (MP3 has no length field dr_mp3 trusts); it seeks back to the start.
        m_frames = drmp3_get_pcm_frame_count(&m_mp3);
        return true;
    }
    std::size_t read(float* out, std::size_t frames) override {
        return static_cast<std::size_t>(drmp3_read_pcm_frames_f32(&m_mp3, frames, out));
    }
    bool seek(std::uint64_t frame) override { return drmp3_seek_to_pcm_frame(&m_mp3, frame) != 0; }

private:
    std::shared_ptr<const std::vector<std::byte>> m_bytes;
    drmp3 m_mp3{};
    bool m_open = false;
};

class FlacDecoder final : public Decoder {
public:
    explicit FlacDecoder(std::shared_ptr<const std::vector<std::byte>> bytes) : m_bytes{std::move(bytes)} {}
    ~FlacDecoder() override {
        if (m_flac) drflac_close(m_flac);
    }
    bool open() {
        m_flac = drflac_open_memory(m_bytes->data(), m_bytes->size(), nullptr);
        if (!m_flac) return false;
        m_channels = static_cast<int>(m_flac->channels);
        m_rate = static_cast<int>(m_flac->sampleRate);
        if (m_flac->totalPCMFrameCount != 0) m_frames = m_flac->totalPCMFrameCount;
        return true;
    }
    std::size_t read(float* out, std::size_t frames) override {
        return static_cast<std::size_t>(drflac_read_pcm_frames_f32(m_flac, frames, out));
    }
    bool seek(std::uint64_t frame) override { return drflac_seek_to_pcm_frame(m_flac, frame) != 0; }

private:
    std::shared_ptr<const std::vector<std::byte>> m_bytes;
    drflac* m_flac = nullptr;
};

class VorbisDecoder final : public Decoder {
public:
    explicit VorbisDecoder(std::shared_ptr<const std::vector<std::byte>> bytes) : m_bytes{std::move(bytes)} {}
    ~VorbisDecoder() override {
        if (m_vorbis) stb_vorbis_close(m_vorbis);
    }
    bool open() {
        if (m_bytes->size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return false;
        int error = 0;
        m_vorbis = stb_vorbis_open_memory(reinterpret_cast<const unsigned char*>(m_bytes->data()),
                                          static_cast<int>(m_bytes->size()), &error, nullptr);
        if (!m_vorbis) return false;
        const stb_vorbis_info info = stb_vorbis_get_info(m_vorbis);
        m_channels = info.channels;
        m_rate = static_cast<int>(info.sample_rate);
        if (const auto n = stb_vorbis_stream_length_in_samples(m_vorbis); n != 0) m_frames = n;
        return true;
    }
    std::size_t read(float* out, std::size_t frames) override {
        const auto floats = std::min<std::size_t>(frames * static_cast<std::size_t>(m_channels),
                                                  static_cast<std::size_t>(std::numeric_limits<int>::max()));
        return static_cast<std::size_t>(
            stb_vorbis_get_samples_float_interleaved(m_vorbis, m_channels, out, static_cast<int>(floats)));
    }
    bool seek(std::uint64_t frame) override {
        if (m_frames) frame = std::min(frame, *m_frames);
        if (frame > std::numeric_limits<unsigned int>::max()) return false;
        return stb_vorbis_seek(m_vorbis, static_cast<unsigned int>(frame)) != 0;
    }

private:
    std::shared_ptr<const std::vector<std::byte>> m_bytes;
    stb_vorbis* m_vorbis = nullptr;
};

template <class D>
std::expected<std::unique_ptr<Decoder>, std::string> openAs(Format format,
                                                           std::shared_ptr<const std::vector<std::byte>> bytes) {
    auto decoder = std::make_unique<D>(std::move(bytes));
    if (!decoder->open())
        return std::unexpected{std::format("not a readable {} file (damaged, or a variant the decoder doesn't read)",
                                           formatName(format))};
    if (!usable(decoder->channels(), decoder->rate()))
        return std::unexpected{std::format("{} file with {} channels at {} Hz: not supported", formatName(format),
                                           decoder->channels(), decoder->rate())};
    return std::unique_ptr<Decoder>{std::move(decoder)};
}

} // namespace

std::optional<Format> detectFormat(std::span<const std::byte> bytes) {
    if (startsWith(bytes, "RIFF") && startsWith(bytes, "WAVE", 8)) return Format::Wav;
    if (startsWith(bytes, "RF64") && startsWith(bytes, "WAVE", 8)) return Format::Wav;
    if (startsWith(bytes, "OggS")) return Format::Vorbis;
    if (startsWith(bytes, "fLaC")) return Format::Flac;
    if (startsWith(bytes, "ID3")) return Format::Mp3;
    // An MPEG audio frame: 11 set sync bits, then a layer that isn't "reserved" (00).
    if (bytes.size() >= 2 && bytes[0] == std::byte{0xFF} && (bytes[1] & std::byte{0xE0}) == std::byte{0xE0} &&
        (bytes[1] & std::byte{0x06}) != std::byte{0})
        return Format::Mp3;
    return std::nullopt;
}

std::string_view formatName(Format format) {
    switch (format) {
    case Format::Wav: return "WAV";
    case Format::Vorbis: return "Ogg Vorbis";
    case Format::Mp3: return "MP3";
    case Format::Flac: return "FLAC";
    }
    return "?";
}

std::expected<std::unique_ptr<Decoder>, std::string> openDecoder(std::shared_ptr<const std::vector<std::byte>> bytes) {
    if (!bytes) return std::unexpected{std::string{"no data"}};
    const auto format = detectFormat(*bytes);
    if (!format) return std::unexpected{std::string{"not a WAV, Ogg Vorbis, MP3 or FLAC file"}};
    switch (*format) {
    case Format::Wav: return openAs<WavDecoder>(*format, std::move(bytes));
    case Format::Mp3: return openAs<Mp3Decoder>(*format, std::move(bytes));
    case Format::Flac: return openAs<FlacDecoder>(*format, std::move(bytes));
    case Format::Vorbis: return openAs<VorbisDecoder>(*format, std::move(bytes));
    }
    return std::unexpected{std::string{"unknown format"}};
}

} // namespace imlui::audio
