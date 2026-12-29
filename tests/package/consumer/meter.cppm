// A library of the app's that listens to a camera (docs/extending.md, "Reading a camera's pictures in your own C++"): it
// adds up the gray of the first picture it is given.
export module consumer.meter;

import std;
import imlui;
import imlui.features.camera.frame_listener;

export namespace consumer {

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

} // namespace consumer
