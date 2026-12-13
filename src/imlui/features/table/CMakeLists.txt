# The table feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here: the Table
# and TreeNode elements, the sort keys, the cell text, the table look interface, the neutral look), its files
# (resources.lua: its Lua part and editor definitions) and linked.cpp, linked by a program that names `table` in its
# FEATURES. CONTROLS: Table is drawn by a look, so its tests run the skin test kit too. NAMES: its Lua names, an
# "isn't linked" error elsewhere.
imlui_feature(table CONTROLS DESCRIPTION "the Table and TreeNode elements: sortable tables of rows and trees"
               NAMES Table TreeNode)

# Its looks for the skins imlui ships (looks/<skin>.cppm), each linked into a program that has both the table and that
# skin, or a skin built on it (imlui_skin's BASE).
imlui_feature_look(table material)
imlui_feature_look(table fluent)
imlui_feature_look(table terminal)
