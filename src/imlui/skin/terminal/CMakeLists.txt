# The terminal skin, an add-on (cmake/ImluiSkins.cmake, imlui_skin()): the controls in character cells, for the terminal
# backend (src/imlui/features/terminal/). What it doesn't draw itself is Material's, whose icon names it takes.
imlui_skin(terminal ICONS material BASE material)
