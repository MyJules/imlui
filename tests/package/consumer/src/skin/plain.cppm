// The consumer's own skin, added with the one-line form an app uses (imlui_skin(plain DIR src/skin ...) in the
// consumer's CMakeLists.txt): the module imlui.skin.plain.linked and the entry imlui::plain::linkedSkin, which the
// helper infers from the name. It derives from MaterialSkin (linking imlui::skin_material) and keeps Material's design
// under its own name.
export module imlui.skin.plain.linked;

import std;
import imlui;
import imlui.skin.material;

export namespace imlui::plain {

/// Material's controls, under the name "plain".
class PlainSkin final : public MaterialSkin {
public:
    [[nodiscard]] std::string_view name() const override { return "plain"; }
};

/// Registers PlainSkin with Material's design under "plain".
void addSkin();

/// The skin in a program's list of linked skins (no files of its own: no resources.lua in its folder).
inline constexpr LinkedSkin linkedSkin{.name = "plain", .add = &addSkin};

} // namespace imlui::plain

module :private;

namespace imlui::plain {

void addSkin() {
    registerSkin("plain", material::design(), [] { return std::make_unique<PlainSkin>(); });
}

} // namespace imlui::plain
