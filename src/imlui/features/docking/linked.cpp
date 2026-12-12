// The definitions of imlui.features.docking.linked. Compiled into the target that holds the feature's files
// (imlui_feature_docking in the build tree, imlui_feature_docking_files_install for an install), not with the modules,
// as a skin's linked.cpp is. Module-only translation unit.
module imlui.features.docking.linked;

import std;

import imgui;
import imlui.embedded.imlui_feature_docking;
import imlui.features.docking.dock_space;
import imlui.features.docking.look;
import imlui.features.docking.neutral;
import imlui.features.docking.window_dock;
import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;
import imlui.ui.window_docking;

namespace imlui::docking {

namespace {

/// The kit's dock tabs: one in each of the 32 combinations of selected, hovered, pressed, focused and a close button
/// (hovered and pressed with the tab), a long label cut on every fifth, in a 4 x 8 grid; then one item over them all.
void drawKitTabs(const FeatureControlArgs& a) {
    constexpr float w = 140.0f, h = 32.0f, gap = 4.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const DockLook& look = dockLook();
    ImGui::PushID(a.label); // the tabs' animation keys: the kit's own, not another control's
    ImGui::PushID("dockTabs");
    for (int state = 0; state < 32; ++state) {
        const ImVec2 at{p.x + static_cast<float>(state % 4) * (w + gap),
                        p.y + static_cast<float>(state / 4) * (h + gap)};
        DockTab tab;
        tab.id = ImGui::GetID(state);
        tab.min = at;
        tab.max = {at.x + w, at.y + h};
        tab.label = state % 5 == 4 ? std::string_view{a.label} : std::string_view{"Tab"};
        tab.labelMin = at.x + 8.0f;
        tab.labelMax = at.x + 112.0f;
        tab.selected = (state & 1) != 0;
        tab.hovered = (state & 2) != 0;
        tab.pressed = (state & 4) != 0;
        tab.focused = (state & 8) != 0;
        tab.closeButton = (state & 16) != 0;
        tab.closeHovered = tab.closeButton && tab.hovered;
        tab.closePressed = tab.closeButton && tab.pressed;
        tab.closeMin = {at.x + 116.0f, at.y + 8.0f};
        tab.closeMax = {at.x + 132.0f, at.y + 24.0f};
        look.tab(dl, tab);
    }
    ImGui::PopID();
    ImGui::PopID();
    ImGui::Dummy({4.0f * (w + gap), 8.0f * (h + gap)});
}

/// The kit's floating group frame (its outline or shadow) around a 160 x 120 rect, one item with room for a shadow
/// around it (a floating group's lies outside its rect, on what is under it).
void drawKitFrame(const FeatureControlArgs&) {
    constexpr float room = 64.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    dockLook().floatingFrame(ImGui::GetWindowDrawList(), {p.x + room, p.y + room},
                             {p.x + room + 160.0f, p.y + room + 120.0f}, 8.0f);
    ImGui::Dummy({160.0f + 2.0f * room, 120.0f + 2.0f * room});
}

constexpr std::array<FeatureControl, 2> dockKitControls{{
    {.name = "dock tabs", .draw = &drawKitTabs},
    {.name = "dock floating frame", .draw = &drawKitFrame},
}};

} // namespace

void registerTypes(TypeRegistry& types) {
    types.registerType<DockSpace>("DockSpace");
    window_docking::setFactory(&makeWindowDock);
}

std::span<const FeatureControl> controls() { return dockKitControls; }

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_docking::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_docking::mount(resources); }

} // namespace imlui::docking
