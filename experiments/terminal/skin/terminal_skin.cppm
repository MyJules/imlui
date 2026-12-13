// "terminal": the skin that measures and draws in character cells (../README.md, Rules).
export module terminal.skin;

import std;
import imgui;
import imlui;
import imlui.skin.material;

export namespace terminal {

class TerminalSkin final : public imlui::MaterialSkin {
public:
    [[nodiscard]] std::string_view name() const override { return "terminal"; }
};

/// The design registered as "terminal".
[[nodiscard]] imlui::Design design();
void addSkin();

inline constexpr imlui::LinkedSkin linkedSkin{.name = "terminal", .add = &addSkin};

} // namespace terminal

module :private;

namespace terminal {

using namespace imlui;

Design design() {
    Design d = material::design();
    d.label = "Terminal";
    d.spacing = 16.0f;
    for (TextStyleInfo& s : d.typeScale) s.size = s.lineHeight = 16.0f;
    return d;
}

void addSkin() {
    registerSkin("terminal", design(), [] { return std::make_unique<TerminalSkin>(); });
}

} // namespace terminal
