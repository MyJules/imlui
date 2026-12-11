-- Each test runs in a fresh harness: a new Lua state, the app loaded again, its own storage folder and clock.
test("first changes the state", function(t)
    t:frames(2)
    t:click("increment")
    expect(counter.count):eq(1)
    expect(ui.storage.write("touched.txt", "yes")):eq(true)
    expect(ui.storage.exists("touched.txt")):eq(true)
end)

test("second sees none of it", function(t)
    t:frames(1)
    expect(counter.count):eq(0)
    expect(ui.storage.exists("touched.txt")):eq(false)
end)

test("idle advances the clock", function(t)
    t:frames(1)
    local before = ui.time()
    t:wait(2500)
    expect(ui.time() - before >= 2.5):eq(true)
end)

-- The designs a script registers go with its load: the runner loads the app and this file once to list the tests and
-- again for each test, every load from the designs of a new process (none from Lua), so each sees no Lua design before
-- its own registerDesign.
local luaDesignsBefore = {}
for _, d in ipairs(ui.designs()) do
    if d.base then luaDesignsBefore[#luaDesignsBefore + 1] = d.name end
end
ui.registerDesign("isolationDesign", { base = "material", seed = "#00897B" })

test("a load starts without the designs of the loads before", function(t)
    t:frames(1)
    expect(table.concat(luaDesignsBefore, ", ")):eq("")
    theme { design = "isolationDesign" }
    t:frames(2)
end)

test("and again for the next test", function(t)
    t:frames(1)
    expect(table.concat(luaDesignsBefore, ", ")):eq("")
end)
