// The definitions of imlui.features.table.linked. Compiled into the target that holds the feature's files
// (imlui_feature_table in the build tree, imlui_feature_table_files_install for an install), not with the modules, as
// a skin's linked.cpp is. Module-only translation unit.
module imlui.features.table.linked;

import std;

import imgui;
import imlui.color;
import imlui.embedded.imlui_feature_table;
import imlui.features.linked;
import imlui.features.table.look;
import imlui.features.table.neutral;
import imlui.features.table.table;
import imlui.features.table.tree_node;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

namespace imlui::table {

namespace {

/// The kit's table cells, as a column of one group: a header cell and a sorted one (its arrow down when `on`), a body
/// cell, centered, and one in the selected row's text color at the end of the room. Outside an ImGui table, as the
/// looks draw them (a table's state would carry over from one kit run to the next); the group spans the room, which
/// the cells' text is placed across.
void drawKitTable(const FeatureControlArgs& a) {
    const TableLook& look = tableLook();
    const TableChrome chrome = look.chrome();
    const float rowH = chrome.rowHeight > 0.0f ? chrome.rowHeight : chrome.headerHeight;
    const float room = std::max(1.0f, ImGui::GetContentRegionAvail().x); // what the cells place their text across
    ImGui::PushID(a.label);
    ImGui::BeginGroup();
    look.headerCell("Name", chrome.headerHeight, {});
    look.headerCell("Size", chrome.headerHeight, {.align = 1.0f, .descending = a.on});
    look.cell("alpha", rowH, std::nullopt, 0.5f);
    look.cell("2", rowH, chrome.selectedText, 1.0f);
    ImGui::Dummy({room, 0.0f});
    ImGui::EndGroup();
    ImGui::PopID();
}

constexpr std::array<FeatureControl, 1> tableKitControls{{
    {.name = "table", .draw = &drawKitTable},
}};

} // namespace

void registerTypes(TypeRegistry& types) {
    types.registerType<Table>("Table");
    types.registerType<TreeNode>("TreeNode");
}

std::span<const FeatureControl> controls() { return tableKitControls; }

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_table::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_table::mount(resources); }

} // namespace imlui::table
