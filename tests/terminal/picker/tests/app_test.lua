-- The picker over the app that asked: its dialogs, its keys, its size, and its end.
local steps = require "steps"
local row, button, at = steps.row, steps.button, steps.at
steps.makeFiles()

test("from the app's Dialog, which stays and has the focus again", function(t)
    t:click("export")
    t:click("browse")
    at(t, "albums/")
    expect(t:screen()):contains("Where to?")
    t:press("Escape")
    steps.cancelled(t)
    expect("browse"):visible()
    expect(s.export):eq(true)
    t:frames(2)
    t:press("Enter") -- on the button that asked
    at(t, "albums/")
    t:press("DownArrow", "Enter")
    at(t, "drafts/")
    t:click(button "Choose")
    t:waitUntil(function() return s.where == files:path("docs") end)
    expect("browse"):visible()
    t:frames(2)
    t:press("Escape")
    expect("browse"):hidden()
end)

test("from a menu and from a sheet", function(t)
    t:click("more")
    t:click({ type = "MenuItem", text = "Import" })
    at(t, "albums/")
    t:press("End", "Enter")
    steps.answered(t, "photo10.jpg")
    t:click("openSheet")
    t:wait(500) -- it slides in
    t:click("fromSheet")
    at(t, "albums/")
    t:press("Escape")
    steps.cancelled(t)
    expect("fromSheet"):visible()
    expect(s.sheet):eq(true)
end)

test("the picker's keys don't reach the app, its others do", function(t)
    local presses = ""
    local function record(key)
        return function()
            presses = presses .. key .. " "
            return true
        end
    end
    for _, key in ipairs { "Q", "Space", "Enter", "Escape", "Backspace", "DownArrow", "F8", "Ctrl+P" } do
        shortcut(key, record(key))
    end
    onBack(record "back")
    t:click("openSeveral")
    at(t, "    albums/")
    t:type("q")
    t:press("DownArrow", "Space", "F8", "F8", "Enter")
    at(t, "    drafts/")
    t:press("Backspace")
    at(t, "    docs/")
    expect(presses):eq("")
    t:press("Ctrl+P")
    t:frames(1)
    expect(presses):eq("Ctrl+P ")
    t:press("Escape")
    steps.cancelled(t)
    expect(presses):eq("Ctrl+P ")
    t:press("DownArrow", "Escape") -- the app's again
    t:frames(1)
    expect(presses):contains("DownArrow")
    expect(presses):contains("Escape")
end)

test("a resize while it is open", function(t)
    t:click("openOne")
    at(t, "albums/")
    t:press("End")
    at(t, "photo10.jpg")
    for _, size in ipairs { { 40, 12 }, { 120, 40 }, { 30, 8 }, { 80, 24 } } do
        t:resize(size[1] * 8, size[2] * 16)
        t:frames(2)
        steps.at(t, "photo10.jpg")
        local current = t:rect(row "photo10.jpg")
        expect(current.y + current.height):le(size[2] * 16)
        local ok = t:rect(button "Open")
        expect(ok.x + ok.width, size[1]):le(size[1] * 8)
        expect(ok.y + ok.height, size[1]):le(size[2] * 16)
        expect(ok.y, size[1]):gt(current.y)
    end
    t:press("Enter")
    steps.answered(t, "photo10.jpg")
end)

test("a cancelled future takes it away, and the next one shows", function(t)
    t:click("openOne")
    at(t, "albums/")
    local first = picking
    first:cancel()
    expect(button "Cancel"):hidden()
    s.answer = "asking"
    t:click("openFolder")
    at(t, "albums/")
    expect(t:screen()):contains("Choose a folder")
    t:click(button "Choose")
    steps.answered(t, "")
end)

test("one right after the other", function(t)
    local answers = {}
    async(function()
        answers[1] = await(pickFile { folder = s.folder })
        answers[2] = await(pickFolder { folder = s.folder })
    end)()
    s.answer = "asking"
    at(t, "albums/")
    t:press("End", "Enter")
    expect(button "Choose"):visible()
    at(t, "albums/")
    t:press("Escape")
    expect(button "Cancel"):hidden()
    expect(#answers[1]):gt(5)
    expect(answers[2]):eq(nil)
end)

test("the last pick's folder opens next", function(t)
    t:click("openFolder")
    at(t, "albums/")
    t:press("DownArrow", "Enter")
    at(t, "drafts/")
    t:click(button "Choose")
    steps.answered(t, "docs")
    s.folder = nil
    ask(pickFile, {})
    at(t, "drafts/")
end)
