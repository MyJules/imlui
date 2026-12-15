# The keyhints feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here: the
# KeyHints element, the ordering and fitting of its hints, the look interface, the keycaps the window looks share, the
# neutral look), its files (resources.lua: its Lua part and editor definitions) and linked.cpp, linked by a program
# that names `keyhints` in its FEATURES. CONTROLS: KeyHints is drawn by a look, so its tests run the skin test kit too.
# NAMES: its Lua name, an "isn't linked" error elsewhere.
imlui_feature(keyhints CONTROLS DESCRIPTION "the KeyHints element: the keys that work now and what they do"
              NAMES KeyHints)

# Its looks for the skins imlui ships (looks/<skin>.cppm), each linked into a program that has both the key hints and
# that skin, or a skin built on it (imlui_skin's BASE).
imlui_feature_look(keyhints material)
imlui_feature_look(keyhints fluent)
imlui_feature_look(keyhints terminal)
