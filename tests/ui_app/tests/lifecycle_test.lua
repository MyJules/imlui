-- native.injectLifecycle in a UI test: the app's hooks (and its pending saves) run before the next frame, and frames go
-- on between a background and a foreground, headless and in watch mode. Watched, the injected background went through
-- the window as a phone's does, which renders no frame until the app is back: the t:frames after it never ended.
test("an injected background and foreground: the hooks run, the frames go on", function(t)
    local seen = {}
    ui.onBackground(function() seen[#seen + 1] = "background" end)
    ui.onForeground(function() seen[#seen + 1] = "foreground" end)
    ui.native.injectLifecycle("background")
    t:frames(1)
    expect(seen):eq({ "background" })
    t:frames(3) -- the frames go on meanwhile
    ui.native.injectLifecycle("foreground")
    t:frames(1)
    expect(seen):eq({ "background", "foreground" })
end)
