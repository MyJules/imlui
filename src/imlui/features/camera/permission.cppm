// The `camera` permission as the Camera element goes by it: a camera that is wanted asks the user by itself, once. A
// refusal stands until the app asks (requestPermission()) or a Camera is switched on again.
// Main thread only.
export module imlui.features.camera.permission;

import std;

import imlui.app.permissions;
import imlui.runtime.permissions;
import imlui.types.future;

export namespace imlui::camera {

enum class Access {
    Granted,
    Asking, ///< the system's dialog is up, or waits for its turn
    Denied,
};

/// Whether a camera may be turned on now; asks the user when that wasn't done yet. The message when the app doesn't
/// declare the permission.
[[nodiscard]] std::expected<Access, std::string> access();
/// The next access() may ask once more.
void askAgain();
/// A new Lua state: nothing was asked yet.
void forgetQuestion();

} // namespace imlui::camera

module :private;

namespace imlui::camera {

namespace {

constexpr std::string_view cameraPermission = "camera";

/// The question asked last; nullopt: none, so access() may ask.
std::optional<Future<std::string>>& question() {
    static std::optional<Future<std::string>> asked;
    return asked;
}

} // namespace

std::expected<Access, std::string> access() {
    using permissions::Status;
    const auto status = permissions::status(cameraPermission);
    if (!status) return std::unexpected{status.error()};
    if (*status == Status::Granted || *status == Status::Limited) return Access::Granted;
    if (question() && question()->pending()) return Access::Asking;
    if (*status != Status::Prompt || question()) return Access::Denied;
    auto asked = permissions::request(cameraPermission);
    if (!asked) return std::unexpected{asked.error()};
    question() = std::move(*asked);
    if (question()->pending()) return Access::Asking;
    // Answered at once (a test's injected answer).
    const auto now = permissions::status(cameraPermission);
    return now && *now == Status::Granted ? Access::Granted : Access::Denied;
}

void askAgain() {
    if (question() && !question()->pending()) question().reset();
}

void forgetQuestion() { question().reset(); }

} // namespace imlui::camera
