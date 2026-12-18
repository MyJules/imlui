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

test("Tab goes on after an Escape that closed nothing", function(t)
    t:frames(2)
    t:press("Tab", "Tab", "Escape", "Enter")
    t:frames(2)
    expect(s.answer):eq("nothing yet")
    t:press("Tab", "Tab", "Tab", "Enter")
    expect("browse"):visible()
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

test("the app's keys are quiet under the picker, but for those of scope app", function(t)
    local backs = 0
    local stop = onBack(function()
        backs = backs + 1
        return true
    end)
    local listen = {}
    for _, key in ipairs { "Q", "Space", "Enter", "Escape", "Backspace", "DownArrow" } do
        listen[#listen + 1] = { key = key, scope = "layer" }
    end
    listen[#listen + 1] = { key = "F8", scope = "app" } -- the picker's own F8 comes first
    listen[#listen + 1] = { key = "Ctrl+P", scope = "app" }
    s.listen, s.heard = listen, ""
    t:click("openSeveral")
    at(t, "    albums/")
    t:type("q")
    t:press("DownArrow", "Space", "F8", "F8", "Enter")
    at(t, "    drafts/")
    t:press("Backspace")
    at(t, "    docs/")
    expect(s.heard):eq("")
    t:press("Ctrl+P")
    t:frames(1)
    expect(s.heard):eq("Ctrl+P ")
    t:press("Escape")
    steps.cancelled(t)
    expect(s.heard):eq("Ctrl+P ")
    expect(backs):eq(0)
    t:press("DownArrow", "Escape") -- the app's again
    t:frames(1)
    expect(s.heard):contains("DownArrow")
    expect(s.heard):contains("Escape")
    stop()
    s.listen = {}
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
        local cells = ("%dx%d"):format(size[1], size[2])
        expect(ok.x + ok.width, cells):le(size[1] * 8)
        expect(ok.y + ok.height, cells):le(size[2] * 16)
        expect(ok.y, cells):gt(current.y)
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
