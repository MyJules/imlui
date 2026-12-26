// The platforms without a backend yet (docs/roadmap.md, "Video and camera"): the feature is there, its videos say why
// they don't play.
module imlui.features.video.platform;

import std;

namespace imlui::video {

std::expected<std::unique_ptr<Decoder>, std::string> platformDecoder(DecoderOptions /*options*/) {
    return std::unexpected{std::string{"video isn't supported on this platform yet"}};
}

} // namespace imlui::video
