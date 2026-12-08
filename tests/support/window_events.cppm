// The text input of a platform::Window under test, as SDL has it and as ImGui tells it. Test-only (built into
// imlui_tests). One window open at a time.
module;

#include <SDL3/SDL.h>

#include "imgui.h"

export module imlui.test.window_events;

export namespace imlui::test {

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
