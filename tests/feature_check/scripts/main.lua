-- DatePicker in a comment isn't a use
--[[ nor playSound(
   in a long comment ]]
local text = "DatePicker in a string isn't one" .. [[ nor notify ]]
local settings = { audio = true } -- a key, and another table's field below
print(settings.audio)
return Column {
    DatePicker { id = "start" },
    ui.Calendar { },
    Button { onClicked = function() playSound("click.wav") end },
    DatePicker { id = "end" },
}
