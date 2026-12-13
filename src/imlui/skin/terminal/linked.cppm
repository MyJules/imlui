// The terminal skin as an add-on (imlui.skin.linked): what a program whose SKINS name `terminal` lists in its generated
// linkedSkins(). It has no files: a terminal draws with its own font.
export module imlui.skin.terminal.linked;

import std;

import imlui.skin.base;
import imlui.skin.linked;
import imlui.skin.registry;
import imlui.skin.terminal.terminal_skin;

export namespace imlui::terminal {

/// Registers TerminalSkin with design() under "terminal".
void addSkin();

inline constexpr LinkedSkin linkedSkin{.name = "terminal", .add = &addSkin};

} // namespace imlui::terminal

module :private;

namespace imlui::terminal {

void addSkin() {
    registerSkin("terminal", design(), [] { return std::make_unique<TerminalSkin>(); });
}

} // namespace imlui::terminal
