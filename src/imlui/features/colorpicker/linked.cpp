// The definitions of imlui.features.colorpicker.linked. Compiled into the target that holds the feature's files
// (imlui_feature_colorpicker in the build tree, imlui_feature_colorpicker_files_install for an install), not with the
// modules, as a skin's linked.cpp is. Module-only translation unit.
module imlui.features.colorpicker.linked;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.embedded.imlui_feature_colorpicker;
import imlui.features.colorpicker.color_picker;
import imlui.features.colorpicker.look;
import imlui.features.colorpicker.neutral;
import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

namespace imlui::colorpicker {

namespace {

/// The kit's color; `on` has the alpha, the required mark and the label beside the field.
constexpr Color kitColor{0.2f, 0.4f, 0.6f, 1.0f};

std::string_view visible(const char* label) {
    const std::string_view l{label};
    return l.substr(0, l.find("##"));
}

FieldOptions kitField(const FeatureControlArgs& a) {
    FieldOptions f;
    f.required = a.on;
    f.labelPosition = a.on ? LabelPosition::Side : LabelPosition::Top;
    return f;
}

constexpr std::array<FeatureControl, 1> colorKitControls{{
    {.name = "field",
     .draw =
         [](const FeatureControlArgs& a) {
             Color c = kitColor;
             colorFieldLook().colorField("##color", &c, visible(a.label), a.on, a.width, kitField(a));
         },
     .size =
         [](const FeatureControlArgs& a) {
             return colorFieldLook().colorFieldSize(kitColor, visible(a.label), a.width, kitField(a));
         },
     .outset = [] { return colorFieldLook().drawOutset(); }},
}};

} // namespace

void registerTypes(TypeRegistry& types) { types.registerType<ColorPicker>("ColorPicker"); }

std::span<const FeatureControl> controls() { return colorKitControls; }

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_colorpicker::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_colorpicker::mount(resources); }

} // namespace imlui::colorpicker
