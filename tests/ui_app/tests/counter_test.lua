-- The counter: clicking the button counts, through the real UI.
test("starts at zero", function(t)
    t:frames(1)
    expect(counter.count):eq(0)
end)

test("counts clicks", function(t)
    t:frames(2) -- laid out, so the button has a rect to click
    t:click("increment")
    expect(counter.count):eq(1)
    t:click("increment")
    expect(counter.count):eq(2)
end)
