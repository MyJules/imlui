// The platforms without a camera backend yet (docs/roadmap.md, "Video and camera"): the feature is there, there are no
// cameras, and a Camera says why.
module imlui.features.camera.backends.gui.platform;

import std;

import imlui.features.camera.backend;

namespace imlui::camera::backends::gui {

namespace {

class NoCameras final : public Backend {
public:
    std::string unsupported() const override { return "the camera isn't supported on this platform yet"; }
    void watch(std::function<void(std::vector<Device>)> /*found*/) override {}
    std::unique_ptr<Stream> open(const Device& /*device*/, const Wish& /*wish*/) override { return nullptr; }
    void shutdown() override {}
};

} // namespace

std::unique_ptr<Backend> platformBackend() { return std::make_unique<NoCameras>(); }

} // namespace imlui::camera::backends::gui
