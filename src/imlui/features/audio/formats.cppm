// The audio formats a program decodes, which it chooses at build time: imlui_add_app's AUDIO_FORMATS (wav, ogg, mp3,
// flac; all four when it names none), cmake/ImluiFeatures.cmake. Each format's decoder is miniaudio's decoding backend
// (external/imlui_miniaudio.c hands out its table); the program's generated unit (imlui_app/<target>/
// imlui_audio_formats.cpp) defines linkedFormats() from the decoder functions below that it names, so the linker keeps
// only those formats' decoders. The others are reported when a file of theirs is played (decoders.cppm).
//
// No private module fragment: the program's generated unit is an implementation unit of this module.
module;

#include "miniaudio.h"

// The decoding backends of external/imlui_miniaudio.c, one function each, so a program that names none of them
// keeps none of that format's code.
extern "C" {
const ma_decoding_backend_vtable* imlui_miniaudio_wav(void);
const ma_decoding_backend_vtable* imlui_miniaudio_vorbis(void);
const ma_decoding_backend_vtable* imlui_miniaudio_mp3(void);
const ma_decoding_backend_vtable* imlui_miniaudio_flac(void);
}

export module imlui.features.audio.formats;

import std;

export namespace imlui::audio {

enum class Format { Wav, Vorbis, Mp3, Flac };

/// A format the program decodes: its miniaudio decoding backend.
struct FormatDecoder {
    Format format;
    const ma_decoding_backend_vtable* backend;
};

/// The four formats' decoders, for the program's generated linkedFormats().
[[nodiscard]] FormatDecoder wavDecoder();
[[nodiscard]] FormatDecoder vorbisDecoder();
[[nodiscard]] FormatDecoder mp3Decoder();
[[nodiscard]] FormatDecoder flacDecoder();

/// The formats this program decodes, in AUDIO_FORMATS' order. Defined by the unit its build generates, not by the
/// feature.
[[nodiscard]] std::span<const FormatDecoder> linkedFormats();

/// The format's name as people know it ("Ogg Vorbis"), and the name AUDIO_FORMATS takes for it ("ogg").
[[nodiscard]] std::string_view formatName(Format format);
[[nodiscard]] std::string_view formatOption(Format format);

} // namespace imlui::audio

namespace imlui::audio {

FormatDecoder wavDecoder() { return {Format::Wav, imlui_miniaudio_wav()}; }
FormatDecoder vorbisDecoder() { return {Format::Vorbis, imlui_miniaudio_vorbis()}; }
FormatDecoder mp3Decoder() { return {Format::Mp3, imlui_miniaudio_mp3()}; }
FormatDecoder flacDecoder() { return {Format::Flac, imlui_miniaudio_flac()}; }

std::string_view formatName(Format format) {
    switch (format) {
    case Format::Wav: return "WAV";
    case Format::Vorbis: return "Ogg Vorbis";
    case Format::Mp3: return "MP3";
    case Format::Flac: return "FLAC";
    }
    return "?";
}

std::string_view formatOption(Format format) {
    switch (format) {
    case Format::Wav: return "wav";
    case Format::Vorbis: return "ogg";
    case Format::Mp3: return "mp3";
    case Format::Flac: return "flac";
    }
    return "?";
}

} // namespace imlui::audio
