// Fullscreen on Windows as a window: without its frame, over the whole display, and the size and state it had back
// after. Windows and the graphics drivers see no fullscreen program: the display keeps its mode, and the window is drawn
// as any other. (SDL_SetWindowFullscreen covers the display exactly, which they take for a fullscreen program's window,
// with a presentation of its own to switch to and back from.)
//
// SDL doesn't know of it (SDL_WINDOW_FULLSCREEN isn't set) and sees a window that moved and changed size. While it's on,
// a window procedure in front of SDL's keeps the frame off (SDL sets the styles again when a maximized window becomes a
// normal one) and the window over its display, whatever moves or sizes it: another display (Win+Shift+arrow), another
// resolution or scale.
//
// Elsewhere `available` is false: the compositor's own fullscreen is the right one there, which SDL asks for.
module;

#include <SDL3/SDL.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h> // SetWindowSubclass
#include <dwmapi.h>
#include <shobjidl.h> // ITaskbarList2
#endif

export module imlui.platform.windowed_fullscreen;

import std;

import imlui.log;

export namespace imlui::platform {

class WindowedFullscreen {
public:
#if defined(_WIN32)
    static constexpr bool available = true;
#else
    static constexpr bool available = false;
#endif

    WindowedFullscreen();
    ~WindowedFullscreen();
    WindowedFullscreen(const WindowedFullscreen&) = delete;
    WindowedFullscreen& operator=(const WindowedFullscreen&) = delete;

    /// Covers the display `window` (shown) is on. `framed`: it has the OS's title bar and borders.
    void enter(SDL_Window* window, bool framed);
    /// Gives the window back its frame, bounds and maximized state (maximizing activates it, as Windows does).
    void leave();
    [[nodiscard]] bool on() const;

    /// leave() gives a maximized window, whatever it was.
    void leaveMaximized();
    /// leave() gives this size of the content, in pixels (a maximized window: once it's restored).
    void setSize(int width, int height);

    /// The window is about to be destroyed.
    void forget();

private:
    struct State;
    std::unique_ptr<State> m_state; ///< while it's on
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

#if defined(_WIN32)

namespace {

constexpr UINT_PTR subclassId = 2; // 1: SdlWindow's maximizedFrameProc
constexpr LONG frameStyles = WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MAXIMIZEBOX | WS_MAXIMIZE;
constexpr UINT quietly = SWP_NOACTIVATE | SWP_NOOWNERZORDER;

// DWM attributes the SDK may lack; an earlier Windows fails the call, which is fine.
constexpr DWORD transitionsForceDisabled = 3, cornerPreference = 33, borderColor = 34;

template <class T> void setDwm(HWND hwnd, DWORD attribute, T value) {
    DwmSetWindowAttribute(hwnd, attribute, &value, sizeof value);
}

/// The rect that covers `monitor`: a row of pixels more than it at the bottom, so that the window isn't exactly the
/// display's size, by which Windows and the drivers know a fullscreen program. Not where the row would show, on a
/// display below.
RECT coveringRect(HMONITOR monitor) {
    MONITORINFO info{};
    info.cbSize = sizeof info;
    if (!GetMonitorInfoW(monitor, &info)) return {};
    RECT rect = info.rcMonitor;
    RECT below{rect.left, rect.bottom, rect.right, rect.bottom + 1};
    if (!MonitorFromRect(&below, MONITOR_DEFAULTTONULL)) ++rect.bottom;
    return rect;
}

void place(HWND hwnd, const RECT& rect, HWND after, UINT flags) {
    SetWindowPos(hwnd, after, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, flags | quietly);
}

/// Sets the window's style, minimized as it is now.
void setStyle(HWND hwnd, LONG style) {
    SetWindowLongW(hwnd, GWL_STYLE, style | (GetWindowLongW(hwnd, GWL_STYLE) & WS_MINIMIZE));
}

/// From a WINDOWPLACEMENT's coordinates to the screen's: they start at the work area of the window's monitor.
POINT placementOrigin(HWND hwnd) {
    MONITORINFO info{};
    info.cbSize = sizeof info;
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info)) return {};
    return {info.rcWork.left - info.rcMonitor.left, info.rcWork.top - info.rcMonitor.top};
}

/// What a minimized window comes back to: a move or a size meanwhile would be its icon's.
void placeMinimized(HWND hwnd, WINDOWPLACEMENT placement, bool maximized) {
    placement.showCmd = SW_SHOWMINNOACTIVE;
    placement.flags = maximized ? WPF_RESTORETOMAXIMIZED : 0;
    SetWindowPlacement(hwnd, &placement);
}

/// Has the taskbar behind the window while it's the active one, as with a fullscreen program's.
void markFullscreen(HWND hwnd, bool on) {
    void* made = nullptr; // COM is up: SDL's video needs it
    if (FAILED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskbarList2, &made))) return;
    auto* taskbar = static_cast<ITaskbarList2*>(made);
    if (SUCCEEDED(taskbar->HrInit())) taskbar->MarkFullscreenWindow(hwnd, on ? TRUE : FALSE);
    taskbar->Release();
}

LRESULT CALLBACK coveringProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, coveringProc, id);
    const LRESULT result = DefSubclassProc(hwnd, msg, wparam, lparam);
    if (msg == WM_STYLECHANGING && static_cast<int>(wparam) == GWL_STYLE) {
        reinterpret_cast<STYLESTRUCT*>(lparam)->styleNew &= ~static_cast<DWORD>(frameStyles);
    } else if (msg == WM_WINDOWPOSCHANGING && !IsIconic(hwnd)) {
        auto& pos = *reinterpret_cast<WINDOWPOS*>(lparam);
        if ((pos.flags & SWP_NOMOVE) != 0 && (pos.flags & SWP_NOSIZE) != 0) return result;
        RECT asked{};
        GetWindowRect(hwnd, &asked);
        if ((pos.flags & SWP_NOMOVE) == 0) OffsetRect(&asked, pos.x - asked.left, pos.y - asked.top);
        if ((pos.flags & SWP_NOSIZE) == 0) {
            asked.right = asked.left + pos.cx;
            asked.bottom = asked.top + pos.cy;
        }
        const RECT rect = coveringRect(MonitorFromRect(&asked, MONITOR_DEFAULTTONEAREST));
        if (IsRectEmpty(&rect)) return result;
        pos.x = rect.left;
        pos.y = rect.top;
        pos.cx = rect.right - rect.left;
        pos.cy = rect.bottom - rect.top;
        pos.flags &= ~static_cast<UINT>(SWP_NOMOVE | SWP_NOSIZE);
    } else if (msg == WM_DISPLAYCHANGE && !IsIconic(hwnd)) {
        place(hwnd, coveringRect(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST)), nullptr, SWP_NOZORDER);
    }
    return result;
}

} // namespace

struct WindowedFullscreen::State {
    HWND hwnd = nullptr;
    LONG style = 0;              ///< the window's, not maximized nor minimized
    RECT bounds{};               ///< where it was: a snapped window isn't at its placement's normal position
    WINDOWPLACEMENT placement{}; ///< the maximized window's, with the bounds a restore returns to
    bool maximized = false;
    SIZE frame{};                ///< what the frame adds to the content's size
    DWORD corners = 0;           ///< DWMWA_WINDOW_CORNER_PREFERENCE
};

void WindowedFullscreen::enter(SDL_Window* window, bool framed) {
    if (m_state) return;
    auto* hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!hwnd) return;
    const RECT covering = coveringRect(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST));
    if (IsRectEmpty(&covering)) {
        log::warn("fullscreen: the window's display isn't known");
        return;
    }
    auto state = std::make_unique<State>();
    state->hwnd = hwnd;
    state->style = GetWindowLongW(hwnd, GWL_STYLE) & ~static_cast<LONG>(WS_MAXIMIZE | WS_MINIMIZE);
    state->placement.length = sizeof state->placement;
    GetWindowPlacement(hwnd, &state->placement);
    const bool minimized = IsIconic(hwnd) != FALSE;
    if (minimized) {
        state->maximized = (state->placement.flags & WPF_RESTORETOMAXIMIZED) != 0;
        const POINT origin = placementOrigin(hwnd);
        state->bounds = state->placement.rcNormalPosition;
        OffsetRect(&state->bounds, origin.x, origin.y);
    } else {
        state->maximized = IsZoomed(hwnd) != FALSE;
        GetWindowRect(hwnd, &state->bounds);
    }
    if (framed) {
        RECT frame{};
        AdjustWindowRectExForDpi(&frame, static_cast<DWORD>(state->style), FALSE,
                                 static_cast<DWORD>(GetWindowLongW(hwnd, GWL_EXSTYLE)), GetDpiForWindow(hwnd));
        state->frame = {frame.right - frame.left, frame.bottom - frame.top};
    }
    DwmGetWindowAttribute(hwnd, cornerPreference, &state->corners, sizeof state->corners);
    if (!SetWindowSubclass(hwnd, coveringProc, subclassId, 0)) return;
    m_state = std::move(state);
    setDwm<BOOL>(hwnd, transitionsForceDisabled, TRUE); // to and from maximized: at once
    setDwm<DWORD>(hwnd, cornerPreference, 1);           // DWMWCP_DONOTROUND
    setDwm<DWORD>(hwnd, borderColor, 0xFFFFFFFE);       // DWMWA_COLOR_NONE
    setStyle(hwnd, m_state->style);                     // coveringProc takes the frame off
    if (minimized)
        placeMinimized(hwnd, m_state->placement, false); // coveringProc has it cover the display once it's back
    else
        place(hwnd, covering, HWND_TOP, SWP_FRAMECHANGED);
    markFullscreen(hwnd, true);
}

void WindowedFullscreen::leave() {
    if (!m_state) return;
    const std::unique_ptr<State> was = std::move(m_state);
    HWND hwnd = was->hwnd;
    markFullscreen(hwnd, false);
    RemoveWindowSubclass(hwnd, coveringProc, subclassId);
    setDwm<DWORD>(hwnd, cornerPreference, was->corners);
    setDwm<DWORD>(hwnd, borderColor, 0xFFFFFFFF); // DWMWA_COLOR_DEFAULT
    setStyle(hwnd, was->style); // the frame, and what else SDL had set
    if (IsIconic(hwnd)) {
        if (!was->maximized) {
            const POINT origin = placementOrigin(hwnd);
            was->placement.rcNormalPosition = was->bounds;
            OffsetRect(&was->placement.rcNormalPosition, -origin.x, -origin.y);
        }
        placeMinimized(hwnd, was->placement, was->maximized);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | quietly);
    } else if (was->maximized) {
        was->placement.showCmd = SW_SHOWMAXIMIZED;
        SetWindowPlacement(hwnd, &was->placement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | quietly);
    } else {
        place(hwnd, was->bounds, nullptr, SWP_FRAMECHANGED | SWP_NOZORDER);
    }
    setDwm<BOOL>(hwnd, transitionsForceDisabled, FALSE);
}

void WindowedFullscreen::leaveMaximized() {
    if (m_state) m_state->maximized = true;
}

void WindowedFullscreen::setSize(int width, int height) {
    if (!m_state) return;
    for (RECT* rect : {&m_state->bounds, &m_state->placement.rcNormalPosition}) {
        rect->right = rect->left + width + m_state->frame.cx;
        rect->bottom = rect->top + height + m_state->frame.cy;
    }
}

void WindowedFullscreen::forget() {
    if (m_state) RemoveWindowSubclass(m_state->hwnd, coveringProc, subclassId);
    m_state.reset();
}

#else

struct WindowedFullscreen::State {};
void WindowedFullscreen::enter(SDL_Window*, bool) {}
void WindowedFullscreen::leave() {}
void WindowedFullscreen::leaveMaximized() {}
void WindowedFullscreen::setSize(int, int) {}
void WindowedFullscreen::forget() {}

#endif

WindowedFullscreen::WindowedFullscreen() = default;
WindowedFullscreen::~WindowedFullscreen() = default;
bool WindowedFullscreen::on() const { return m_state != nullptr; }

} // namespace imlui::platform
