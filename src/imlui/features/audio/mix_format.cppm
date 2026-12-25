// The mixer's format (imlui.features.audio.mixer): what every source of sound delivers and the device gets (miniaudio
// converts to the device's own).
export module imlui.features.audio.mix_format;

export namespace imlui::audio {

inline constexpr int mixRate = 48000;
inline constexpr int mixChannels = 2; ///< floats, interleaved

} // namespace imlui::audio
