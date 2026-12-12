# The markdown feature, an add-on (cmake/ImluiFeatures.cmake, imlui_feature()): inline Markdown for a Text's
# `format = "markdown"` (markdown.cppm), which the core reads through its hook (imlui.text.markdown_format) once
# linked.cppm sets it. No files and no Lua names of its own: a program without it reports the "isn't linked" error for
# the value (Text.format), not for a function.
imlui_feature(markdown DESCRIPTION "a Text's format = \"markdown\": bold, italic, code and links in a line of text")
