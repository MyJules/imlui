// An app's own C++ that looks at a camera's pictures (docs/extending.md): the camera feature's public modules, imported
// from imlui as it was added, a listener as a property for Lua, and one picture through it. No camera is
// opened. Exits with 0 when the picture came as it should. tests/package/run.cmake runs it.
import std;
import imlui;
import imlui.features.camera.frame_listener;
import imlui.features.camera.frame_receiver;
import imlui.features.video.frame;
import imlui.testing.made_up_cameras;

namespace {

class Meter final : public imlui::ScriptObject {
public:
    static void declare(imlui::TypeBuilder<Meter>& type) { type.property("listener", &Meter::listener); }
    [[nodiscard]] const imlui::camera::FrameListener& listener() const { return m_listener; }
    [[nodiscard]] std::uint64_t wait() { return m_seen.get_future().get(); }

private:
    std::promise<std::uint64_t> m_seen;
    imlui::camera::FrameListener m_listener{{.frame = [this](const imlui::camera::CameraFrame& frame) {
        m_seen.set_value(std::ranges::fold_left(frame.grey, std::uint64_t{0}, std::plus{}));
    }}};
};

} // namespace

int main() {
    imlui::testing::MadeUpCameras cameras;
    cameras.plug({.id = "desk"});
    if (cameras.isOn("desk")) return 2;

    Meter meter;
    imlui::TypeRegistry types;
    types.registerSingleton("meter", meter);
    const std::array<std::uint8_t, 16> pixels{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 200, 200, 200, 0};
    imlui::video::Frame picture{.width = 2, .height = 2, .layout = imlui::video::PixelLayout::Rgba};
    picture.planes[0] = {.data = pixels.data(), .stride = 8};
    const auto tap = meter.listener().receiver()->follow(&meter, false);
    if (!tap || !tap->frame(picture, 1)) return 1;
    const std::uint64_t seen = meter.wait();
    std::println("a listener saw {}", seen);
    return seen == 200 ? 0 : 1;
}
