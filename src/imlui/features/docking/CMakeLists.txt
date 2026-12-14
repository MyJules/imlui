# The docking feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here: the
# DockSpace element, the named areas and layouts, the dock look's pass, a Window's docking, the dock look interface, the
# neutral look) and linked.cpp, linked by a program that names `docking` in its FEATURES. CONTROLS: the dock areas are
# drawn by a look, so its tests run the skin test kit too. NAMES: its Lua name, an "isn't linked" error elsewhere.
imlui_feature(docking CONTROLS DESCRIPTION "the DockSpace element: Windows docked into areas and tabs, saved layouts"
              NAMES DockSpace)

# Its looks for the skins imlui ships (looks/<skin>.cppm), each linked into a program that has both the docking and that
# skin, or a skin built on it (imlui_skin's BASE).
imlui_feature_look(docking material)
imlui_feature_look(docking fluent)
imlui_feature_look(docking terminal)
