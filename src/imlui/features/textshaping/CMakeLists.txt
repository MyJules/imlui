# The textshaping feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): shaping and bidi for displayed text
# (Arabic, Hebrew, Devanagari, joined emoji), which the core draws through its hook (imlui.text.shaping) once linked.cppm
# sets it. HarfBuzz and SheenBidi (external/CMakeLists.txt) are reached from here only. No files and no Lua names.
# ONLY_IN gui: a terminal draws characters in cells, with its own font.
imlui_feature(textshaping ONLY_IN gui
              DESCRIPTION "shaped text: Arabic, Hebrew and Devanagari, right-to-left lines, joined emoji (HarfBuzz, SheenBidi)"
              LINKS ext::harfbuzz ext::sheenbidi)
