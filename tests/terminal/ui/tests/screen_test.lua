-- What the terminal shows, as text. (In a window there is none: t:screen says so.)
if not inTerminal then
    test("a window has no text", function(t)
        local ok, err = pcall(t.screen, t)
        expect(ok):eq(false)
        expect(tostring(err)):contains("drawn in pixels")
    end)
    return
end

test("the screen is text", function(t)
    local lines = {}
    for line in (t:screen() .. "\n"):gmatch("(.-)\n") do lines[#lines + 1] = line end
    expect(#lines):eq(24)
    expect(lines[2]):contains("imlui in a terminal")
    expect(lines[23]):contains("Ctrl+Q quit")
end)

test("so is an element", function(t)
    t:click("name")
    t:type("漢字 \u{1F600}")
    expect(t:screen({ type = "Text", textContains = "Hello" })):eq("Hello, 漢字 \u{1F600}!")
end)

test("a larger terminal shows more", function(t)
    t:frames(1)
    t:press("F3")
    t:frames(2)
    expect(t:screen():find("Fortran", 1, true)):eq(nil)
    t:resize(100 * 8, 40 * 16)
    expect(t:screen()):contains("Fortran")
end)

test("a snapshot is a text file", function(t)
    t:frames(1)
    t:press("F3")
    t:frames(2)
    t:snapshot("list")
    t:snapshot("search", { target = "search" })
end)

test("a tag character takes a cell, as in the terminal", function(t)
    t:click("name")
    t:type("ab")
    local plain = t:rect({ type = "Text", textContains = "Hello" }).width
    t:type("\u{E0067}")
    expect(t:rect({ type = "Text", textContains = "Hello" }).width > plain):eq(true)
end)
