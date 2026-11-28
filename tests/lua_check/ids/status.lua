-- Another script of the same app (see main.lua): app-level ids are names in every script, scoped ones nowhere.
Text { id = "status", text = "ready" }
Repeater { model = { "a" }, delegate = function(item) return Text { id = "rowLabel", text = item } end }
print(title.text, card ~= nil)
print(rowLabel) -- expect: undefined-global
