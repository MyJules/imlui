// The platform's own decoder: its codecs, not ones imlui brings (they are licensed with the OS). One unit per platform,
// chosen by this folder's CMakeLists.txt.
export module imlui.features.video.platform;

import std;

import imlui.features.video.decoder;

export namespace imlui::video {

/// A decoder of the platform's, not opened. The message when it has none: a platform this feature has no backend for
/// yet, or a system without its media components (Windows N).
[[nodiscard]] std::expected<std::unique_ptr<Decoder>, std::string> platformDecoder();

} // namespace imlui::video
