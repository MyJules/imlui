// An element over the whole window, and the window over the whole screen: a video's full screen. A top-level ImGui window
// over the main viewport, as a modal bottom sheet's (not a popup), black, with the focus and a layer of keys of its own.
// Its controls show while the pointer or a key moves, and the pointer hides with them.
//
// One at a time: another that enters takes over. The window goes back to how it was, unless it was full screen before.
// It ends by itself when the window leaves full screen another way (the system, a browser's Escape, a script), and when
// its element is no longer rendered.
// Main thread only.
export module imlui.features.video.full_screen;

import std;

import imgui;
import imlui.runtime.back_press;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.runtime.key_layers;
import imlui.runtime.main_thread;
import imlui.runtime.owned_windows;
import imlui.ui.culling;
import imlui.ui.window_controls;
import imlui.widgets.labels;
import imlui.widgets.popup_over;
import imlui.widgets.sheet_focus;
import imlui.widgets.theme_access;

export namespace imlui::video {

class FullScreen {
public:
    /// How long the controls stay after the last movement, seconds.
    static constexpr double controlsSeconds = 3.0;

    FullScreen() = default;
    ~FullScreen() { leave(); }
    FullScreen(const FullScreen&) = delete;
    FullScreen& operator=(const FullScreen&) = delete;
    FullScreen(FullScreen&&) = delete;
    FullScreen& operator=(FullScreen&&) = delete;

    [[nodiscard]] bool on() const { return m_on; }
    void enter();
    void leave();
    /// At each tick, rendered or not: leaves when it is over (see above).
    void follow();
    /// It ended by itself, or by another's entering, since the last call.
    [[nodiscard]] bool takeEnded() { return std::exchange(m_ended, false); }

    struct Cover {
        ImVec2 min, max;         ///< the window's
        ImVec2 workMin, workMax; ///< without a phone's bars and cutout
        bool controls = false;   ///< to be seen now
        bool dismissed = false;  ///< Escape or Back: the caller leaves
    };
    /// While on(), in the element's render, from its own window: begins the window over it. `busy`: the controls stay
    /// (paused, or the pointer is on them). end() ends it.
    [[nodiscard]] Cover begin(bool busy);
    void end();
    /// While not on(), in the element's render: gives the focus back that it took.
    void giveFocusBack();

private:
    bool m_on = false;
    bool m_ended = false;
    bool m_wasFullscreen = false; ///< the window, before
    bool m_windowCame = false;    ///< it has been full screen since
    int m_renderedIn = 0;         ///< the ImGui frame of the last begin()
    double m_movedAt = 0;
};

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

FullScreen* covering = nullptr;

/// Whether the user does anything at all: moves or presses the pointer, turns the wheel, holds a key.
bool anythingMoves() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f)
        return true;
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k)
        if (ImGui::IsKeyDown(static_cast<ImGuiKey>(k))) return true;
    return false;
}

} // namespace

void FullScreen::enter() {
    if (m_on) return;
    if (FullScreen* const other = covering) {
        other->leave();
        other->m_ended = true;
    }
    covering = this;
    m_on = true;
    m_ended = false;
    m_wasFullscreen = requestedFullscreen();
    m_windowCame = false;
    m_renderedIn = ImGui::GetFrameCount();
    m_movedAt = clockTime();
    if (!m_wasFullscreen) requestWindowAction(WindowAction::EnterFullscreen);
    borrowFullscreen(!m_wasFullscreen);
}

void FullScreen::leave() {
    if (!m_on) return;
    m_on = false;
    covering = nullptr;
    borrowFullscreen(false);
    if (!m_wasFullscreen) requestWindowAction(WindowAction::ExitFullscreen);
    requestFrame();
}

void FullScreen::follow() {
    if (!m_on) return;
    if (windowState().fullscreen) m_windowCame = true;
    const bool windowLeft = m_windowCame && !requestedFullscreen();
    // By ImGui's frames: a minimized window ticks without one.
    const bool unseen = ImGui::GetFrameCount() > m_renderedIn + 1;
    if (!windowLeft && !unseen) return;
    leave();
    m_ended = true;
}

FullScreen::Cover FullScreen::begin(bool busy) {
    m_renderedIn = ImGui::GetFrameCount();
    cull::noteNonVisual(); // its place in the flow may be scrolled out of view
    // A frame after which it isn't rendered may be the last one asked for: then one more, whose tick sees that.
    post([] {
        if (covering && ImGui::GetCurrentContext() && ImGui::GetFrameCount() > covering->m_renderedIn) requestFrame();
    });

    const ImGuiID key = ImGui::GetID("fullScreen");
    windows::noteStorage(key);
    const auto name = widgets::scopedWindowId("fullScreen");
    widgets::sheetOpen(key, name.data());
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin(name.data(), nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoDocking);
    windows::note();
    key_layers::noteModal();
    ImGui::PopStyleVar(3);

    Cover c{.min = vp->Pos,
            .max = {vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y},
            .workMin = vp->WorkPos,
            .workMax = {vp->WorkPos.x + vp->WorkSize.x, vp->WorkPos.y + vp->WorkSize.y}};
    ImGui::GetWindowDrawList()->AddRectFilled(c.min, c.max, imgui::col32(0, 0, 0));

    const double now = clockTime();
    if (busy || ImGui::IsAnyItemActive() || anythingMoves()) m_movedAt = now;
    const double left = m_movedAt + controlsSeconds - now;
    c.controls = left > 0;
    if (!c.controls)
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    else if (!busy)
        requestFrameAfter(left);
    // As a modal sheet: not what a menu over it takes, Back last.
    c.dismissed = widgets::inertDepth() == 0 && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
                  !widgets::popupOver(ImGuiPopupFlags_AnyPopup) && back::dismissPressed(false);
    return c;
}

void FullScreen::end() {
    widgets::notePopupOver(ImGuiPopupFlags_AnyPopup);
    ImGui::End();
}

void FullScreen::giveFocusBack() {
    widgets::sheetClosed(ImGui::GetID("fullScreen"), widgets::scopedWindowId("fullScreen").data());
}

} // namespace imlui::video
