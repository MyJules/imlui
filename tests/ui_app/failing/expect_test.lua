-- One test that passes, and one per way a test fails.
test("passes", function(t)
    t:frames(1)
end)

test("wrong value", function(t)
    t:frames(1)
    expect(counter.count):eq(42)
end)

test("missing element", function(t)
    t:frames(1)
    t:click("no_such_element")
end)

test("app script error", function(t)
    t:frames(2)
    t:click("explode") -- the app's handler raises: reported, so the test fails
    t:frames(1)
end)

test("never ends", function(t)
    while true do t:frames(10) end -- past the frame limit (imlui_ui_app_failing sets 200)
end)

test("breaks the app on its way out", function(t)
    t:frames(1)
    counter.count = "not a number" -- the label's binding raises on the next frame, after the test ended
end)

test("expects an error that never comes", function(t)
    t:expectError("nothing like this", function() t:click("increment") end)
end)

test("expects one error and gets another", function(t)
    t:expectError("some other error", function() t:click("explode") end)
end)
