// The definitions of imlui.features.keyhints.linked. Compiled into the target that holds the feature's files
// (imlui_feature_keyhints in the build tree, imlui_feature_keyhints_files_install for an install), not with the
// modules, as a skin's linked.cpp is. Module-only translation unit.
module imlui.features.keyhints.linked;

import std;

import imgui;
import imlui.embedded.imlui_feature_keyhints;
import imlui.features.keyhints.key_hints;
import imlui.features.keyhints.look;
import imlui.features.keyhints.neutral;
import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

namespace imlui::keyhints {

namespace {

/// The kit's line: two hints, one of a chord of two keys.
std::array<KeyHint, 2> kitHints() {
    return {{{.keys = {{.label = "Ctrl+S", .parts = {"Ctrl", "S"}}}, .text = "save"},
             {.keys = {{.label = "Esc", .parts = {"Esc"}}}, .text = "close"}}};
}

/// Each hint's width with `look`.
std::array<float, 2> kitWidths(const KeyHintsLook& look, const std::array<KeyHint, 2>& hints) {
    const KeyHintsMetrics m = look.metrics();
    std::array<float, 2> out{};
    for (std::size_t i = 0; i < hints.size(); ++i)
        out[i] = m.padX + look.keysWidth(hints[i]) + m.keyGap + look.textWidth(hints[i].text) + m.padX;
    return out;
}

ImVec2 kitSize() {
    const KeyHintsLook& look = keyHintsLook();
    const std::array<float, 2> w = kitWidths(look, kitHints());
    return {w[0] + w[1], look.metrics().rowHeight};
}

/// The line as one item of kitSize(); `on` draws its first hint pressed.
void kitDraw(const FeatureControlArgs& a) {
    const KeyHintsLook& look = keyHintsLook();
    const KeyHintsMetrics m = look.metrics();
    const std::array<KeyHint, 2> hints = kitHints();
    const std::array<float, 2> w = kitWidths(look, hints);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    float x = origin.x;
    for (std::size_t i = 0; i < hints.size(); ++i) {
        const float textX = m.padX + look.keysWidth(hints[i]) + m.keyGap;
        look.draw(ImGui::GetWindowDrawList(), {x, origin.y}, {x + w[i], origin.y + m.rowHeight}, textX, hints[i],
                  {.hovered = false, .pressed = a.on && i == 0, .disabled = false});
        x += w[i];
    }
    ImGui::Dummy(kitSize());
}

constexpr std::array<FeatureControl, 1> keyHintsKitControls{{
    {.name = "line", .draw = &kitDraw, .size = [](const FeatureControlArgs&) { return kitSize(); }, .outset = nullptr},
}};

} // namespace

void registerTypes(TypeRegistry& types) { types.registerType<KeyHints>("KeyHints"); }

std::span<const FeatureControl> controls() { return keyHintsKitControls; }

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_keyhints::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_keyhints::mount(resources); }

} // namespace imlui::keyhints
