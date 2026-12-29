-- A UI script checked by lua-language-server with imlui's editor plugin (the lua_check target, lua_check_ids.cmake):
-- every diagnostic the server reports must be marked `-- expect: <code>` on its line, and every mark reported.
local Card = component(function(props, ids)
    return Column { Text { id = "cardTitle", text = props.title }, Text { text = ids.cardTitle.text } }
end)

Text { id = "title", text = "Hello",
    -- A common handler's `self` is the element's own type (ElementProps<Text>), so `text` is a field of it.
    onHoveredChanged = function(self, hovered)
        self.text = hovered and "Hi" or "Hello"
        print(self.nope) -- expect: undefined-field
    end,
    visible = function(self) return self.text ~= "" end,
}

-- Typed as the Text element (`wrap` is a boolean field of it), not just declared.
---@type number
local wrong = title.wrap -- expect: assign-type-mismatch

return Column {
    title,
    Shortcut { { "F11", "F" }, onActivated = print },
    Shortcut { "F5", onActivated = print },
    Shortcut { keys = { "Ctrl+Q", 5 } }, -- expect: assign-type-mismatch
    Card { id = "card", title = "x" },
    Button { text = "Go", onClicked = function() title.text = "clicked" end },
    Text { text = status.text },
    Text { text = cardTitle.text }, -- expect: undefined-global
    Text { text = missing.text }, -- expect: undefined-global
    Text { text = tostring(wrong) },
}
