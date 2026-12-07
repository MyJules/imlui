-- The file dialogs in a test: shown nowhere (the runner's native.injectFileDialogs(true)), answered by the test, in
-- watch mode too.
test("a dialog waits for the test's answer", function(t)
    expect(native.openFileDialog()):eq(nil)
    local picked
    async(function()
        picked = await(pickFile { title = "Open", filters = { { name = "Images", extensions = { "png" } } } })
    end)()
    t:frames(2)
    expect(native.openFileDialog().kind):eq("file")
    expect(native.openFileDialog().filters):eq({ { name = "Images", extensions = { "png" } } })
    expect(native.answerFileDialog("/pictures/cat.png")):eq(true)
    t:waitUntil(function() return picked == "/pictures/cat.png" end)
    expect(native.openFileDialog()):eq(nil)
end)

test("a cancel gives nil, a failure raises in the await", function(t)
    local cancelled, failure = "not yet", nil
    async(function()
        cancelled = await(pickFolder())
        local ok, err = pcall(await, pickFolder())
        failure = ok and "" or tostring(err)
    end)()
    native.answerFileDialog(nil)
    t:waitUntil(function() return native.openFileDialog() ~= nil end)
    expect(cancelled):eq(nil)
    native.answerFileDialog(nil, "no portal")
    t:waitUntil(function() return failure end)
    expect(tostring(failure):find("no portal", 1, true) ~= nil):eq(true)
end)

test("a dialog left open isn't the next test's", function(t)
    pickFile()
    expect(native.openFileDialog() ~= nil):eq(true)
end)

test("no dialog is open here", function(t)
    expect(native.openFileDialog()):eq(nil)
end)
