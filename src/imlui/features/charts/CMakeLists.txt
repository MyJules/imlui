# The charts feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here: the
# Plot element, the chart look interface, the shared drawing, the neutral look), its files (resources.lua: its Lua part
# and editor definitions) and linked.cpp, linked by a program that names `charts` in its FEATURES. CONTROLS: Plot is
# drawn by a look, so its tests run the skin test kit too. NAMES: its Lua name, an "isn't linked" error elsewhere.
imlui_feature(charts CONTROLS DESCRIPTION "the Plot element: line and bar charts with a hover readout" NAMES Plot)

# Its looks for the skins imlui ships (looks/<skin>.cppm), each linked into a program that has both the charts and that
# skin, or a skin built on it (imlui_skin's BASE).
imlui_feature_look(charts material)
imlui_feature_look(charts fluent)
imlui_feature_look(charts terminal)
