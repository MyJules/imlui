// The platforms without an encoder yet (docs/roadmap.md, "Video and camera"): a recording says so.
module imlui.features.camera.platform_encoder;

import std;

namespace imlui::camera {

std::expected<std::unique_ptr<Encoder>, std::string> platformEncoder(PlatformEncoderOptions /*options*/) {
    return std::unexpected{std::string{"recording isn't supported on this platform yet"}};
}

} // namespace imlui::camera
