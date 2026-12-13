// The real input of a watched UI test run (`--watch`): kept away from the app while a test drives it, and the watch
// mode's hotkeys taken from it. Part of imlui_testing, which only test executables link; a wrapper of SDL like
// src/imlui/features/gui/sdl_window.cppm, here because nothing else needs it (CODE_STYLE.md: the tools' own wrappers live with them).
//
//   * An SDL event filter (SDL_SetEventFilter, chained to one set before) drops the keyboard's events while it is
//     installed, keeping the hotkeys (takeWatchHotkey()), and in WatchInputMode::Block also the mouse's, the touch
//     screen's, the pen's, the pinches, dropped files, the pointer entering or leaving the window and the focus
//     changes: the app sees only the input the test injects, and ImGui keeps the state the injected events gave it.
//     The window class's own event watch (SDL_AddEventWatch, window.cppm) runs after the filter, so it doesn't see
//     the dropped events either; none of them is one it handles.
//   * placeWatchCursor() keeps the OS pointer where the test's pointer is, so a person sees it move to what is
//     clicked: while the window has the focus it confines the pointer to it (SDL_SetWindowMouseGrab) and moves it
//     there (SDL_WarpMouseInWindow); without the focus the pointer is left alone. What a test clicks doesn't depend on
//     it: injected input owns ImGui's mouse against what the backend reads of the OS pointer on its own
//     (imlui.platform.pointer_events). Where SDL can't move the pointer (Wayland), the overlay's pointer shows it.
//
// In the terminal there is no SDL: its window asks a platform::CharacterWatch about each input, which answers by the
// same modes, and the rest (the pointer, the focus) does nothing. Ctrl+C stops the run there, as Escape does: it ends
// any program in a terminal, and the app doesn't get it.
//
// Main thread only, except the filter, which SDL calls on the thread that pushes an event: it reads atomics and takes
// a lock only for a hotkey (keyboard events come from the main thread's event pump).
module;

#include <SDL3/SDL.h>

export module imlui.testing.watch_input;

import std;

import imgui;
import imlui.platform.window;
import imlui.runtime.frame_request;

export namespace imlui::testing {

/// What a watch hotkey asks for.
enum class WatchHotkey {
    Next, ///< Space, Enter (and the keypad's): the next action with --step; continue after a failure
    Stop, ///< Escape (in the terminal Ctrl+C too): stop the run
};

/// Tells a press of Space or Enter from the repeats of one held down, when a failure's panel appears: a terminal
/// doesn't say which is which, and the panel mustn't go before it is seen.
class NextGuard {
public:
    using Time = std::chrono::steady_clock::time_point;
    /// The panel appeared: presses don't count for a moment, nor after it while they go on as fast as repeats do.
    void panelAppeared(Time now) { m_until = now + first; }
    [[nodiscard]] bool counts(Time now) {
        if (now >= m_until) return true;
        m_until = std::max(m_until, now + between);
        return false;
    }
    void off() { m_until = Time::min(); }

private:
    static constexpr std::chrono::milliseconds first{700}; ///< longer than a key is held before it repeats, by default
    static constexpr std::chrono::milliseconds between{300};
    Time m_until = Time::min();
};

/// What the filter keeps from the app.
enum class WatchInputMode {
    Off,   ///< nothing (not installed, or the run is over)
    Block, ///< every input event (a test runs); the keyboard's hotkeys are taken
    Pass,  ///< the keyboard's events (the hotkeys taken); the mouse reaches the app (a failure is shown)
};

/// The hotkey of the key SDL names `keyName` (SDL_GetKeyName: "Space", "Return", "Keypad Enter", "Escape"; ImGui's
/// "Enter" too), pressed with Ctrl, Alt or the system key held when `modified`; nullopt when it is none (a modified key
/// never is).
[[nodiscard]] std::optional<WatchHotkey> watchHotkey(std::string_view keyName, bool modified);

/// Installs the filter (after SDL_Init; once until uninstallWatchInput()) in mode Block. `activate`: whether the window
/// takes the focus when it is shown (SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN): an unattended run leaves the focus, and so
/// the keyboard and the pointer, to whoever works meanwhile.
void installWatchInput(bool activate);
/// The same for a run in the terminal: `watch` answers for the filter (CharacterWatch::input), once the terminal's
/// window has it (CharacterScreen::watch).
void installWatchInput(platform::CharacterWatch& watch);
/// Removes the filter (the one before it is set again), releases the pointer and forgets the hotkeys.
void uninstallWatchInput();
/// Forgets a Next not taken yet: it was meant for what was shown before. In mode Pass, NextGuard says which ones count
/// from now on.
void setWatchInputMode(WatchInputMode mode);
/// The hotkey pressed and not taken yet: one at most, as more presses of Next ask for nothing more, and Stop replaces
/// it.
[[nodiscard]] std::optional<WatchHotkey> takeWatchHotkey();
/// Keeps the OS pointer at (x, y), window pixels (ImGui's coordinates from the main viewport's corner), while the
/// window has the focus: confined to the window and moved there when it is elsewhere. Without the focus it is
/// released.
void placeWatchCursor(float x, float y);
/// Lets the OS pointer go (no confinement).
void releaseWatchCursor();

} // namespace imlui::testing

module :private;

namespace imlui::testing {

namespace {

std::atomic<WatchInputMode> mode{WatchInputMode::Off};
bool installed = false;
SDL_EventFilter previousFilter = nullptr;
void* previousData = nullptr;
std::mutex hotkeyMutex;
std::optional<WatchHotkey> hotkey; ///< guarded by hotkeyMutex
NextGuard nextGuard;               ///< guarded by hotkeyMutex
/// The window placeWatchCursor() confined the pointer to (by id: it may be gone by the time it's released), or 0.
SDL_WindowID grabbedWindow = 0;

/// The app's window: the main viewport's (ImGui's SDL backend keeps its SDL_WindowID there).
SDL_Window* mainWindow() {
    if (ImGui::GetCurrentContext() == nullptr) return nullptr;
    const auto id = static_cast<SDL_WindowID>(reinterpret_cast<std::intptr_t>(ImGui::GetMainViewport()->PlatformHandle));
    return id == 0 ? nullptr : SDL_GetWindowFromID(id);
}

void push(WatchHotkey key) {
    const std::scoped_lock lock{hotkeyMutex};
    if (key == WatchHotkey::Stop)
        hotkey = key;
    else if (nextGuard.counts(std::chrono::steady_clock::now()) && !hotkey)
        hotkey = key;
}

std::optional<WatchHotkey> hotkeyOf(const platform::CharacterInput& input) {
    using Kind = platform::CharacterInput::Kind;
    if (input.kind == Kind::Pointer) return std::nullopt;
    if (input.kind == Kind::Text) { // spaces typed in one burst are one text
        const bool spaces = !input.what.empty() && input.what.find_first_not_of(' ') == std::string_view::npos;
        return spaces ? std::optional{WatchHotkey::Next} : std::nullopt;
    }
    if (input.what == "C" && input.ctrl && !input.alt) return WatchHotkey::Stop;
    return watchHotkey(input.what, input.ctrl || input.alt);
}

/// CharacterWatch::input.
bool reachesApp(const platform::CharacterInput& input) {
    const WatchInputMode m = mode.load(std::memory_order_relaxed);
    if (m == WatchInputMode::Off) return true;
    if (input.kind == platform::CharacterInput::Kind::Pointer) return m == WatchInputMode::Pass;
    if (const std::optional<WatchHotkey> key = hotkeyOf(input)) {
        push(*key);
        requestFrame(); // the driver takes it on a frame, and input that is kept makes none
    }
    return false;
}

bool isPointerEvent(std::uint32_t type) {
    switch (type) {
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_CANCELED:
    case SDL_EVENT_PINCH_BEGIN:
    case SDL_EVENT_PINCH_UPDATE:
    case SDL_EVENT_PINCH_END:
    case SDL_EVENT_PEN_PROXIMITY_IN:
    case SDL_EVENT_PEN_PROXIMITY_OUT:
    case SDL_EVENT_PEN_DOWN:
    case SDL_EVENT_PEN_UP:
    case SDL_EVENT_PEN_BUTTON_DOWN:
    case SDL_EVENT_PEN_BUTTON_UP:
    case SDL_EVENT_PEN_MOTION:
    case SDL_EVENT_PEN_AXIS:
    case SDL_EVENT_DROP_BEGIN:
    case SDL_EVENT_DROP_FILE:
    case SDL_EVENT_DROP_TEXT:
    case SDL_EVENT_DROP_COMPLETE:
    case SDL_EVENT_DROP_POSITION:
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_FOCUS_LOST: return true;
    default: return false;
    }
}

bool SDLCALL filterEvent(void* /*userdata*/, SDL_Event* event) {
    const WatchInputMode m = mode.load(std::memory_order_relaxed);
    if (m != WatchInputMode::Off) {
        switch (event->type) {
        case SDL_EVENT_KEY_DOWN:
            if (!event->key.repeat) {
                const bool modified = (event->key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) != 0;
                const char* name = SDL_GetKeyName(event->key.key);
                if (const std::optional<WatchHotkey> key = watchHotkey(name ? name : "", modified)) push(*key);
            }
            return false;
        case SDL_EVENT_KEY_UP:
        case SDL_EVENT_TEXT_EDITING:
        case SDL_EVENT_TEXT_INPUT:
        case SDL_EVENT_TEXT_EDITING_CANDIDATES: return false;
        default:
            if (m == WatchInputMode::Block && isPointerEvent(event->type)) return false;
            break;
        }
    }
    return previousFilter ? previousFilter(previousData, event) : true;
}

void setGrab(SDL_Window* window) {
    const SDL_WindowID id = window ? SDL_GetWindowID(window) : 0;
    if (grabbedWindow == id) return;
    if (grabbedWindow != 0)
        if (SDL_Window* old = SDL_GetWindowFromID(grabbedWindow)) SDL_SetWindowMouseGrab(old, false);
    grabbedWindow = id;
    if (window) SDL_SetWindowMouseGrab(window, true);
}

} // namespace

std::optional<WatchHotkey> watchHotkey(std::string_view keyName, bool modified) {
    if (modified) return std::nullopt;
    if (keyName == "Space" || keyName == "Return" || keyName == "Enter" || keyName == "Keypad Enter")
        return WatchHotkey::Next;
    if (keyName == "Escape") return WatchHotkey::Stop;
    return std::nullopt;
}

void installWatchInput(bool activate) {
    SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, activate ? "1" : "0");
    if (!installed) {
        if (!SDL_GetEventFilter(&previousFilter, &previousData)) {
            previousFilter = nullptr;
            previousData = nullptr;
        }
        SDL_SetEventFilter(filterEvent, nullptr);
        installed = true;
    }
    mode = WatchInputMode::Block;
}

void installWatchInput(platform::CharacterWatch& watch) {
    watch.input = reachesApp;
    mode = WatchInputMode::Block;
}

void uninstallWatchInput() {
    mode = WatchInputMode::Off;
    // After SDL_Quit (the Engine's run is over) the window and the hints are gone already; a hint call would also
    // start SDL's copy of the environment again, which nothing would free.
    if (SDL_WasInit(SDL_INIT_VIDEO) != 0) {
        releaseWatchCursor();
        SDL_ResetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN);
    }
    grabbedWindow = 0;
    if (installed) {
        SDL_SetEventFilter(previousFilter, previousData);
        previousFilter = nullptr;
        previousData = nullptr;
        installed = false;
    }
    const std::scoped_lock lock{hotkeyMutex};
    hotkey.reset();
    nextGuard.off();
}

void setWatchInputMode(WatchInputMode m) {
    mode = m;
    const std::scoped_lock lock{hotkeyMutex};
    if (hotkey == WatchHotkey::Next) hotkey.reset();
    if (m == WatchInputMode::Pass)
        nextGuard.panelAppeared(std::chrono::steady_clock::now());
    else
        nextGuard.off();
}

std::optional<WatchHotkey> takeWatchHotkey() {
    const std::scoped_lock lock{hotkeyMutex};
    return std::exchange(hotkey, std::nullopt);
}

void placeWatchCursor(float x, float y) {
    SDL_Window* window = mainWindow();
    if (!window || (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) == 0) {
        releaseWatchCursor();
        return;
    }
    int w = 0;
    int h = 0;
    SDL_GetWindowSize(window, &w, &h);
    if (w <= 0 || h <= 0) return;
    x = std::clamp(x, 0.0f, static_cast<float>(w - 1));
    y = std::clamp(y, 0.0f, static_cast<float>(h - 1));
    setGrab(window);
    float mx = 0.0f;
    float my = 0.0f;
    SDL_GetMouseState(&mx, &my); // relative to the window that has the pointer
    if (SDL_GetMouseFocus() != window || std::abs(mx - x) > 0.5f || std::abs(my - y) > 0.5f)
        SDL_WarpMouseInWindow(window, x, y);
}

void releaseWatchCursor() { setGrab(nullptr); }

} // namespace imlui::testing
