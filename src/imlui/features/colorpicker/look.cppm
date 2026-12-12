// The colorpicker feature's skin interface (docs/extending.md, "Feature looks"): what a skin implements to draw the
// color field its own way, ColorFieldLook, a FeatureLook (imlui.features.linked). The skins imlui ships have one each
// (looks/material.cppm, looks/fluent.cppm, linked when a program has both the color picker and that skin); a skin
// without one draws with its base's (imlui_skin(<name> BASE <base>)), else with the neutral look
// (imlui.features.colorpicker.neutral). The picker in the popup (ImGui's, with a hex box under it) is shared by every
// look: widgets::colorPickerBody() (imlui.widgets.color_field).
export module imlui.features.colorpicker.look;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.features.linked;
import imlui.skin;

export namespace imlui::colorpicker {

/// The feature's name, what FEATURES takes and what its looks are registered under.
inline constexpr std::string_view featureName = "colorpicker";

/// How a skin draws a color field.
class ColorFieldLook : public FeatureLook {
public:
    /// A field that shows `*c` (a swatch and its hex value) with `label`, `width` wide (resolved like
    /// layout::itemWidth()), as one ImGui item of colorFieldSize(); clicked, it opens a picker popup that edits `*c`
    /// (its alpha too with `alpha`). Returns whether `*c` changed.
    virtual bool colorField(const char* id, Color* c, std::string_view label, bool alpha, float width,
                            const FieldOptions& field) const = 0;
    [[nodiscard]] virtual ImVec2 colorFieldSize(Color c, std::string_view label, float width,
                                                const FieldOptions& field) const = 0;
    /// How far colorField() may draw past its item rect (Skin::drawOutset()'s, for the skin test kit). Default: the
    /// active skin's for a text field (a floating label, the focus indicator).
    [[nodiscard]] virtual Outset drawOutset() const;
};

} // namespace imlui::colorpicker

module :private;

namespace imlui::colorpicker {

Outset ColorFieldLook::drawOutset() const { return skin().drawOutset(ControlKind::TextField); }

} // namespace imlui::colorpicker
