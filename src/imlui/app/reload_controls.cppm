// The Engine's controls of a hot reload, drawn after the app's tree: the error overlay (the script errors recorded,
// with Dismiss, Reload and Reload fresh) and the fresh-reload hotkey (EngineConfig::freshReloadHotkey, Ctrl+Shift+R in
// a dev build). They only say what was asked for on the frame: the Engine reloads between frames.
export module imlui.app.reload_controls;

import std;

import imgui;
import imlui.controls;
import imlui.input.key_chord;
import imlui.lua.errors;
import imlui.runtime.layout_box;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.theme;
import imlui.theme.typography;
import imlui.widgets;

export namespace imlui {

/// The reload asked for on a frame: none, a reload that carries the script's state over (as a file change does), or a
/// fresh one (every `state {}` at its initial values, no element keeping its UI state: `ui.reload{ fresh = true }`).
enum class ReloadRequest : std::uint8_t { None, Reload, Fresh };

class ReloadControls {
public:
    /// `freshHotkey`: the chord that asks for a fresh reload ("Ctrl+Shift+R"; empty: none; one it can't read is
    /// logged and none).
    explicit ReloadControls(std::string_view freshHotkey = {});

    /// Once per rendered frame, inside it, after the app's tree: the hotkey, and the error overlay while errors are
    /// recorded (luaui::errors()). Returns the reload asked for on this frame.
    [[nodiscard]] ReloadRequest frame();

    /// The hotkey as parsed (0: none).
    [[nodiscard]] ImGuiKeyChord freshHotkey() const { return m_freshHotkey; }

    /// The overlay's buttons.
    enum class Button : std::uint8_t { Dismiss, Reload, ReloadFresh };
    /// Where `button` was on the last frame the overlay showed (screen pixels), for tests.
    [[nodiscard]] ImRect buttonRect(Button button) const;

private:
    /// The error overlay; returns the reload one of its buttons asked for.
    ReloadRequest drawErrors();

    ImGuiKeyChord m_freshHotkey = 0;
    std::array<ImRect, 3> m_buttons{};
};

} // namespace imlui

module :private;

namespace imlui {

ReloadControls::ReloadControls(std::string_view freshHotkey)
    : m_freshHotkey{parseKeyChord(freshHotkey, "fresh reload")} {}

ImRect ReloadControls::buttonRect(Button button) const { return m_buttons.at(static_cast<std::size_t>(button)); }

ReloadRequest ReloadControls::frame() {
    if (!ImGui::GetCurrentContext()) return ReloadRequest::None;
    ReloadRequest request = drawErrors();
    if (m_freshHotkey != 0 && ImGui::IsKeyChordPressed(m_freshHotkey)) request = ReloadRequest::Fresh;
    return request;
}

ReloadRequest ReloadControls::drawErrors() {
    const auto& errs = luaui::errors();
    if (errs.empty()) return ReloadRequest::None;
    const Scheme& s = theme().scheme;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float d = dpiScale();
    ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y - 16 * d},
                            ImGuiCond_Always, {0.5f, 1.0f});
    ImGui::SetNextWindowSizeConstraints({vp->WorkSize.x * 0.6f, 0}, {vp->WorkSize.x * 0.9f, vp->WorkSize.y * 0.6f});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, s.errorContainer.vec4());
    ImGui::PushStyleColor(ImGuiCol_Text, s.onErrorContainer.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12 * d);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16 * d, 16 * d});
    ImGui::Begin("##imlui_errors", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoDocking);
    // The window fits its content, 60-90% of the viewport wide: the list takes the minimum, not the window's
    // current width (which would keep the window as wide as it ever was).
    layout::pushBox(layout::shrinkToFitBox(vp->WorkSize.x * 0.6f - 32 * d, vp->WorkSize.x * 0.9f - 32 * d));
    text::text("Lua error", TextStyle::TitleMedium);
    ImGui::BeginChild("##errlist", {layout::availableWidth(), 0}, ImGuiChildFlags_AutoResizeY);
    for (const auto& e : errs) {
        text::text(e, TextStyle::BodySmall, std::nullopt, true);
        ImGui::Spacing();
    }
    ImGui::EndChild();
    ReloadRequest request = ReloadRequest::None;
    const auto button = [&](Button which, const char* label) {
        const bool clicked = skin().button(label, ButtonVariant::Text, {0, 0}, {});
        m_buttons.at(static_cast<std::size_t>(which)) = {ImGui::GetItemRectMin(), ImGui::GetItemRectMax()};
        return clicked;
    };
    if (button(Button::Dismiss, "Dismiss")) luaui::clearErrors();
    ImGui::SameLine();
    if (button(Button::Reload, "Reload")) request = ReloadRequest::Reload;
    ImGui::SameLine();
    // Every state at its initial values, as Ctrl+Shift+R (a script that fails because of a state it carried over).
    if (button(Button::ReloadFresh, "Reload fresh")) request = ReloadRequest::Fresh;
    layout::popBox();
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    return request;
}

} // namespace imlui
