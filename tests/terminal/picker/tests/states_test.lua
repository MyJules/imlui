-- What the list says when there is nothing in it, listings that are slow, and one that is huge.
local steps = require "steps"
local row, button, at = steps.row, steps.button, steps.at
steps.makeFiles()

test("an empty folder, one without folders, and one where nothing passes", function(t)
    s.folder = files:path("empty")
    ask(pickFile, {})
    expect({ text = "An empty folder" }):visible()
    at(t, "..")
    t:press("Escape")
    steps.cancelled(t)
    s.folder = files:path("albums")
    ask(pickFolder, {})
    expect({ text = "No folders in here" }):visible()
    t:press("Escape")
    steps.cancelled(t)
    ask(pickFile, { filters = { archives, images } })
    expect({ text = 'No files for "Archives"' }):visible()
    t:press("Escape")
    steps.cancelled(t)
    files:write("shy/.one", 1)
    files:hide("shy/.one")
    s.folder = files:path("shy")
    ask(pickFile, {})
    expect({ text = "Only hidden ones (F8 shows them)" }):visible()
    t:press("F8")
    expect(row ".one"):visible()
end)

test("a folder that can't be read says why, and the user goes on", function(t)
    t:click("openOne")
    at(t, "albums/")
    files:remove("albums")
    t:press("Enter")
    t:waitUntil(function() return #steps.rows(t) == 1 end)
    local note = t:find({ type = "Text", within = { type = "ListView" } })
    expect(#t:text(note)):gt(5)
    expect(t:prop(button "Open", "enabled")):eq(true) -- ".."
    t:press("Backspace")
    at(t, "docs/") -- the one left is gone
    expect(steps.rows(t)):eq { "..", "docs/", "empty/", "photo2.JPG", "photo10.jpg" }
end)

-- listFolder answers when the test says so: { path, future } in order.
local function holdListings()
    local held = {}
    native.listFolder = function(path)
        local future = ui.future()
        held[#held + 1] = { path = path, future = future }
        return future
    end
    return held
end

test("a slow folder says it is being read, a quick one doesn't", function(t)
    local held = holdListings()
    ask(pickFile, {})
    t:frames(3)
    expect({ text = "Reading..." }):hidden(50)
    t:wait(250)
    expect({ text = "Reading..." }):visible()
    held[1].future:resolve({ path = held[1].path, entries = { { name = "one", folder = false, hidden = false, size = 1 } } })
    at(t, "one")
    expect({ text = "Reading..." }):hidden()
end)

test("a listing that comes late is dropped", function(t)
    local held = holdListings()
    ask(pickFile, {})
    t:wait(250)
    t:press("Backspace") -- doesn't wait for it
    t:frames(1)
    expect(#held):eq(2)
    expect(held[1].future.state):eq("cancelled")
    held[2].future:resolve({ path = held[2].path, entries = { { name = "second", folder = false, hidden = false } } })
    at(t, "second")
    held[1].future:resolve({ path = held[1].path, entries = { { name = "first", folder = false, hidden = false } } })
    t:frames(3)
    at(t, "second")
end)

test("50,000 files", function(t)
    local entries = {}
    for i = 1, 50000 do entries[i] = { name = ("file%05d.txt"):format(i), folder = false, hidden = false, size = i } end
    entries[50001] = { name = "zebra", folder = false, hidden = false, size = 1 }
    native.listFolder = function(path)
        local future = ui.future()
        future:resolve({ path = path, entries = entries })
        return future
    end
    ask(pickFiles, {})
    at(t, "[ ] file00001.txt")
    t:press("End")
    at(t, "[ ] zebra")
    t:press("Home")
    at(t, "    ..")
    t:type("z")
    at(t, "[ ] zebra")
    t:press("Space", "UpArrow", "Space")
    at(t, "[x] file50000.txt")
    expect(t:count({ type = "ListItem" })):lt(60) -- what is built: the rows in view and a few around them
end)

test("a path can be typed while the folder is read", function(t)
    local path = { type = "TextField", index = 1 }
    local held = holdListings()
    ask(pickFile, {})
    t:frames(2)
    steps.fill(t, path, "docs")
    held[1].future:resolve({ path = held[1].path, entries = { { name = "one", folder = false, hidden = false } } })
    expect(row "one"):visible()
    expect(t:prop(path, "text")):eq("docs")
    t:press("Enter")
    t:frames(2)
    expect(held[2].path):eq(files:path("docs"))
    steps.fill(t, path, "drafts") -- in the folder on its way, not in the one before
    t:press("Enter")
    t:frames(2)
    expect(held[3].path):eq(files:path("docs/drafts"))
end)
