-- pickSaveFile and pickFolder in a terminal.
local steps = require "steps"
local row, button, at = steps.row, steps.button, steps.at
steps.makeFiles()
local name = { type = "TextField", index = 2 }

test("a new file: its name is typed, and nothing is made", function(t)
    t:click("saveAs")
    at(t, "albums/")
    t:type("report") -- over the name suggested
    expect(t:prop(name, "text")):eq("report")
    t:press("Enter")
    steps.answered(t, "report")
    expect(files:exists("report")):eq(false)
end)

test("a file that is there is asked about", function(t)
    local question = button "Replace"
    t:click("saveAs")
    at(t, "albums/")
    t:press("Enter")
    expect(question):visible()
    expect(t:screen()):contains("notes.txt is already in that folder.")
    t:press("Enter") -- on Cancel
    expect(question):hidden()
    expect(s.answer):eq("asking")
    t:frames(2)
    t:press("Enter") -- the name field again
    expect(question):visible()
    t:press("Escape")
    expect(question):hidden()
    expect(s.answer):eq("asking")
    t:click(button "Save")
    t:click(question)
    steps.answered(t, "notes.txt")
end)

test("a folder is chosen in the list, the name stays", function(t)
    t:click("saveAs")
    at(t, "albums/")
    t:press("Shift+Tab")
    t:press("DownArrow", "Enter")
    at(t, "drafts/")
    t:click(button "Save")
    steps.answered(t, "docs/notes.txt")
end)

test("a file in the list gives its name", function(t)
    t:click("saveAs")
    at(t, "albums/")
    t:click(row "photo2.JPG")
    expect(t:prop(name, "text")):eq("photo2.JPG")
    expect(s.answer):eq("asking")
    t:click(button "Save")
    t:click(button "Replace")
    steps.answered(t, "photo2.JPG")
end)

test("a name that can't be is told", function(t)
    t:click("saveAs")
    at(t, "albums/")
    steps.fill(t, name, "nowhere/report")
    t:press("Enter")
    t:frames(2)
    expect(t:screen()):contains("There is no folder nowhere")
    expect(s.answer):eq("asking")
    steps.fill(t, name, "docs") -- a folder: goes there
    t:press("Enter")
    at(t, "drafts/")
    steps.fill(t, name, "docs2/")
    t:press("Enter")
    t:frames(2)
    expect(t:screen()):contains("There is no folder docs2")
    steps.fill(t, name, "x")
    t:press("Backspace")
    expect(t:prop(button "Save", "enabled")):eq(false)
    t:press("Enter")
    t:frames(2)
    expect(s.answer):eq("asking")
end)

test("a folder is chosen from inside", function(t)
    t:click("openFolder")
    at(t, "albums/")
    expect(steps.rows(t)):eq { "..", "albums/", "docs/", "empty/" }
    t:press("DownArrow", "Enter")
    at(t, "drafts/")
    t:press("Tab", "Tab", "Enter")
    steps.answered(t, "docs")
end)

test("a file's path isn't a folder", function(t)
    t:click("openFolder")
    at(t, "albums/")
    steps.fill(t, { type = "TextField", index = 1 }, "notes.txt")
    t:press("Enter")
    t:frames(2)
    expect(t:screen()):contains("That is a file")
end)

test("a drive that isn't there is told", function(t)
    if package.config:sub(1, 1) ~= "\\" then return end
    local used = {}
    for _, place in ipairs(native.folderPlaces()) do used[place.name] = true end
    local drive
    for letter in ("QRSTUVWXYZ"):gmatch(".") do
        if not used[letter .. ":"] then drive = letter .. ":" break end
    end
    if not drive then return end
    t:click("saveAs")
    at(t, "albums/")
    steps.fill(t, name, drive)
    t:press("Enter")
    t:frames(2)
    expect(t:screen()):contains("There is no folder " .. drive)
    expect(s.answer):eq("asking")
end)

test("a path typed without Enter counts for the button and the name", function(t)
    local path = { type = "TextField", index = 1 }
    t:click("openFolder")
    at(t, "albums/")
    steps.fill(t, path, "docs")
    t:click(button "Choose")
    steps.answered(t, "docs")
    t:click("saveAs")
    at(t, "albums/")
    steps.fill(t, path, "nowhere")
    t:click(button "Save")
    t:frames(2)
    expect(t:screen()):contains("There is nothing at nowhere")
    steps.fill(t, path, "docs")
    steps.fill(t, name, "new")
    t:press("Enter")
    steps.answered(t, "docs/new")
end)
