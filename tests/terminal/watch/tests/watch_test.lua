-- Each is a run of its own in io_test.cpp, where a "person" types meanwhile.

test("steps", function(t)
    t:click("name") -- it takes keys from here on
    demo.word = "FIRST"
    t:click("go")
    expect(demo.name):eq("")
    expect(demo.clicks):eq(1)
end)

test("its own keys are the app's", function(t)
    t:click("name")
    t:type("a b")
    t:click("go")
    t:press("Ctrl+C") -- nothing here takes it, which closes an app only when a person presses it
    t:press("Escape")
    expect(demo.name):eq("a b")
end)

test("waits", function(t)
    t:frames(1)
    demo.word = "SLEEP"
    t:frames(1)
    t:wait(600000)
end)

test("fails", function(t)
    t:frames(1)
    demo.word = "FAILS"
    t:frames(1)
    expect(demo.clicks):eq(42)
end)

test("says its size", function(t)
    local rows = select(2, t:screen():gsub("\n", "")) + 1
    expect(rows):eq(40) -- the terminal's
    t:resize(60 * 8, 50 * 16) -- narrower, and taller than it
    expect(select(2, t:screen():gsub("\n", "")) + 1):eq(50)
end)

test("breaks when larger than the terminal", function(t)
    t:resize(120 * 8, 50 * 16)
    expect(demo.clicks):eq(42)
end)

test("reads what the app draws on top", function(t)
    t:click("name") -- the overlay's caption says so, in the same draw list
    local screen = t:screen()
    expect(screen):contains("on top")
    expect(screen:find("click", 1, true)):eq(nil)
    expect(screen:find("1/1", 1, true)):eq(nil)
end)

test("throws", function(t)
    t:frames(1)
    trouble:throwInAFrame()
    t:frames(10)
end)

test("dies", function(t)
    t:frames(1)
    trouble:abort()
end)
