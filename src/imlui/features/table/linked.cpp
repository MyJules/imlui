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

/// The kit's table: two columns `width` wide (the available width when 0), a header (the second column sorted, its
/// arrow down when `on`) and two rows, the second in the selected row's colours.
void drawKitTable(const FeatureControlArgs& a) {
    const TableLook& look = tableLook();
    const TableChrome chrome = look.chrome();
    const float rowH = chrome.rowHeight > 0.0f ? chrome.rowHeight : chrome.headerHeight;
    const ImVec2 size{a.width, (chrome.headerHeight + 2.0f * rowH) + 4.0f};
    ImGui::PushID(a.label);
    if (ImGui::BeginTable("##kitTable", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchSame, size)) {
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("Size");
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers, chrome.headerHeight);
        ImGui::TableNextColumn();
        look.headerCell("Name", chrome.headerHeight, {});
        ImGui::TableNextColumn();
        look.headerCell("Size", chrome.headerHeight, {.align = 1.0f, .descending = a.on});
        for (int row = 0; row < 2; ++row) {
            const bool selected = row == 1;
            ImGui::TableNextRow(ImGuiTableRowFlags_None, rowH);
            if (selected) {
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::ColorConvertFloat4ToU32(chrome.header.vec4()));
            }
            const std::optional<Color> color = selected ? std::optional{chrome.selectedText} : std::nullopt;
            ImGui::TableNextColumn();
            look.cell(selected ? "beta" : "alpha", rowH, color, 0.0f);
            ImGui::TableNextColumn();
            look.cell(selected ? "2" : "1", rowH, color, 1.0f);
        }
        ImGui::EndTable();
    }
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
