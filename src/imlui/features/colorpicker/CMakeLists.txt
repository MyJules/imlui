# The colorpicker feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here: the
# ColorPicker element, the color field look interface, the neutral look), its files (resources.lua: its Lua part and
# editor definitions) and linked.cpp, linked by a program that names `colorpicker` in its FEATURES. CONTROLS: the
# color field is drawn by a look, so its tests run the skin test kit too. NAMES: its Lua name, an "isn't linked" error
# elsewhere.
imlui_feature(colorpicker CONTROLS DESCRIPTION "the ColorPicker element: a color field with its picker" NAMES ColorPicker)

# Its looks for the skins imlui ships (looks/<skin>.cppm), each linked into a program that has both the color picker
# and that skin, or a skin built on it (imlui_skin's BASE).
imlui_feature_look(colorpicker material)
imlui_feature_look(colorpicker fluent)
imlui_feature_look(colorpicker terminal)
