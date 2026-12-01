// The real input of a UI test run in a window (`--watch`): kept away from the app while a test drives it, and the
// watch mode's hotkeys taken from it. Part of imlui_testing, which only test executables link; a wrapper of SDL like
// src/wrap/window.cppm, here because nothing else needs it (CODE_STYLE.md: the tools' own wrappers live with them).
//
//   * An SDL event filter (SDL_SetEventFilter, chained to one set before) drops the keyboard's events while it is
//     installed, keeping the hotkeys (takeWatchHotkey()), and in WatchInputMode::Block also the mouse's, the touch
//     screen's, the pen's, the pinches, dropped files, the pointer entering or leaving the window and the focus
//     changes: the app sees only the input the test injects, and ImGui keeps the state the injected events gave it.
//     The window class's own event watch (SDL_AddEventWatch, window.cppm) runs after the filter, so it doesn't see
//     the dropped events either; none of them is one it handles.
//   * ImGui's SDL backend replaces the mouse position by the OS pointer's when the app has the keyboard focus and the
//     pointer is outside every window of the app (ImGui_ImplSDL3_UpdateMouseData). placeWatchCursor() keeps the OS
//     pointer inside, where the test's pointer is: while the window has the focus it confines the pointer to it
//     (SDL_SetWindowMouseGrab) and moves it there (SDL_WarpMouseInWindow). Without the focus the backend doesn't
//     look at the OS pointer, so the pointer is left alone. Where SDL can't move the pointer (Wayland) the backend
//     doesn't read it either (its global mouse state is off there).
//
// Main thread only, except the filter, which SDL calls on the thread that pushes an event: it reads atomics and takes
// a lock only for a hotkey (keyboard events come from the main thread's event pump).
module;

#include <SDL3/SDL.h>

export module imlui.testing.watch_input;

import std;

import imgui;

export namespace imlui::testing {

/// What a watch hotkey asks for.
enum class WatchHotkey {
    Next, ///< Space, Enter (and the keypad's): the next action with --step; continue after a failure
    Stop, ///< Escape: stop the run
};

/// What the filter keeps from the app.
enum class WatchInputMode {
    Off,   ///< nothing (not installed, or the run is over)
    Block, ///< every input event (a test runs); the keyboard's hotkeys are taken
    Pass,  ///< the keyboard's events (the hotkeys taken); the mouse reaches the app (a failure is shown)
};

/// The hotkey of the key SDL names `keyName` (SDL_GetKeyName: "Space", "Return", "Keypad Enter", "Escape"), pressed
/// with Ctrl, Alt or the system key held when `modified`; nullopt when it is none (a modified key never is).
[[nodiscard]] std::optional<WatchHotkey> watchHotkey(std::string_view keyName, bool modified);

/// Installs the filter (after SDL_Init; once until uninstallWatchInput()) in mode Block. `activate`: whether the window
/// takes the focus when it is shown (SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN): an unattended run leaves the focus, and so
/// the keyboard and the pointer, to whoever works meanwhile.
void installWatchInput(bool activate);
/// Removes the filter (the one before it is set again), releases the pointer and forgets the hotkeys.
void uninstallWatchInput();
void setWatchInputMode(WatchInputMode mode);
/// The oldest hotkey pressed and not taken yet.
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
std::deque<WatchHotkey> hotkeys; ///< guarded by hotkeyMutex
/// The window placeWatchCursor() confined the pointer to (by id: it may be gone by the time it's released), or 0.
SDL_WindowID grabbedWindow = 0;

/// The app's window: the main viewport's (ImGui's SDL backend keeps its SDL_WindowID there).
SDL_Window* mainWindow() {
    if (ImGui::GetCurrentContext() == nullptr) return nullptr;
    const auto id = static_cast<SDL_WindowID>(reinterpret_cast<std::intptr_t>(ImGui::GetMainViewport()->PlatformHandle));
    return id == 0 ? nullptr : SDL_GetWindowFromID(id);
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
                if (const std::optional<WatchHotkey> key = watchHotkey(name ? name : "", modified)) {
                    const std::scoped_lock lock{hotkeyMutex};
                    if (hotkeys.size() < 16) hotkeys.push_back(*key);
                }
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
    if (keyName == "Space" || keyName == "Return" || keyName == "Keypad Enter") return WatchHotkey::Next;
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
    hotkeys.clear();
}

void setWatchInputMode(WatchInputMode m) { mode = m; }

std::optional<WatchHotkey> takeWatchHotkey() {
    const std::scoped_lock lock{hotkeyMutex};
    if (hotkeys.empty()) return std::nullopt;
    const WatchHotkey key = hotkeys.front();
    hotkeys.pop_front();
    return key;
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
