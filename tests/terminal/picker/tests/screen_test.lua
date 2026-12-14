-- What the picker looks like. The path is the temp folder's, so it is left out: the lines below it are compared.
local steps = require "steps"
steps.makeFiles()

local function picture(t)
    return (t:screen():gsub("\n[^\n]*picker_%d[^\n]*", "", 1))
end

test("80x24", function(t)
    t:click("openOne")
    steps.at(t, "albums/")
    expect(picture(t)):eq [[

  Files
  ┌─ Open a picture ─────────────────────────────────────────────────────────┐
  │                                                                          │
  │                                                                          │
  │   ..                                                                     │
  │   albums/                                                                │
  │   docs/                                                                  │
  │   empty/                                                                 │
  │   photo2.JPG                                                    2.0 KB   │
  │   photo10.jpg                                                    900 B   │
  │                                                                          │
  │                                                                          │
  │                                                                          │
  │                                                                          │
  │                                                                          │
  │                                                                          │
  │                                                                          │
  │                                                                          │
  │  ▌Images (png, jpg)                ▾  F8 hidden files  Cancel    Open    │
  │                                                                          │
  └──────────────────────────────────────────────────────────────────────────┘
]]
end)

test("several, at 40x12", function(t)
    t:resize(40 * 8, 12 * 16)
    ask(pickFiles, {})
    steps.at(t, "    albums/")
    t:press("End", "Space")
    expect(picture(t)):eq [[

  ┌─ Open files ─────────────────────┐
  │                                  │
  │   [ ] backup.tar.gz    5.0 MB    │
  │   [ ] notes.txt           3 B    │
  │   [ ] photo2.JPG       2.0 KB    │
  │   [x] photo10.jpg       900 B    │
  │            Cancel    Open (1)    │
  │                                  │
  └──────────────────────────────────┘
]]
end)

test("saving, at 60x18", function(t)
    t:resize(60 * 8, 18 * 16)
    ask(pickSaveFile, { name = "notes.txt", filters = { images, everything } })
    steps.at(t, "albums/")
    expect(picture(t)):eq [[

  ┌─ Save as ────────────────────────────────────────────┐
  │                                                      │
  │   ..                                                 │
  │  ▌albums/                                            │
  │   docs/                                              │
  │   empty/                                             │
  │   photo2.JPG                                2.0 KB   │
  │   photo10.jpg                                900 B   │
  │                                                      │
  │                                                      │
  │                                                      │
  │  Name ▌notes.txt                                     │
  │  ▌Images (png, jpg)            ▾   Cancel    Save    │
  │                                                      │
  └──────────────────────────────────────────────────────┘
]]
end)
