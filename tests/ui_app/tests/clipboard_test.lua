-- The clipboard in a test: the test's own (the runner's native.injectClipboard(true)), shared by the text fields, in
-- watch mode too. The user's is never touched.
test("each test starts with an empty clipboard", function(t)
    expect(hasClipboardText()):eq(false)
    expect(clipboardText()):eq("")
    setClipboardText("left behind")
end)

test("a field copies to it", function(t)
    expect(hasClipboardText()):eq(false)
    t:fill("name", "Ada")
    t:press("Ctrl+A", "Ctrl+C")
    expect(clipboardText()):eq("Ada")
end)

test("a field pastes from it", function(t)
    setClipboardText("Grace")
    t:click("name")
    t:press("Ctrl+V")
    expect(counter.name):eq("Grace")
end)
