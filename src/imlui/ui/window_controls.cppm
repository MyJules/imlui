// The app window's controls, for what draws its own title bar (ApplicationWindow { titleBar = false }, TitleBar) and
// for the `window` object scripts see (imlui.lua.window_object): its state as the host saw it at the start of the frame
// (maximized, fullscreen, focused, its normal size), and what a caption button or a script asks of it (minimize,
// maximize, restore, fullscreen, close). The host (the Engine) sets the state every frame, closes at once and applies
// the rest after the frame; without a host (the test harness, before the window opens) the state is the default one
// and a request goes to whatever handler a test set, or nowhere.
// Main thread only.
export module imlui.ui.window_controls;

import std;

import imgui;
import imlui.theme.dpi;

export namespace imlui {

/// What a caption button or a script asks of the app window.
enum class WindowAction {
    Minimize,
    Maximize,
    Restore,         ///< from maximized (or minimized) to its normal size
    EnterFullscreen, ///< fill the monitor (borderless, the desktop's mode)
    ExitFullscreen,  ///< back to how it was before fullscreen
    Close,           ///< as the OS's close button: the app quits
};

/// The app window as the host saw it when the frame began.
struct WindowState {
    bool maximized = false; ///< while fullscreen: whether it was before, which leaving fullscreen returns to
    bool fullscreen = false;
    /// The size it has when neither maximized, minimized nor fullscreen, in dp at 100 % (ApplicationWindow's
    /// width/height): what a restore returns to. 0 x 0 before the host set it.
    int normalWidth = 0;
    int normalHeight = 0;
    bool focused = true;  ///< it has the keyboard focus (the active window): a caption draws its glyphs dimmed when not
    bool titleBar = true; ///< it has the system title bar (ApplicationWindow's `titleBar`)
};

/// What was asked of the window since the host last took it (takeWindowRequests): the state it is to have after the
/// frame, where something asked for one. The last request of each kind wins, so a maximize and a restore in one frame
/// leave it as it was.
struct WindowRequests {
    std::optional<bool> maximized;  ///< maximize (true), or restore from maximized (false)
    std::optional<bool> fullscreen; ///< enter fullscreen (true), or leave it (false)
    bool minimize = false;
    bool restore = false; ///< a Restore: also from minimized
};

/// The state the host last set (the default WindowState before it set any).
[[nodiscard]] const WindowState& windowState();
void setWindowState(const WindowState& state);

/// Asks the host for `action`. The Engine closes at once and minimizes, maximizes, restores or goes fullscreen after
/// the current frame (so the frame isn't laid out at two sizes). Without a handler, nothing happens.
void requestWindowAction(WindowAction action);
/// The host's handler of requestWindowAction() (empty: none), called after the request is noted. The Engine sets it
/// while its window is open. Setting it drops the requests not taken yet.
void setWindowActionHandler(std::function<void(WindowAction)> handler);

/// Whether the window is to be maximized after the frame: what was asked for since the host last took the requests,
/// else as the frame began (windowState()).
[[nodiscard]] bool requestedMaximized();
/// Whether it is to be fullscreen after the frame, the same way.
[[nodiscard]] bool requestedFullscreen();
/// The window is full screen for an element that gives it back (a video's full screen): not how the app's window is, so
/// the host doesn't remember it for the next start.
void borrowFullscreen(bool on);
[[nodiscard]] bool fullscreenBorrowed();
/// The requests made since the last call, cleared: the host applies them after the frame.
[[nodiscard]] WindowRequests takeWindowRequests();

/// The main viewport's size in dp (pixels / dpiScale()): last frame's size, or the display size before the first frame
/// (0 x 0 without an ImGui context).
[[nodiscard]] ImVec2 windowSizeDp();

/// Its name ("minimize", "enterFullscreen", ...), for the logs and the tests.
[[nodiscard]] std::string_view windowActionName(WindowAction action);

} // namespace imlui

module :private;

namespace imlui {

namespace {

WindowState state;
WindowRequests windowRequests;
std::function<void(WindowAction)> actionHandler;
bool borrowed = false;

} // namespace

const WindowState& windowState() { return state; }
void setWindowState(const WindowState& s) { state = s; }

void requestWindowAction(WindowAction action) {
    if (!actionHandler) return;
    switch (action) {
    case WindowAction::Minimize: windowRequests.minimize = true; break;
    case WindowAction::Maximize:
        windowRequests.maximized = true;
        windowRequests.restore = false;
        break;
    case WindowAction::Restore:
        windowRequests.maximized = false;
        windowRequests.minimize = false;
        windowRequests.restore = true;
        break;
    case WindowAction::EnterFullscreen: windowRequests.fullscreen = true; break;
    case WindowAction::ExitFullscreen: windowRequests.fullscreen = false; break;
    case WindowAction::Close: break;
    }
    actionHandler(action);
}

void setWindowActionHandler(std::function<void(WindowAction)> handler) {
    actionHandler = std::move(handler);
    windowRequests = {};
}

bool requestedMaximized() { return windowRequests.maximized.value_or(state.maximized); }
bool requestedFullscreen() { return windowRequests.fullscreen.value_or(state.fullscreen); }

void borrowFullscreen(bool on) { borrowed = on; }
bool fullscreenBorrowed() { return borrowed; }

WindowRequests takeWindowRequests() { return std::exchange(windowRequests, {}); }

ImVec2 windowSizeDp() {
    if (!ImGui::GetCurrentContext()) return {};
    ImVec2 px = ImGui::GetIO().DisplaySize;
    if (const ImGuiViewport* vp = ImGui::GetMainViewport(); vp && vp->Size.x > 0.0f) px = vp->Size;
    const float scale = dpiScale();
    return {px.x / scale, px.y / scale};
}

std::string_view windowActionName(WindowAction action) {
    switch (action) {
    case WindowAction::Minimize: return "minimize";
    case WindowAction::Maximize: return "maximize";
    case WindowAction::Restore: return "restore";
    case WindowAction::EnterFullscreen: return "enterFullscreen";
    case WindowAction::ExitFullscreen: return "exitFullscreen";
    case WindowAction::Close: return "close";
    }
    return "?";
}

} // namespace imlui
