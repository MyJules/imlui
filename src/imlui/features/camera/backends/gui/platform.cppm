// The system's own cameras. One unit per kind of platform, chosen by the feature's CMakeLists.txt.
export module imlui.features.camera.backends.gui.platform;

import std;

import imlui.features.camera.backend;

export namespace imlui::camera::backends::gui {

/// Turns nothing on, and looks for nothing before its watch().
[[nodiscard]] std::unique_ptr<Backend> platformBackend();

} // namespace imlui::camera::backends::gui
