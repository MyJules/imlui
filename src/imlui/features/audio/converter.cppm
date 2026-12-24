// Module wrapper around miniaudio's data converter: samples that come in pieces (a video's sound, from a platform's
// codec) into the mixer's format. The files the feature decodes itself are converted by their Decoder
// (imlui.features.audio.decoders).
module;

#include "miniaudio.h"

export module imlui.features.audio.converter;

import std;

import imlui.features.audio.mixer;

export namespace imlui::audio {

enum class SampleFormat { U8, S16, S24, S32, F32 };

/// Interleaved samples in, stereo floats at mixRate out, without a seam between the pieces. One thread at a time.
class StreamConverter {
public:
    ~StreamConverter();
    StreamConverter(const StreamConverter&) = delete;
    StreamConverter& operator=(const StreamConverter&) = delete;

    /// Appends what `samples` (whole frames; an incomplete last one is left out) make to `out`, and returns how many
    /// frames they were. At another rate a frame or two may come with the next piece.
    std::size_t convert(std::span<const std::byte> samples, std::vector<float>& out);
    /// What comes next doesn't go on from what came (a seek).
    void reset();

private:
    friend std::unique_ptr<StreamConverter> makeStreamConverter(SampleFormat, int, int);
    StreamConverter() = default;
    ma_data_converter m_converter{};
    std::size_t m_frameBytes = 0;
};

/// nullptr for a number of channels or a rate that can't be converted. More than two channels are folded to stereo, in
/// the usual order (front left, front right, center, LFE, back left, back right, ...).
[[nodiscard]] std::unique_ptr<StreamConverter> makeStreamConverter(SampleFormat format, int channels, int rate);

} // namespace imlui::audio

module :private;

namespace imlui::audio {

namespace {

constexpr int maxStreamChannels = 8;

ma_format miniaudioFormat(SampleFormat format) {
    switch (format) {
    case SampleFormat::U8: return ma_format_u8;
    case SampleFormat::S16: return ma_format_s16;
    case SampleFormat::S24: return ma_format_s24;
    case SampleFormat::S32: return ma_format_s32;
    case SampleFormat::F32: return ma_format_f32;
    }
    return ma_format_unknown;
}

} // namespace

StreamConverter::~StreamConverter() { ma_data_converter_uninit(&m_converter, nullptr); }

std::size_t StreamConverter::convert(std::span<const std::byte> samples, std::vector<float>& out) {
    constexpr auto channels = static_cast<std::size_t>(mixChannels);
    const std::size_t frames = samples.size() / m_frameBytes;
    ma_uint64 left = frames;
    const std::byte* from = samples.data();
    while (left > 0) {
        ma_uint64 made = 0;
        if (ma_data_converter_get_expected_output_frame_count(&m_converter, left, &made) != MA_SUCCESS) break;
        const std::size_t before = out.size();
        ++made; // the count is an estimate: room for it to be one short
        out.resize(before + static_cast<std::size_t>(made) * channels);
        ma_uint64 taken = left;
        const ma_result r =
            ma_data_converter_process_pcm_frames(&m_converter, from, &taken, out.data() + before, &made);
        if (r != MA_SUCCESS) made = 0;
        out.resize(before + static_cast<std::size_t>(made) * channels);
        if (r != MA_SUCCESS || (taken == 0 && made == 0)) break;
        from += static_cast<std::size_t>(taken) * m_frameBytes;
        left -= taken;
    }
    return frames;
}

void StreamConverter::reset() { ma_data_converter_reset(&m_converter); }

std::unique_ptr<StreamConverter> makeStreamConverter(SampleFormat format, int channels, int rate) {
    if (channels < 1 || channels > maxStreamChannels || rate < 1000 || rate > 384000) return nullptr;
    auto made = std::unique_ptr<StreamConverter>(new StreamConverter());
    const ma_format from = miniaudioFormat(format);
    const ma_data_converter_config config = ma_data_converter_config_init(
        from, ma_format_f32, static_cast<ma_uint32>(channels), static_cast<ma_uint32>(mixChannels),
        static_cast<ma_uint32>(rate), static_cast<ma_uint32>(mixRate));
    // Not opened, it is zeros, which its destructor's uninit takes.
    if (ma_data_converter_init(&config, nullptr, &made->m_converter) != MA_SUCCESS) return nullptr;
    made->m_frameBytes = ma_get_bytes_per_frame(from, static_cast<ma_uint32>(channels));
    return made;
}

} // namespace imlui::audio
