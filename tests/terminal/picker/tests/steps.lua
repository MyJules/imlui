-- What the picker's tests share: a tree of files, and what the picker shows.
local steps = {}

-- The picker itself, as in an app: the runner's stand-in would show nothing.
native.injectFileDialogs(false)

--- A row of the picker's list, by its text.
function steps.row(text) return { type = "ListItem", text = text } end
--- A button of the picker's or of its question's (the app has some with the same text).
function steps.button(text) return { type = "Button", text = text, within = { type = "Dialog", has = { type = "ListView" } } } end

--- Writes `text` over what a field has. (On its first row: a field's message below it isn't the field.)
function steps.fill(t, field, text)
    t:click(field, { x = 20, y = 8 })
    t:press("Ctrl+A")
    t:type(text)
end

--- Folders, then files, in the picker's order.
function steps.makeFiles()
    files:write("albums/summer.jpg", 10)
    files:write("docs/letter.txt", 2100)
    files:folder("docs/drafts")
    files:folder("empty")
    files:write("backup.tar.gz", 5 * 1024 * 1024)
    files:write("notes.txt", 3)
    files:write("photo2.JPG", 2048)
    files:write("photo10.jpg", 900)
    files:write(".secret.jpg", 1)
    files:hide(".secret.jpg")
    s.folder = files:path("")
end

--- The texts of the rows in view.
function steps.rows(t)
    local texts, list = {}, t:rect({ type = "ListView" })
    for _, row in ipairs(t:findAll { type = "ListItem" }) do
        local rect = rectOf(row)
        if rect and rect.y >= list.y and rect.y + rect.height <= list.y + list.height then texts[#texts + 1] = t:prop(row, "text") end
    end
    return texts
end

--- Waits until the current row is `text`.
function steps.at(t, text)
    local now
    local ok = pcall(t.waitUntil, t, function()
        now = nil
        for _, row in ipairs(t:findAll { type = "ListItem" }) do
            if t:prop(row, "selected") then now = t:prop(row, "text") end
        end
        return now == text
    end)
    if not ok then t:fail(("the current row is %s, not %s:\n%s"):format(now, text, t:screen())) end
end

--- Waits until the screen shows `text`: a message about a typed path, which comes once the path was looked at, in the
--- background.
function steps.says(t, text)
    local ok = pcall(t.waitUntil, t, function() return t:screen():find(text, 1, true) end)
    if not ok then t:fail(("the screen doesn't say %q:\n%s"):format(text, t:screen())) end
end

--- Waits for the question whether to replace a file, which comes once the name was looked at, in the background, and
--- for it to be in its place: a click in the frame it opens in would miss its buttons.
function steps.asked(t)
    expect(steps.button "Replace"):visible()
    t:frames(2)
end

--- Waits until the app has the answer, which closed the picker. The paths are the tree's, one a line.
function steps.answered(t, ...)
    local paths = {}
    for i, name in ipairs { ... } do paths[i] = files:path(name) end
    t:waitUntil(function() return s.answer ~= "asking" end)
    expect(s.answer):eq(table.concat(paths, "\n"))
    expect(steps.button "Cancel"):hidden()
end

--- Waits for the picker to be gone without an answer.
function steps.cancelled(t)
    t:waitUntil(function() return s.answer ~= "asking" end)
    expect(s.answer):eq("cancelled")
    expect(steps.button "Cancel"):hidden()
end

return steps
