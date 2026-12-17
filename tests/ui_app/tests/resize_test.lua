-- t:resize: the window (the headless display) at another size, the app laid out at it.
test("the window starts at the runner's size", function(t)
    t:frames(1)
    local w, h = window.width, window.height
    expect(w):eq(1280)
    expect(h):eq(800)
end)

test("resizing lays the app out at the new size", function(t)
    t:resize(400, 300)
    local w, h = window.width, window.height
    expect(w):eq(400)
    expect(h):eq(300)
    expect(sizeClass()):eq("compact")
    expect(t:rect("name").width):le(400) -- the text field fits the narrower window
    t:click("increment")                 -- and the app still works
    expect(counter.count):eq(1)
end)
