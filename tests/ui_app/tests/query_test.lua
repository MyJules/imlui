-- Queries: elements found by their type, id (in any scope), text and place in the tree, wherever a target is taken.
-- (Their failures: failing/query_test.lua and tests/uitest_lua_test.cpp.)
test("by type", function(t)
    expect(t:find({ type = "TextField" })):eq(name)
    expect(t:count({ type = "TextField" })):eq(1)
    expect(t:count({ type = "Button" })):eq(6) -- Increment, Fail, three Picks, More
    t:type({ type = "TextField" }, "Ann")
    t:waitUntil(function() return counter.name == "Ann" end)
end)

test("by text: the text prop, a binding, a positional string", function(t)
    t:click({ text = "Increment" })                        -- text = "Increment"
    expect(counter.count):eq(1)
    expect(t:find({ text = "Count: 1" })):eq(label)        -- text = function() ... end
    expect(t:find({ type = "Button", text = "More" })):eq(t:find("more")) -- Button { "More" }
    expect(t:text({ type = "Text", text = "Apple" })):eq("Apple")
    expect({ text = "Count" }):hidden(0)                   -- exact: "Count: 1" isn't "Count"
end)

test("textContains", function(t)
    expect(t:text({ textContains = "Count:" })):eq("Count: 0")
    expect(t:prop({ textContains = "Picked" }, "text")):eq("Picked: ")
    expect(t:count({ textContains = "an" })):eq(1) -- Banana
end)

test("an id in a delegate's scope", function(t)
    expect(ui.ids.fruitName):eq(nil) -- not app-level
    expect(t:count({ id = "fruitName" })):eq(3)
    expect(t:text({ id = "fruitName", index = 2 })):eq("Banana")
end)

test("index picks the nth match in tree order", function(t)
    local names = {}
    for i, el in ipairs(t:findAll({ id = "fruitName" })) do names[i] = t:text(el) end
    expect(names):eq({ "Apple", "Banana", "Cherry" })
    t:click({ id = "pick", index = 3 })
    expect(picks.picked):eq("Cherry (button)")
end)

test("within a target", function(t)
    expect(t:count({ type = "Button", within = "fruitList" })):eq(3)
    expect(t:count({ type = "Text", within = { type = "Column", id = "fruitList" } })):eq(3)
    local row = t:find({ type = "Row", has = { text = "Banana" } })
    t:click({ id = "pick", within = row })
    expect(picks.picked):eq("Banana (button)")
end)

test("has: the row that shows a text", function(t)
    t:click({ id = "pick", within = { type = "Row", has = { text = "Cherry" } } })
    expect(picks.picked):eq("Cherry (button)")
end)

test("a delegate's row clicked by its text", function(t)
    t:click({ text = "Banana" }) -- the Text in the row: the row's onClicked takes it
    expect(picks.picked):eq("Banana")
    expect(t:text("picked")):eq("Picked: Banana")
end)

test("hidden: elements built but not on screen", function(t)
    expect(t:count({ text = "Extra" })):eq(0)
    expect(t:count({ text = "Extra", hidden = true })):eq(1) -- the If's other branch
    expect(t:find({ text = "Extra", hidden = true }).__type):eq("Text")
    expect({ text = "Extra" }):hidden()
    expect({ text = "No extra" }):visible()
end)

test("an element that appears later is waited for", function(t)
    t:click({ text = "More" }) -- shows "Extra" 300 ms later
    expect(t:rect({ text = "Extra" }).height):gt(0)
    expect({ text = "No extra" }):hidden()
end)

test("a ListView's delegates, in view only", function(t)
    local rows = t:findAll({ textContains = "Row ", within = "numbers" })
    expect(#rows):gt(2)
    expect(#rows):lt(30)
    expect(t:text(rows[1])):eq("Row 1")
    expect(t:text(rows[2])):eq("Row 2")
    expect({ text = "Row 30", within = "numbers" }):hidden(0)
end)

test("the overlays: a snackbar", function(t)
    expect(t:count({ type = "Snackbar" })):eq(0)
    expect(t:count({ type = "Snackbar", hidden = true })):eq(1) -- the app-wide one, not shown
    ui.snackbar("Saved")
    -- Drawn above the app in a window of its own, not laid out, but on screen: found (tests/overlay_test.lua).
    expect(t:find({ type = "Snackbar", text = "Saved" }).__type):eq("Snackbar")
end)

-- A name with the characters CMake gives a meaning in lists (; [ ]): still one CTest of its own
-- (cmake/ImluiUiTestsDiscover.cmake reads --list line by line), which runs this test alone.
test("a name with ; and [brackets] or a lone ] is one CTest", function(t)
    expect(t:count({ type = "Snackbar" })):eq(0)
end)

-- ctest runs each test by its id (--filter), which must come back as it was listed, in UTF-8.
test("a name with more than ASCII: café, 日本", function(t)
    expect(t:count({ type = "TextField" })):eq(1)
end)
