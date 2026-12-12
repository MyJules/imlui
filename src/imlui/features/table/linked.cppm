// The table feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_table, named by imlui_add_app's FEATURES or imlui_set_features: `table`) lists in its generated
// linkedFeatures(): the Table and TreeNode elements registered with the program's types, the DSL's `Table` and
// `TreeNode` (its Lua part) and its control for the skin test kit. Its looks for the skins (looks/<skin>.cppm) are
// targets of their own, linked when a program has both (imlui_feature_look). Declarations only: linked.cpp defines them
// in the target that holds the feature's files, as a skin's linked.cpp does.
export module imlui.features.table.linked;

import std;

import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

export namespace imlui::table {

/// Registers Table and TreeNode.
void registerTypes(TypeRegistry& types);
/// A small table (a header, a sorted header, cells and a selected row's), for the skin test kit.
[[nodiscard]] std::span<const FeatureControl> controls();
/// The feature's files: its Lua part (imlui:/imlui/_features/table.lua) and its editor definitions
/// (imlui:/definitions/features/table.lua), from resources.lua.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// The table in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "table",
    .permissions = {}, // none: a table asks the OS for nothing
    .packages = &packages,
    .mount = &mount,
    .registerTypes = &registerTypes,
    .controls = &controls,
    .sampleElements = R"(Table { id = "k_Table", height = 120, sortable = true, )"
                      R"(columns = { "Name", { title = "Size", key = "size", align = "end" } }, )"
                      R"(rows = { { "a", size = 1 }, { "b", size = 2 } } },)"
                      R"(TreeNode { id = "k_TreeNode", text = "Node", Text { text = "Leaf" } },)",
};

} // namespace imlui::table
