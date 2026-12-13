// The window feature as the programs that link it see it (linkedBackends(), imlui.features.linked): an OS window with a GPU renderer.
export module imlui.features.window.linked;

import std;

import imlui.platform.sdl_window;
import imlui.platform.window;

export namespace imlui::window {

inline constexpr platform::Backend linkedBackend{
    .name = "window",
    .makeWindow = [] -> std::unique_ptr<platform::Window> { return std::make_unique<platform::SdlWindow>(); }};

} // namespace imlui::window
