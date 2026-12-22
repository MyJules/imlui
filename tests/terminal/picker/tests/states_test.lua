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

-- Where it opens comes from the background too: the first listing is asked for once it is known.
local function firstListing(t, held) t:waitUntil(function() return #held == 1 end) end

test("a slow folder says it is being read, a quick one doesn't", function(t)
    local held = holdListings()
    ask(pickFile, {})
    t:frames(3)
    expect({ text = "Reading..." }):hidden(50)
    t:wait(250)
    expect({ text = "Reading..." }):visible()
    firstListing(t, held)
    held[1].future:resolve({ path = held[1].path, entries = { { name = "one", folder = false, hidden = false, size = 1 } } })
    at(t, "one")
    expect({ text = "Reading..." }):hidden()
end)

test("a listing that comes late is dropped", function(t)
    local held = holdListings()
    ask(pickFile, {})
    firstListing(t, held)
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
    firstListing(t, held)
    steps.fill(t, path, "docs")
    held[1].future:resolve({ path = held[1].path, entries = { { name = "one", folder = false, hidden = false } } })
    expect(row "one"):visible()
    expect(t:prop(path, "text")):eq("docs")
    t:press("Enter")
    t:waitUntil(function() return #held == 2 end)
    expect(held[2].path):eq(files:path("docs"))
    steps.fill(t, path, "drafts") -- in the folder on its way, not in the one before
    t:press("Enter")
    t:waitUntil(function() return #held == 3 end)
    expect(held[3].path):eq(files:path("docs/drafts"))
end)

-- native.startFolder or native.resolvePath answers when the test says so: { args, future } in order. Like a drive that
-- is gone: a network share, a dead mount.
local function hold(name)
    local held = {}
    native[name] = function(...)
        local future = ui.future()
        held[#held + 1] = { args = { ... }, future = future }
        return future
    end
    return held
end

test("where it opens never comes: the picker reads, takes keys, and Escape closes it", function(t)
    local starts = hold("startFolder")
    ask(pickFile, {})
    t:wait(250)
    expect({ text = "Reading..." }):visible()
    expect(#starts):eq(1)
    expect(starts[1].args[1]):eq(s.folder)
    local path = { type = "TextField", index = 1 }
    steps.fill(t, path, "xyz") -- typing goes on
    expect(t:prop(path, "text")):eq("xyz")
    t:press("Escape")
    steps.cancelled(t)
    expect(starts[1].future.state):eq("cancelled")
    starts[1].future:resolve(files:path("docs")) -- too late: nobody listens
    t:frames(3)
    expect(s.answer):eq("cancelled")
end)

-- What C++ answers for a drive whose calls never come back (imlui.features.filedialogs.backends.tui.disk_calls): after
-- a few seconds, and at once from then on.
local NOT_ANSWERING = "The drive isn't answering"

test("a folder whose drive isn't answering says so, and the user goes elsewhere", function(t)
    local held = holdListings()
    ask(pickFile, {})
    firstListing(t, held)
    t:wait(250)
    expect({ text = "Reading..." }):visible() -- merely slow, until C++ gives up on it
    held[1].future:reject(NOT_ANSWERING)
    steps.says(t, NOT_ANSWERING)
    expect({ text = "Reading..." }):hidden()
    t:press("Backspace") -- up, from the path's text: no drive is asked for it
    t:waitUntil(function() return #held == 2 end)
    expect(held[2].path):eq(native.parentFolder(held[1].path))
    held[2].future:reject(NOT_ANSWERING) -- the same drive: at once
    t:frames(2)
    local path = { type = "TextField", index = 1 }
    steps.fill(t, path, files:path("docs")) -- another path
    t:press("Enter")
    t:waitUntil(function() return #held == 3 end)
    held[3].future:resolve({ path = held[3].path, entries = { { name = "letter.txt", folder = false, hidden = false } } })
    at(t, "letter.txt")
    t:press("Escape")
    steps.cancelled(t)
end)

test("where it opens never comes from a drive that isn't answering: the places, and why", function(t)
    local starts = hold("startFolder")
    ask(pickFile, {})
    t:wait(250)
    expect({ text = "Reading..." }):visible()
    starts[1].future:reject(NOT_ANSWERING)
    steps.says(t, NOT_ANSWERING)
    expect(row(native.folderPlaces()[1].name)):visible()
    t:press("Escape")
    steps.cancelled(t)
end)

test("up from a folder whose start never comes: the places", function(t)
    hold("startFolder")
    ask(pickFile, {})
    t:frames(2)
    t:press("Backspace")
    expect(row(native.folderPlaces()[1].name)):visible()
end)

test("a typed path that takes long: one Enter counts, an edit drops the answer, Escape closes", function(t)
    local path = { type = "TextField", index = 1 }
    ask(pickFile, {})
    at(t, "albums/")
    local checks = hold("resolvePath")
    steps.fill(t, path, "docs")
    t:press("Enter")
    t:frames(2)
    expect(#checks):eq(1)
    expect(checks[1].args[1]):eq(files:path(""))
    expect(checks[1].args[2]):eq("docs")
    expect(t:prop(button "Open", "enabled")):eq(false)
    -- A check that takes a while says so below the field; the list stays, and its rows keep their place on the screen.
    expect(t:prop(path, "supportingText")):eq("")
    t:wait(250)
    expect(t:prop(path, "supportingText")):eq("Reading...")
    expect(t:prop(path, "error")):eq(false)
    expect(t:screen():find("Reading...", 1, true) ~= nil):eq(true)
    at(t, "albums/")
    steps.fill(t, path, "docs")
    t:press("Enter")
    t:frames(2)
    expect(#checks):eq(1) -- the second Enter waits for the first one's answer
    expect(t:prop(path, "supportingText")):eq("Reading...")
    steps.fill(t, path, "docsx") -- the path isn't "docs" any more
    checks[1].future:resolve({ path = files:path("docs"), kind = "folder" })
    t:frames(3)
    at(t, "albums/") -- not gone to docs
    expect(t:prop(path, "text")):eq("docsx")
    expect(t:prop(path, "supportingText")):eq("") -- nothing is looked at any more
    t:press("Enter")
    t:frames(2)
    expect(#checks):eq(2)
    checks[2].future:resolve({ path = files:path("docs"), kind = "folder" }) -- whatever the answer: it is the test's
    at(t, "drafts/")
    steps.fill(t, path, "letter.txt")
    t:press("Enter")
    t:frames(2)
    expect(#checks):eq(3)
    t:press("Escape")
    steps.cancelled(t)
    expect(checks[3].future.state):eq("cancelled")
    checks[3].future:resolve({ path = files:path("docs/letter.txt"), kind = "file" }) -- too late
    t:frames(3)
    expect(s.answer):eq("cancelled")
end)
