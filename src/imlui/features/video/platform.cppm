// The platform's own decoder: its codecs, not ones imlui brings (they are licensed with the OS). One unit per platform,
// chosen by this folder's CMakeLists.txt.
export module imlui.features.video.platform;

import std;

import imlui.features.video.decoder;

export namespace imlui::video {

/// How a decoder is to work.
struct DecoderOptions {
    /// Whether the GPU decodes where it can, software where it can't; else software alone. Android's may lack one for a
    /// video: the device's decoder plays it then, and decoding() says what that is.
    bool gpu = true;
    /// Tests, on Windows: the ID3D11Device to decode with, a reference of the decoder's own; nullptr: there is none.
    std::function<void*()> gpuDevice{};
    /// Tests, on Windows and Android: called on the decode thread before each step of an open or of a change of
    /// decoder, on Windows also of a read, on Android of a seek and of another sound, which isn't taken after a
    /// cancel().
    std::function<void()> step{};
};

/// A decoder of the platform's, not opened. The message when it has none: a platform this feature has no backend for
/// yet, or a system without its media components (Windows N).
[[nodiscard]] std::expected<std::unique_ptr<Decoder>, std::string> platformDecoder(DecoderOptions options = {});

} // namespace imlui::video
