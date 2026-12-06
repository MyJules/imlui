-- A test's code up to its first wait runs before the app's first frame, headless and in watch mode: what it sets there
-- (an injected permission, a fake service's knob) is in place when the app's first frame starts its work (main.lua's
-- 0 ms timer reads the location permission). Watched, the test used to start after that frame: the app had read the
-- default already.
test("the first lines run before the app's first frame", function(t)
    ui.native.injectPermission("location", "denied")
    expect(firstLoad.permission):eq(nil) -- no frame yet: the timer hasn't fired
    t:frames(1)
    expect(firstLoad.permission):eq("denied")
end)
