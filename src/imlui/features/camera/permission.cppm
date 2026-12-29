// The `camera` permission as the Camera element goes by it (imlui.app.permission_question).
// Main thread only.
export module imlui.features.camera.permission;

import std;

import imlui.app.permission_question;

export namespace imlui::camera {

/// The app's one question: several Cameras ask once.
[[nodiscard]] permissions::Question& permission();

} // namespace imlui::camera

module :private;

namespace imlui::camera {

permissions::Question& permission() {
    static permissions::Question question{"camera"};
    return question;
}

} // namespace imlui::camera
