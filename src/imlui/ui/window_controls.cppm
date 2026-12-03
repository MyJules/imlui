// The app window's controls, for what draws its own title bar (ApplicationWindow { titleBar = false }, TitleBar): its
// state as the host saw it at the start of the frame (maximized, fullscreen, focused), and the actions a caption button
// or a script asks for (minimize, maximize, restore, fullscreen, close). The host (the Engine) sets the state every
// frame and handles the actions; without a host (the test harness, before the window opens) the state is the default
// one and an action goes to whatever handler a test set, or nowhere.
// Main thread only.
export module imlui.ui.window_controls;

import std;

export namespace imlui {

/// What a caption button or a script asks of the app window.
enum class WindowAction {
    Minimize,
    Maximize,
    Restore,          ///< from maximized (or minimized) to its normal size
    ToggleMaximize,   ///< Maximize, or Restore when maximized
    EnterFullscreen,  ///< fill the monitor (borderless, the desktop's mode)
    ExitFullscreen,   ///< back to how it was before fullscreen
    ToggleFullscreen, ///< EnterFullscreen, or ExitFullscreen when fullscreen
    Close,            ///< as the OS's close button: the app quits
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

/// The state the host last set (the default WindowState before it set any).
[[nodiscard]] const WindowState& windowState();
void setWindowState(const WindowState& state);

/// Asks the host for `action`. The Engine closes at once and minimizes, maximizes, restores or goes fullscreen after
/// the current frame (so the frame isn't laid out at two sizes). Without a handler, nothing happens.
void requestWindowAction(WindowAction action);
/// The host's handler of requestWindowAction() (empty: none). The Engine sets it while its window is open.
void setWindowActionHandler(std::function<void(WindowAction)> handler);

/// Its name ("minimize", "toggleMaximize", ...), for the logs and the tests.
[[nodiscard]] std::string_view windowActionName(WindowAction action);

} // namespace imlui

module :private;

namespace imlui {

namespace {

WindowState state;
std::function<void(WindowAction)> actionHandler;

} // namespace

const WindowState& windowState() { return state; }
void setWindowState(const WindowState& s) { state = s; }

void requestWindowAction(WindowAction action) {
    if (actionHandler) actionHandler(action);
}

void setWindowActionHandler(std::function<void(WindowAction)> handler) { actionHandler = std::move(handler); }

std::string_view windowActionName(WindowAction action) {
    switch (action) {
    case WindowAction::Minimize: return "minimize";
    case WindowAction::Maximize: return "maximize";
    case WindowAction::Restore: return "restore";
    case WindowAction::ToggleMaximize: return "toggleMaximize";
    case WindowAction::EnterFullscreen: return "enterFullscreen";
    case WindowAction::ExitFullscreen: return "exitFullscreen";
    case WindowAction::ToggleFullscreen: return "toggleFullscreen";
    case WindowAction::Close: return "close";
    }
    return "?";
}

} // namespace imlui
