-- t:quit(): what the app does when it quits (its onQuit callbacks, then its saved states), by the engine's own code,
-- headless and in watch mode; the window and the state stay, so the test reads what was saved. Every test here quits:
-- an app quits once, and each test is an app of its own.
test("t:quit runs the onQuit callbacks in order, then writes the saved states", function(t)
    local settings = savedState("settings.lua", { size = 14 })
    local seen = {}
    onQuit(function()
        seen[#seen + 1] = "first"
        settings.size = 18
    end)
    local stop = onQuit(function() seen[#seen + 1] = "removed" end)
    onQuit(function()
        seen[#seen + 1] = "second"
        expect(ui.storage.exists("settings.lua")):eq(false) -- the states are written after the callbacks
    end)
    stop()
    t:frames(2)
    expect(seen):eq({})
    t:quit()
    expect(seen):eq({ "first", "second" })
    expect(ui.storage.read("settings.lua")):contains("size = 18")
end)

test("the window and the app's state stay after t:quit", function(t)
    local width
    onQuit(function() width = window.normalWidth end)
    t:click("increment")
    t:quit()
    expect(width):eq(window.normalWidth)
    expect(counter.count):eq(1)
    t:click("increment")
    expect(t:text("label")):eq("Count: 2")
end)

test("t:quit before the app's first frame", function(t)
    local settings = savedState("settings.lua", { size = 14 })
    settings.size = 20
    t:quit()
    expect(ui.storage.read("settings.lua")):contains("size = 20")
end)

test("an expected error in an onQuit callback: the others run, the states are saved", function(t)
    local settings = savedState("settings.lua", { size = 14 })
    onQuit(function() error("the draft can't be saved") end)
    onQuit(function() settings.size = 22 end)
    local errors = t:expectError("the draft can't be saved", function() t:quit() end)
    expect(#errors):eq(1)
    expect(ui.storage.read("settings.lua")):contains("size = 22")
end)

-- The last one here: watched alone (ui_tests.watch_quit) the Engine's loop ends with this app, whose callbacks ran.
test("the callbacks run once, also when the watched run ends", function(t)
    local runs = 0
    onQuit(function()
        runs = runs + 1
        print(("onQuit: run %d"):format(runs))
    end)
    t:quit()
    t:frames(2)
    expect(runs):eq(1)
end)
