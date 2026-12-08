-- A test that fails with input held, and the next one: it starts with none of it, also in the watch mode's one window.
-- Injected straight, not by t:drag and t:drop, which let go of theirs when the test fails.
test("fails with a finger and a drop held", function(t)
    overlays.board = true
    t:wait(500)
    local r = t:rect("done")
    ui.native.injectTouch(7, "down", 5, 5)
    ui.native.injectDrop("over", (r.x + r.width / 2) * ui.native.dpiScale(), (r.y + r.height / 2) * ui.native.dpiScale())
    t:frames(2)
    expect(ids.done.dropHovered):eq(true)
    expect(#ui.native.touches(), "fingers held"):eq(0)
end)

test("starts with nothing held", function(t)
    t:frames(1)
    expect(#ui.native.touches()):eq(0)
    overlays.board = true
    t:wait(500)
    expect("done"):visible()
    expect(ids.done.dropHovered):eq(false)
end)
