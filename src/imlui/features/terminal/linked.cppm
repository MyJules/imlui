// The terminal feature as the programs that link it see it (linkedBackends(), imlui.features.linked).
export module imlui.features.terminal.linked;

import std;

import imlui.platform.window;
import imlui.features.terminal.window;

export namespace imlui::terminal {

inline constexpr imlui::platform::Backend linkedBackend{
    .name = "terminal",
    .makeWindow = [] -> std::unique_ptr<imlui::platform::Window> { return std::make_unique<TerminalWindow>(); },
    .design = "terminal"};

} // namespace imlui::terminal
