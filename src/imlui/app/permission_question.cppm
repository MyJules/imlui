// A runtime permission as something that needs it goes by it (the camera, the microphone): what is wanted asks the user
// by itself, once. A refusal stands until the app asks (requestPermission()) or askAgain().
// Main thread only.
export module imlui.app.permission_question;

import std;

import imlui.app.permissions;
import imlui.runtime.permissions;
import imlui.types.future;

export namespace imlui::permissions {

enum class Access {
    Granted,
    Asking, ///< the system's dialog is up, or waits for its turn
    Denied,
};

class Question {
public:
    /// `permission`: a name that isKnown().
    explicit Question(std::string_view permission) : m_permission{permission} {}

    /// Whether it may be used now; asks the user when that wasn't done yet. The message when the app doesn't declare
    /// the permission.
    [[nodiscard]] std::expected<Access, std::string> access();
    /// The next access() may ask once more.
    void askAgain();
    /// A new Lua state: nothing was asked yet.
    void forget() { m_asked.reset(); }

private:
    std::string_view m_permission;
    std::optional<Future<std::string>> m_asked; ///< the question asked last; none: access() may ask
};

} // namespace imlui::permissions

module :private;

namespace imlui::permissions {

std::expected<Access, std::string> Question::access() {
    const auto now = status(m_permission);
    if (!now) return std::unexpected{now.error()};
    if (*now == Status::Granted || *now == Status::Limited) return Access::Granted;
    if (m_asked && m_asked->pending()) return Access::Asking;
    if (*now != Status::Prompt || m_asked) return Access::Denied;
    auto asked = request(m_permission);
    if (!asked) return std::unexpected{asked.error()};
    m_asked = std::move(*asked);
    if (m_asked->pending()) return Access::Asking;
    // Answered at once (a test's injected answer).
    const auto then = status(m_permission);
    return then && *then == Status::Granted ? Access::Granted : Access::Denied;
}

void Question::askAgain() {
    if (m_asked && !m_asked->pending()) m_asked.reset();
}

} // namespace imlui::permissions
