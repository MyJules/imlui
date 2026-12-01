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
