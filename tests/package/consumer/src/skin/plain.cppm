// The consumer's own skin, added with the one-line form an app uses (imlui_skin(plain DIR src/skin ...) in the
// consumer's CMakeLists.txt): the module plain.skin and the entry plain::linkedSkin, which the helper infers from the
// name for an app's skin. It derives from MaterialSkin (linking imlui::skin_material) and keeps Material's design
// under its own name.
export module plain.skin;

import std;
import imlui;
import imlui.skin.material;

export namespace plain {

/// Material's controls, under the name "plain".
class PlainSkin final : public imlui::MaterialSkin {
public:
    [[nodiscard]] std::string_view name() const override { return "plain"; }
};

/// Registers PlainSkin with Material's design under "plain".
void addSkin();

/// The skin in a program's list of linked skins (no files of its own: no resources.lua in its folder).
inline constexpr imlui::LinkedSkin linkedSkin{.name = "plain", .add = &addSkin};

} // namespace plain

module :private;

namespace plain {

void addSkin() {
    imlui::registerSkin("plain", imlui::material::design(), [] { return std::make_unique<PlainSkin>(); });
}

} // namespace plain
