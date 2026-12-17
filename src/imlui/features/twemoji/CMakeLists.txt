# The twemoji feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): Twemoji, a color emoji font (CC BY 4.0),
# drawn for emoji before the system's, so they look the same on every platform. Its files (resources.lua: the font and
# its license) and linked.cpp, linked by a program that names `twemoji` in its FEATURES. ONLY_IN gui: a terminal draws
# emoji with its own font, so a program shown only in one would carry the font for nothing.
imlui_feature(twemoji ONLY_IN gui
              DESCRIPTION "color emoji that look the same on every platform (Twemoji, CC BY 4.0: credit it)")
