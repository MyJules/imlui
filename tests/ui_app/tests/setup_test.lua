-- UiTests::setUp (main.cpp): a singleton and a resource mount of the host's own, new for every test.
test("the backend starts fresh", function(t)
    expect(backend.value):eq(0)
    backend.value = 42
    expect(backend.value):eq(42)
end)

test("and is fresh again in the next test", function(t)
    expect(backend.value):eq(0)
end)

test("the host's mount is there", function(t)
    expect(ui.resource.read("extra:/hello.txt")):contains("hello")
end)

test("a test can be prepared on its own", function(t)
    expect(backend.value):eq(7) -- main.cpp's setUp, by this test's id (TestHost::test)
end)

test("the setUp reads the app's, the tests' and its own files", function(t)
    -- In watch mode too, where every test after the first gets a view of the first test's mounts.
    expect(backend.readInSetUp):eq("app:/main.lua test:/setup_test.lua extra:/hello.txt")
end)

test("and so does the next test's", function(t)
    expect(backend.readInSetUp):eq("app:/main.lua test:/setup_test.lua extra:/hello.txt")
end)

test("a mount only this test makes", function(t)
    if rawget(_G, "__uitest_watch") == nil then
        expect(ui.resource.read("late:/hello.txt")):contains("hello")
    else
        -- The window keeps the first test's mounts (this isn't the first test of the file): this one isn't applied, and
        -- the runner warned about it.
        expect(ui.resource.read("late:/hello.txt")):eq(nil)
    end
end)
