-- Rich and selectable text through the runner (main.lua's "about" dialog; the details: tests/rich_text_test.cpp). What is
-- copied is read back with Ctrl+V in the app's text field: the runner has a clipboard of its own, not the user's.
local function about(t)
    overlays.about = true
    expect("notes"):visible()
    t:frames(20)
end

local function pasted(t)
    overlays.about = false
    expect("about"):hidden()
    t:click("name")
    t:press("Ctrl+V")
    t:frames(2)
    return counter.name
end

test("a rich text is found by the text it shows", function(t)
    about(t)
    expect(t:text("notes")):eq("Version 2 is out. Read the notes first.")
    expect({ type = "Text", textContains = "Read the notes" }):visible()
end)

test("a link reports its target", function(t)
    about(t)
    t:press("Tab")
    local tries = 0
    while overlays.link == "" and tries < 4 do -- past the dialog's buttons
        t:press("Enter")
        if overlays.link == "" then t:press("Tab") end
        tries = tries + 1
    end
    expect(overlays.link):eq("https://example.com/notes")
end)

test("a selection is copied", function(t)
    about(t)
    t:doubleClick("notes", { x = 10, y = 8 })
    expect(t:find("notes"):selectedText()):eq("Version")
    t:press("Ctrl+C")
    expect(pasted(t)):eq("Version")
end)

test("all of it is copied as one line", function(t)
    about(t)
    t:drag("notes", { dx = 60 }, { x = 4, y = 8 })
    expect(#t:find("notes"):selectedText()):gt(3)
    t:press("Ctrl+A", "Ctrl+C")
    expect(pasted(t)):eq("Version 2 is out. Read the notes first.")
end)
