-- saveToGallery() in a test: nothing goes to the user's gallery (the runner's native.injectGallery(true)), it is only
-- noted, in watch mode too.
test("what is saved to the gallery is only noted", function(t)
    expect(native.savedToGallery()):eq({})
    expect(ui.storage.write("cat.png", "a cat")):eq(true)
    local item
    async(function()
        item = await(saveToGallery(ui.storage.folder() .. "/cat.png", { move = true }))
    end)()
    t:waitUntil(function() return item end)
    expect(item.name):eq(os.date("IMG_%Y%m%d_") .. item.name:match("%d+%.png$")) -- the test's own date
    expect(item.album):eq("ui_test_app")
    expect(native.savedToGallery()):eq({
        { path = "/gallery/Pictures/ui_test_app/" .. item.name, name = item.name, album = "ui_test_app", size = 5 },
    })
    expect(ui.storage.exists("cat.png")):eq(true)
end)

test("nothing is noted for the next test", function(t)
    expect(native.savedToGallery()):eq({})
end)
