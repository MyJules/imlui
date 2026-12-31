// Events for a platform::Window under test, as SDL would queue them for the app's window: through SDL's queue, so the
// window takes them from its event poll; and its text input. Test-only (built into imlui_tests). One window open at a
// time.
module;

#include <SDL3/SDL.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h> // PostMessageW: a message for the next poll
#endif

#include "imgui.h"

export module imlui.test.window_events;

export namespace imlui::test {

/// The left mouse button, at (x, y) in the window.
void pushMouseButton(bool down, float x, float y);
/// The A key.
void pushKeyA(bool down);
/// SDL's word that the window's OpenGL context was made again, as SDL sends it on Android when an app comes back.
void pushContextReset();

/// Shows or hides the window, as an app that goes to the tray and comes back does.
void setWindowShown(bool shown);
/// Has the next event poll resize the window `steps` times from inside it, 8 pixels wider each, as the OS's modal loop
/// of a live resize does: each step's events reach the window's event watch while it polls. Windows only (SDL's
/// message hook): false elsewhere, and nothing done.
bool resizeInNextPoll(int steps);

/// Starts SDL's text input on the window, as a field being edited does while the window has the focus.
void startTextInput();
[[nodiscard]] bool textInputActive();

/// What ImGui told the platform about the text input.
struct TextInputCalls {
    int calls = 0;
    bool wanted = false; ///< the last call: a field wants it
};
/// Takes ImGui's IME callback over from the window's and counts from zero; textInputCalls() has what came since.
void watchTextInput();
[[nodiscard]] TextInputCalls textInputCalls();

} // namespace imlui::test

module :private;

namespace imlui::test {

namespace {

SDL_Window* appWindow() {
    SDL_Window** windows = SDL_GetWindows(nullptr);
    SDL_Window* first = windows ? windows[0] : nullptr;
    SDL_free(static_cast<void*>(windows));
    return first;
}

TextInputCalls textInput;

#if defined(_WIN32)
int resizeSteps = 0; ///< resizeInNextPoll()'s, until the hook took them

bool resizeFromMessageHook(void*, MSG*) {
    SDL_Window* window = appWindow();
    for (; resizeSteps > 0; --resizeSteps) {
        int w = 0, h = 0;
        SDL_GetWindowSize(window, &w, &h);
        SDL_SetWindowSize(window, w + 8, h);
    }
    SDL_SetWindowsMessageHook(nullptr, nullptr);
    return true;
}
#endif

} // namespace

void pushMouseButton(bool down, float x, float y) {
    const SDL_WindowID window = SDL_GetWindowID(appWindow());
    SDL_Event motion{};
    motion.type = SDL_EVENT_MOUSE_MOTION;
    motion.motion.windowID = window;
    motion.motion.x = x;
    motion.motion.y = y;
    SDL_PushEvent(&motion);
    SDL_Event button{};
    button.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    button.button.windowID = window;
    button.button.button = SDL_BUTTON_LEFT;
    button.button.down = down;
    button.button.x = x;
    button.button.y = y;
    SDL_PushEvent(&button);
}

void pushKeyA(bool down) {
    SDL_Event key{};
    key.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    key.key.windowID = SDL_GetWindowID(appWindow());
    key.key.scancode = SDL_SCANCODE_A;
    key.key.key = SDLK_A;
    key.key.down = down;
    SDL_PushEvent(&key);
}

void pushContextReset() {
    SDL_Event reset{};
    reset.type = SDL_EVENT_RENDER_DEVICE_RESET;
    reset.render.windowID = SDL_GetWindowID(appWindow());
    SDL_PushEvent(&reset);
}

void setWindowShown(bool shown) {
    if (shown)
        SDL_ShowWindow(appWindow());
    else
        SDL_HideWindow(appWindow());
}

bool resizeInNextPoll([[maybe_unused]] int steps) {
#if defined(_WIN32)
    auto* hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(appWindow()), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    // Hooked once the message is on its way: a message that couldn't be posted leaves no hook for another window.
    if (!hwnd || PostMessageW(hwnd, WM_NULL, 0, 0) == 0) return false;
    resizeSteps = steps;
    SDL_SetWindowsMessageHook(resizeFromMessageHook, nullptr);
    return true;
#else
    return false;
#endif
}

void startTextInput() { SDL_StartTextInput(appWindow()); }
bool textInputActive() { return SDL_TextInputActive(appWindow()); }

void watchTextInput() {
    textInput = {};
    ImGui::GetPlatformIO().Platform_SetImeDataFn = [](ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData* data) {
        ++textInput.calls;
        textInput.wanted = data->WantVisible;
    };
}
TextInputCalls textInputCalls() { return textInput; }

} // namespace imlui::test
