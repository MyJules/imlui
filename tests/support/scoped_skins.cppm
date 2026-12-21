// ScopedSkins: puts the skin registry back as it was for the next test. The registry is the process's: a skin a test
// registers (registerSkin()) and a Lua design its script registers (registerDesign()) stay for every test after it in
// the same run, unless one of these removes them. Test-only.
export module imlui.test.scoped_skins;

import std;

import imlui.lua.design_table;
import imlui.skin.registry;
import imlui.theme.theme;

export namespace imlui::test {

/// Remembers the registered skins and Lua designs at construction. At destruction it clears the Lua designs registered
/// since (when there were none before), then removes every skin registered since and the design registered under its
/// name (registerSkin(name, design, factory)'s). A fixture's first member, so it is made before the fixture registers
/// anything and destroyed after the fixture's destructor reset the theme.
class ScopedSkins {
public:
    ScopedSkins();
    ~ScopedSkins();
    ScopedSkins(const ScopedSkins&) = delete;
    ScopedSkins& operator=(const ScopedSkins&) = delete;
    ScopedSkins(ScopedSkins&&) = delete;
    ScopedSkins& operator=(ScopedSkins&&) = delete;

private:
    std::vector<std::string> m_skins;
    bool m_hadLuaDesigns = false;
};

} // namespace imlui::test

module :private;

namespace imlui::test {

ScopedSkins::ScopedSkins() : m_skins{skinNames()}, m_hadLuaDesigns{!luaui::luaDesignNames().empty()} {}

ScopedSkins::~ScopedSkins() {
    // The aliases first: unregisterSkin() keeps a skin a design alias still draws with.
    if (!m_hadLuaDesigns) luaui::clearLuaDesigns();
    for (const std::string& name : skinNames()) {
        if (std::ranges::contains(m_skins, name)) continue;
        (void)unregisterSkin(name);
        (void)unregisterDesign(name);
    }
}

} // namespace imlui::test
