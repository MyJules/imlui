// Module wrapper around miniaudio's decoders (external/CMakeLists.txt, "miniaudio"): WAV, FLAC and MP3 (the dr_libs
// miniaudio carries) and Ogg Vorbis (stb_vorbis, through miniaudio's own glue), decoding from memory. A Decoder reads
// a file's samples as interleaved floats, in the file's own channel count and rate or converted to the ones asked for
// (miniaudio's channel and rate converters), from the start or from a frame it seeks to. The format is told by the
// file's first bytes, not by its name.
module;

#include "miniaudio.h"

export module imlui.features.audio.decoders;

import std;

export namespace imlui::audio {

enum class Format { Wav, Vorbis, Mp3, Flac };

/// What `bytes` start like: a RIFF/WAVE, an Ogg, a FLAC, an MP3 (an ID3 tag, or an MPEG audio frame's sync word).
/// nullopt for anything else.
[[nodiscard]] std::optional<Format> detectFormat(std::span<const std::byte> bytes);
[[nodiscard]] std::string_view formatName(Format format);

/// What a decoder hands out: 0 for the file's own channel count or rate.
struct DecoderOutput {
    int channels = 0;
    int rate = 0;
};

/// A file's samples, read in order from a position.
class Decoder {
public:
    ~Decoder();
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    /// What read() gives: the output asked for, or the file's.
    [[nodiscard]] int channels() const { return m_channels; }
    [[nodiscard]] int rate() const { return m_rate; }
    /// The file's own.
    [[nodiscard]] int fileChannels() const { return m_fileChannels; }
    [[nodiscard]] int fileRate() const { return m_fileRate; }
    /// The number of frames read() gives in all, when the format tells it (all four do for a well-formed file).
    [[nodiscard]] std::optional<std::uint64_t> frames() const { return m_frames; }
    /// Reads up to `frames` frames into `out` (channels() floats each, interleaved); fewer at the end, 0 after it.
    std::size_t read(float* out, std::size_t frames);
    /// Goes to `frame` (in read()'s rate, clamped to the end). False when the decoder can't.
    bool seek(std::uint64_t frame);

private:
    friend std::expected<std::unique_ptr<Decoder>, std::string> openDecoder(std::shared_ptr<const std::vector<std::byte>>,
                                                                            DecoderOutput);
    Decoder() = default;
    std::shared_ptr<const std::vector<std::byte>> m_bytes; // the decoder reads them in place
    ma_decoder m_decoder{};
    bool m_open = false;
    int m_channels = 0;
    int m_rate = 0;
    int m_fileChannels = 0;
    int m_fileRate = 0;
    std::optional<std::uint64_t> m_frames;
};

/// A decoder for `bytes`, which it keeps alive; the message when the format is unknown or the file is damaged.
[[nodiscard]] std::expected<std::unique_ptr<Decoder>, std::string>
openDecoder(std::shared_ptr<const std::vector<std::byte>> bytes, DecoderOutput output = {});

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

/// The most channels a file may have: the mixer folds more to stereo, and a file claiming hundreds is damaged.
constexpr int maxChannels = 8;

bool usable(int channels, int rate) { return channels >= 1 && channels <= maxChannels && rate >= 1000 && rate <= 384000; }

ma_encoding_format encodingOf(Format format) {
    switch (format) {
    case Format::Wav: return ma_encoding_format_wav;
    case Format::Vorbis: return ma_encoding_format_vorbis;
    case Format::Mp3: return ma_encoding_format_mp3;
    case Format::Flac: return ma_encoding_format_flac;
    }
    return ma_encoding_format_unknown;
}

} // namespace

Decoder::~Decoder() {
    if (m_open) ma_decoder_uninit(&m_decoder);
}

std::size_t Decoder::read(float* out, std::size_t frames) {
    ma_uint64 got = 0;
    const ma_result r = ma_decoder_read_pcm_frames(&m_decoder, out, frames, &got);
    if (r != MA_SUCCESS && r != MA_AT_END) return 0;
    return static_cast<std::size_t>(got);
}

bool Decoder::seek(std::uint64_t frame) {
    if (m_frames) frame = std::min(frame, *m_frames);
    return ma_decoder_seek_to_pcm_frame(&m_decoder, frame) == MA_SUCCESS;
}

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

std::expected<std::unique_ptr<Decoder>, std::string> openDecoder(std::shared_ptr<const std::vector<std::byte>> bytes,
                                                                DecoderOutput output) {
    if (!bytes) return std::unexpected{std::string{"no data"}};
    const auto format = detectFormat(*bytes);
    if (!format) return std::unexpected{std::string{"not a WAV, Ogg Vorbis, MP3 or FLAC file"}};
    auto decoder = std::unique_ptr<Decoder>(new Decoder());
    Decoder& d = *decoder;
    d.m_bytes = std::move(bytes);
    ma_decoder_config config = ma_decoder_config_init(ma_format_f32, static_cast<ma_uint32>(output.channels),
                                                      static_cast<ma_uint32>(output.rate));
    config.encodingFormat = encodingOf(*format); // the one the first bytes tell: miniaudio tries no other
    d.m_open = ma_decoder_init_memory(d.m_bytes->data(), d.m_bytes->size(), &config, &d.m_decoder) == MA_SUCCESS;
    if (!d.m_open)
        return std::unexpected{std::format("not a readable {} file (damaged, or a variant the decoder doesn't read)",
                                           formatName(*format))};
    // The file's format is its decoding backend's; the decoder's own is what it converts to.
    ma_uint32 fileChannels = 0;
    ma_uint32 fileRate = 0;
    if (ma_data_source_get_data_format(d.m_decoder.pBackend, nullptr, &fileChannels, &fileRate, nullptr, 0) !=
        MA_SUCCESS)
        return std::unexpected{std::format("not a readable {} file (no format)", formatName(*format))};
    d.m_fileChannels = static_cast<int>(fileChannels);
    d.m_fileRate = static_cast<int>(fileRate);
    if (!usable(d.m_fileChannels, d.m_fileRate))
        return std::unexpected{std::format("{} file with {} channels at {} Hz: not supported", formatName(*format),
                                           d.m_fileChannels, d.m_fileRate)};
    d.m_channels = static_cast<int>(d.m_decoder.outputChannels);
    d.m_rate = static_cast<int>(d.m_decoder.outputSampleRate);
    // Asked once: for MP3 it decodes the whole file (it has no length field miniaudio trusts), then goes back.
    ma_uint64 length = 0;
    if (ma_decoder_get_length_in_pcm_frames(&d.m_decoder, &length) == MA_SUCCESS && length != 0) d.m_frames = length;
    return decoder;
}

} // namespace imlui::audio
