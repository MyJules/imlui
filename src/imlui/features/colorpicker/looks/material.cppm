// Material's color field look (imlui_feature_look(colorpicker material)): linked into a program that has both the
// color picker and the Material skin, or a skin built on it (BASE material). Material's outlined field with a 40dp
// swatch, the hex value and a palette icon, opening the picker in a surfaceContainerHigh popup (md::colorField:
// imlui.skin.material.color_field), drawn with the active MaterialSkin's tokens and look (a subclass's included), else
// with the theme's Material ones; the picker's hex box is the active skin's text field.
export module imlui.features.colorpicker.looks.material;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.features.colorpicker.look;
import imlui.features.linked;
import imlui.skin;
import imlui.skin.material;

export namespace imlui::colorpicker {

/// Material's color field (see above).
class MaterialColorFieldLook : public ColorFieldLook {
public:
    bool colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                    const FieldOptions& field) const override;
    [[nodiscard]] ImVec2 colorFieldSize(Color c, std::string_view label, float width,
                                        const FieldOptions& field) const override;
};

} // namespace imlui::colorpicker

export namespace imlui::colorpicker::looks::material {

[[nodiscard]] std::unique_ptr<FeatureLook> make();

/// The look in a program's generated list of looks (linkedLooks()).
inline constexpr LinkedLook linkedLook{.feature = "colorpicker", .skin = "material", .make = &make};

} // namespace imlui::colorpicker::looks::material

module :private;

namespace imlui::colorpicker {

namespace {

/// Makes the active skin's Material tokens (a MaterialSkin's, its subclass's included; else the theme's) the ones the
/// md:: widgets draw with, for its duration.
class TokenScope {
public:
    TokenScope() {
        if (const auto* m = dynamic_cast<const MaterialSkin*>(&skin()))
            md::pushTokens(m->tokens(), m->look());
        else
            md::pushTokens(skin().tokens(), imlui::material::themeLook());
    }
    ~TokenScope() { md::popTokens(); }
    TokenScope(const TokenScope&) = delete;
    TokenScope& operator=(const TokenScope&) = delete;
};

/// Makes the active skin's text field the picker's hex box (md::NestedControls) for its duration.
class NestedScope final : public md::NestedControls {
public:
    NestedScope() { md::NestedControls::push(*this); }
    ~NestedScope() override { md::NestedControls::pop(); }
    NestedScope(const NestedScope&) = delete;
    NestedScope& operator=(const NestedScope&) = delete;
    NestedScope(NestedScope&&) = delete;
    NestedScope& operator=(NestedScope&&) = delete;

    TextFieldResult textField(const char* id, std::string& value, const TextFieldOptions& o) const override {
        return skin().textField(id, value, o);
    }
};

} // namespace

bool MaterialColorFieldLook::colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                                        const FieldOptions& field) const {
    const NestedScope nested;
    const TokenScope scope;
    return md::colorField(id, c, label, alpha, width, field);
}
ImVec2 MaterialColorFieldLook::colorFieldSize(Color c, std::string_view label, float width,
                                              const FieldOptions& field) const {
    const TokenScope scope;
    return md::colorFieldSize(c, label, width, field);
}

} // namespace imlui::colorpicker

namespace imlui::colorpicker::looks::material {

std::unique_ptr<FeatureLook> make() { return std::make_unique<MaterialColorFieldLook>(); }

} // namespace imlui::colorpicker::looks::material
