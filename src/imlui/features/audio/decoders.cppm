// Module wrapper around miniaudio's decoders (external/CMakeLists.txt, "miniaudio"): WAV, FLAC and MP3 (the dr_libs
// miniaudio carries) and Ogg Vorbis (stb_vorbis, through miniaudio's own glue), decoding from memory. A Decoder reads
// a file's samples as interleaved floats, in the file's own channel count and rate or converted to the ones asked for
// (miniaudio's data converter), from the start or from a frame it seeks to. The format is told by the file's first
// bytes, not by its name. It decodes with the format's backend from linkedFormats() (imlui.features.audio.formats),
// what ma_decoder does with all four: a format the program doesn't link is an error that names AUDIO_FORMATS.
module;

#include "miniaudio.h"

// miniaudio's, declared in its implementation section only (external/imlui_miniaudio.c compiles it): the frame count
// a resampler from `sampleRateIn` to `sampleRateOut` makes of `frameCountIn`, which ma_decoder uses for seeks and
// lengths.
extern "C" ma_uint64 ma_calculate_frame_count_after_resampling(ma_uint32 sampleRateOut, ma_uint32 sampleRateIn,
                                                               ma_uint64 frameCountIn);

export module imlui.features.audio.decoders;

import std;
export import imlui.features.audio.formats;

export namespace imlui::audio {

/// What a file that is none of the four formats is told.
inline constexpr std::string_view notASound = "not a WAV, Ogg Vorbis, MP3 or FLAC file";

/// What `bytes` start like: a RIFF/WAVE, an Ogg, a FLAC, an MP3 (an ID3 tag, or an MPEG audio frame's sync word).
/// nullopt for anything else. Its first 64 bytes are enough.
[[nodiscard]] std::optional<Format> detectFormat(std::span<const std::byte> bytes);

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
    std::shared_ptr<const std::vector<std::byte>> m_bytes; // the backend reads them in place
    const ma_decoding_backend_vtable* m_vtable = nullptr;
    ma_data_source* m_backend = nullptr;
    ma_data_converter m_converter{};
    bool m_converterOpen = false;
    ma_format m_fileFormat = ma_format_unknown;
    /// The backend's frames read and not converted yet (in its format), when the converter isn't a pass-through.
    std::vector<std::byte> m_cache;
    std::size_t m_cacheFrames = 0;
    std::size_t m_cacheUsed = 0;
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

/// An Ogg whose first stream is Opus: the packet its first page holds says so.
bool isOggOpus(std::span<const std::byte> bytes) {
    constexpr std::size_t afterOneSegmentPageHeader = 28;
    return startsWith(bytes, "OggS") && startsWith(bytes, "OpusHead", afterOneSegmentPageHeader);
}

/// The most channels a file may have: the mixer folds more to stereo, and a file claiming hundreds is damaged.
constexpr int maxChannels = 8;

/// The backend's frames read at a time when converting (ma_decoder reads about as many).
constexpr std::size_t cacheFrameCount = 1024;

/// The seek table an MP3 decoder builds at open (other formats ignore it). Without one, every seek decodes from the
/// cursor (from the start for a backward one), on the audio thread: dragging a seek bar over a long streamed MP3 made
/// dropouts. With it a seek starts from the nearest point, a 512th of the file before (under half a second of a
/// four-minute song). Building it reads the frame headers twice more at open, as the length (below) does once already,
/// without decoding the audio; the table is 24 bytes a point.
constexpr ma_uint32 mp3SeekPoints = 512;

bool usable(int channels, int rate) { return channels >= 1 && channels <= maxChannels && rate >= 1000 && rate <= 384000; }

const FormatDecoder* linkedDecoder(Format format) {
    for (const FormatDecoder& d : linkedFormats())
        if (d.format == format) return &d;
    return nullptr;
}

/// The other rate's frame count for `frames` (ma_decoder's rule), or `frames` at the same rate.
std::uint64_t resampled(std::uint64_t frames, int toRate, int fromRate) {
    if (toRate == fromRate) return frames;
    return ma_calculate_frame_count_after_resampling(static_cast<ma_uint32>(toRate), static_cast<ma_uint32>(fromRate),
                                                     frames);
}

} // namespace

Decoder::~Decoder() {
    if (m_converterOpen) ma_data_converter_uninit(&m_converter, nullptr);
    if (m_backend) m_vtable->onUninit(nullptr, m_backend, nullptr);
}

std::size_t Decoder::read(float* out, std::size_t frames) {
    if (frames == 0) return 0;
    if (m_converter.isPassthrough) {
        ma_uint64 got = 0;
        const ma_result r = ma_data_source_read_pcm_frames(m_backend, out, frames, &got);
        if (r != MA_SUCCESS && r != MA_AT_END) return 0;
        return static_cast<std::size_t>(got);
    }
    // ma_decoder's way with an input cache: convert what the cache holds, refill it when it's empty, until the
    // backend has no more.
    const std::size_t frameBytes = ma_get_bytes_per_frame(m_fileFormat, static_cast<ma_uint32>(m_fileChannels));
    const auto channels = static_cast<std::size_t>(m_channels);
    std::size_t done = 0;
    while (done < frames) {
        if (m_cacheUsed < m_cacheFrames) {
            ma_uint64 in = m_cacheFrames - m_cacheUsed;
            ma_uint64 made = frames - done;
            if (ma_data_converter_process_pcm_frames(&m_converter, m_cache.data() + m_cacheUsed * frameBytes, &in,
                                                     out + done * channels, &made) != MA_SUCCESS)
                break;
            m_cacheUsed += static_cast<std::size_t>(in);
            done += static_cast<std::size_t>(made);
            if (in == 0 && made == 0) break;
            continue;
        }
        ma_uint64 got = 0;
        const ma_result r = ma_data_source_read_pcm_frames(m_backend, m_cache.data(), cacheFrameCount, &got);
        m_cacheUsed = 0;
        m_cacheFrames = static_cast<std::size_t>(got);
        if ((r != MA_SUCCESS && r != MA_AT_END) || got == 0) break;
    }
    return done;
}

bool Decoder::seek(std::uint64_t frame) {
    if (m_frames) frame = std::min(frame, *m_frames);
    if (ma_data_source_seek_to_pcm_frame(m_backend, resampled(frame, m_fileRate, m_rate)) != MA_SUCCESS) return false;
    // What the cache and the resampler held came from before.
    m_cacheUsed = m_cacheFrames = 0;
    ma_data_converter_reset(&m_converter);
    return true;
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

std::expected<std::unique_ptr<Decoder>, std::string> openDecoder(std::shared_ptr<const std::vector<std::byte>> bytes,
                                                                DecoderOutput output) {
    if (!bytes) return std::unexpected{std::string{"no data"}};
    const auto format = detectFormat(*bytes);
    if (!format) return std::unexpected{std::string{notASound}};
    if (isOggOpus(*bytes)) return std::unexpected{std::string{"an Ogg Opus file: imlui has no decoder for Opus"}};
    const FormatDecoder* linked = linkedDecoder(*format);
    if (!linked)
        return std::unexpected{std::format("{} isn't linked in this program: add {} to its AUDIO_FORMATS "
                                           "(imlui_add_app(<target> ... AUDIO_FORMATS ...))",
                                           formatName(*format), formatOption(*format))};
    auto decoder = std::unique_ptr<Decoder>(new Decoder());
    Decoder& d = *decoder;
    d.m_bytes = std::move(bytes);
    d.m_vtable = linked->backend;
    const ma_decoding_backend_config backendConfig = ma_decoding_backend_config_init(ma_format_f32, mp3SeekPoints);
    if (d.m_vtable->onInitMemory(nullptr, d.m_bytes->data(), d.m_bytes->size(), &backendConfig, nullptr,
                                 &d.m_backend) != MA_SUCCESS) {
        d.m_backend = nullptr;
        return std::unexpected{std::format("not a readable {} file (damaged, or a variant the decoder doesn't read)",
                                           formatName(*format))};
    }
    ma_format fileFormat = ma_format_unknown;
    ma_uint32 fileChannels = 0;
    ma_uint32 fileRate = 0;
    std::array<ma_channel, MA_MAX_CHANNELS> channelMap{};
    if (ma_data_source_get_data_format(d.m_backend, &fileFormat, &fileChannels, &fileRate, channelMap.data(),
                                       channelMap.size()) != MA_SUCCESS)
        return std::unexpected{std::format("not a readable {} file (no format)", formatName(*format))};
    d.m_fileFormat = fileFormat;
    d.m_fileChannels = static_cast<int>(fileChannels);
    d.m_fileRate = static_cast<int>(fileRate);
    if (!usable(d.m_fileChannels, d.m_fileRate))
        return std::unexpected{std::format("{} file with {} channels at {} Hz: not supported", formatName(*format),
                                           d.m_fileChannels, d.m_fileRate)};
    d.m_channels = output.channels > 0 ? output.channels : d.m_fileChannels;
    d.m_rate = output.rate > 0 ? output.rate : d.m_fileRate;
    // The converter as ma_decoder sets it up: its default resampling, channel mixing and dither.
    const ma_decoder_config defaults = ma_decoder_config_init(ma_format_f32, static_cast<ma_uint32>(d.m_channels),
                                                              static_cast<ma_uint32>(d.m_rate));
    ma_data_converter_config config =
        ma_data_converter_config_init(fileFormat, ma_format_f32, fileChannels, static_cast<ma_uint32>(d.m_channels),
                                      fileRate, static_cast<ma_uint32>(d.m_rate));
    config.pChannelMapIn = channelMap.data();
    config.channelMixMode = defaults.channelMixMode;
    config.ditherMode = defaults.ditherMode;
    config.allowDynamicSampleRate = MA_FALSE;
    config.resampling = defaults.resampling;
    if (ma_data_converter_init(&config, nullptr, &d.m_converter) != MA_SUCCESS)
        return std::unexpected{std::format("{} file: can't convert {} channels at {} Hz", formatName(*format),
                                           d.m_fileChannels, d.m_fileRate)};
    d.m_converterOpen = true;
    if (!d.m_converter.isPassthrough) d.m_cache.resize(cacheFrameCount * ma_get_bytes_per_frame(fileFormat, fileChannels));
    // Asked once: for MP3 it decodes the whole file (it has no length field miniaudio trusts), then goes back.
    ma_uint64 length = 0;
    if (ma_data_source_get_length_in_pcm_frames(d.m_backend, &length) == MA_SUCCESS && length != 0)
        d.m_frames = resampled(length, d.m_rate, d.m_fileRate);
    return decoder;
}

} // namespace imlui::audio
