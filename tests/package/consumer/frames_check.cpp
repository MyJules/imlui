// An app's own C++ that looks at a camera's pictures (docs/extending.md): the camera feature's public modules, imported
// from imlui as it was added, by a library of the app's (meter.cppm) and by the program, a listener as a property for
// Lua, and one picture through it. No camera is opened; one is made up, as the app's tests do, with recordings that
// would fail. Exits with 0 when the picture came as it should. tests/package/run.cmake runs it.
import std;
import consumer.meter;
import imlui;
import imlui.features.camera.frame_receiver;
import imlui.features.video.frame;
import imlui.testing.made_up_cameras;
import imlui.testing.recording_trouble;

int main(int argc, char** argv) {
    // imlui's own files come with the library (its CMake target links imlui::imlui besides the feature).
    if (!imlui::defaultConfig(argc, argv).resources.exists("imlui:/imlui.lua")) return 3;

    imlui::testing::MadeUpCameras cameras;
    const imlui::testing::Facing facing = imlui::testing::Facing::Front;
    cameras.plug({.id = "desk", .facing = facing});
    const std::optional<imlui::testing::PicturePoint> focus = cameras.controls("desk").focus;
    if (cameras.isOn("desk") || focus) return 2;
    imlui::testing::RecordingTrouble trouble;
    trouble.setEncoderBroken(true);
    trouble.setDiskFull(true);

    consumer::Meter meter;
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
