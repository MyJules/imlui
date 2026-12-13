# The calendar feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): its modules (every *.cppm here: the
# Calendar, DatePicker and TimePicker elements and their shared parts, the calendar look interface, the neutral look),
# its files (resources.lua: its Lua part and editor definitions) and linked.cpp, linked by a program that names
# `calendar` in its FEATURES. The date model (imlui.calendar, Lua's dateLocale()) stays in the core. CONTROLS: the
# calendar is drawn by a look, so its tests run the skin test kit too. NAMES: its Lua names, an "isn't linked" error
# elsewhere.
imlui_feature(calendar CONTROLS DESCRIPTION "the Calendar, DatePicker and TimePicker elements: picking dates and times"
               NAMES DatePicker Calendar TimePicker)

# Its looks for the skins imlui ships (looks/<skin>.cppm), each linked into a program that has both the calendar and
# that skin, or a skin built on it (imlui_skin's BASE).
imlui_feature_look(calendar material)
imlui_feature_look(calendar fluent)
imlui_feature_look(calendar terminal)
