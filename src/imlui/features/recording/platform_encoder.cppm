// The platform's own encoder: its codecs, as its decoder (imlui.features.video.platform). One unit per platform, chosen
// by the feature's CMakeLists.txt. A test sets one of its own.
export module imlui.features.recording.platform_encoder;

import std;

import imlui.features.recording.encoder;

export namespace imlui::recording {

struct PlatformEncoderOptions {
    /// Whether the GPU encodes where it can, software where it can't; else software alone.
    bool gpu = true;
};

/// An encoder of the platform's, not opened. The message when it has none: a platform without a backend yet, or a
/// system without its media components (Windows N).
[[nodiscard]] std::expected<std::unique_ptr<Encoder>, std::string> platformEncoder(PlatformEncoderOptions options = {});

} // namespace imlui::recording
