// The terminal feature as the programs that link it see it (linkedBackends(), imlui.features.linked).
export module terminal.feature;

import std;

import imlui.platform.window;
import terminal.window;

export namespace terminal {

inline constexpr imlui::platform::Backend linkedBackend{
    .name = "terminal",
    .makeWindow = [] -> std::unique_ptr<imlui::platform::Window> { return std::make_unique<TerminalWindow>(); },
    .design = "terminal"};

} // namespace terminal
