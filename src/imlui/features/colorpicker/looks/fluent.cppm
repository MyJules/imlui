// Fluent's color field look (imlui_feature_look(colorpicker fluent)): linked into a program that has both the color
// picker and the Fluent skin, or a skin built on it (BASE fluent). Fluent's input box with a swatch, the hex value and
// a chevron, opening the picker in a flyout (fluent::colorField: imlui.skin.fluent.inputs), drawn with the active
// FluentSkin's colors and tokens (a subclass's included), else with the theme's Fluent ones.
export module imlui.features.colorpicker.looks.fluent;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.features.colorpicker.look;
import imlui.features.linked;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.colors;
import imlui.skin.fluent.common;
import imlui.skin.fluent.inputs;

export namespace imlui::colorpicker {

/// Fluent 2's color field (see above).
class FluentColorFieldLook : public ColorFieldLook {
public:
    bool colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                    const FieldOptions& field) const override;
    [[nodiscard]] ImVec2 colorFieldSize(Color c, std::string_view label, float width,
                                        const FieldOptions& field) const override;
};

} // namespace imlui::colorpicker

export namespace imlui::colorpicker::looks::fluent {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "colorpicker", .skin = "fluent", .make = &make};

} // namespace imlui::colorpicker::looks::fluent

module :private;

namespace imlui::colorpicker {

namespace {

/// The active skin's Fluent look: a FluentSkin's (its subclass's colors and tokens), else the theme's Fluent ones (a
/// skin built on Fluent's looks that isn't a FluentSkin).
imlui::fluent::Look activeFluentLook() {
    if (const auto* fluentSkin = dynamic_cast<const FluentSkin*>(&skin())) return fluentSkin->look();
    return {imlui::fluent::themeTokens(), imlui::fluent::themeColors()};
}

} // namespace

bool FluentColorFieldLook::colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                                      const FieldOptions& field) const {
    return imlui::fluent::colorField(activeFluentLook(), id, c, label, alpha, width, field);
}
ImVec2 FluentColorFieldLook::colorFieldSize(Color c, std::string_view label, float width,
                                            const FieldOptions& field) const {
    return imlui::fluent::colorFieldSize(activeFluentLook(), c, label, width, field);
}

} // namespace imlui::colorpicker

namespace imlui::colorpicker::looks::fluent {

std::unique_ptr<FeatureLook> make() { return std::make_unique<FluentColorFieldLook>(); }

} // namespace imlui::colorpicker::looks::fluent
