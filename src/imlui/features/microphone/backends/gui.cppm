// The microphone feature's part for the gui backend (imlui_feature_backend): the system's microphones are the app's
// once it is shown in a window. IMLUI_MICROPHONE=none in the environment leaves them alone, whatever the app shows, and
// so does a run that takes a screenshot (`--screenshot`).
export module imlui.features.microphone.backends.gui;

import std;

import imlui.features.microphone.backends.gui.platform;
import imlui.features.microphone.microphones;
import imlui.features.linked;

export namespace imlui::microphone::backends::gui {

/// The app is shown in a window (true): its microphones are the system's from now on, if it hasn't set its own.
void use(bool on);
/// The part in a program's generated list (linkedBackendParts()).
inline constexpr FeatureBackendPart linkedPart{.feature = "microphone", .backend = "gui", .use = &use};

} // namespace imlui::microphone::backends::gui

module :private;

namespace imlui::microphone::backends::gui {

namespace {

bool noneByEnvironment() {
    // MSVC's CRT deprecates getenv in favor of _dupenv_s; nothing changes the environment.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const char* const asked = std::getenv("IMLUI_MICROPHONE");
#pragma clang diagnostic pop
    return asked && std::string_view{asked} == "none";
}

} // namespace

void use(bool on) {
    usePlatformMicrophones(on && !noneByEnvironment() && !isScreenshotRun() ? &platformMicrophones : nullptr);
    setMicrophonesForeground(true); // an earlier run may have ended in the background
}

} // namespace imlui::microphone::backends::gui
