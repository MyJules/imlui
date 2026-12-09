// Events for a platform::Window under test, as SDL would queue them for the app's window: through SDL's queue, so the
// window takes them from its event poll; and its text input. Test-only (built into imlui_tests). One window open at a
// time.
module;

#include <SDL3/SDL.h>

#include "imgui.h"

export module imlui.test.window_events;

export namespace imlui::test {

/// The left mouse button, at (x, y) in the window.
void pushMouseButton(bool down, float x, float y);
/// The A key.
void pushKeyA(bool down);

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
