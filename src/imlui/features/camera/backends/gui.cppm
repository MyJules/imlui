// The camera feature's part for the gui backend (imlui_feature_backend): the system's cameras are the app's once it is
// shown in a window. IMLUI_CAMERA=none in the environment leaves them alone, whatever the app shows: for a run of an
// app that mustn't turn one on.
export module imlui.features.camera.backends.gui;

import std;

import imlui.features.camera.backends.gui.platform;
import imlui.features.camera.cameras;
import imlui.features.linked;

export namespace imlui::camera::backends::gui {

/// The app is shown in a window (true): its cameras are the system's from now on, if it hasn't set its own.
void use(bool on);
/// The part in a program's generated list (linkedBackendParts()).
inline constexpr FeatureBackendPart linkedPart{.feature = "camera", .backend = "gui", .use = &use};

} // namespace imlui::camera::backends::gui

module :private;

namespace imlui::camera::backends::gui {

namespace {

bool noneByEnvironment() {
    // MSVC's CRT deprecates getenv in favor of _dupenv_s; nothing changes the environment.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const char* const asked = std::getenv("IMLUI_CAMERA");
#pragma clang diagnostic pop
    return asked && std::string_view{asked} == "none";
}

} // namespace

void use(bool on) {
    usePlatformBackend(on && !noneByEnvironment() ? &platformBackend : nullptr);
    setForeground(true); // an earlier run may have ended in the background
}

} // namespace imlui::camera::backends::gui
