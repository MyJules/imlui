-- openAppSettings() in a test: recorded, never opened (the runner's native.injectOpenAppSettings(true)), in watch
-- mode too.
test("openAppSettings is recorded, not opened", function(t)
    expect(native.openedAppSettings()):eq({})
    expect(openAppSettings("location")):eq(true)
    expect(openAppSettings()):eq(true)
    expect(native.openedAppSettings()):eq({ "location", false })
end)

test("the record is the test's own", function(t)
    expect(native.openedAppSettings()):eq({})
end)

test("a bad name still raises", function(t)
    expect(function() openAppSettings("camra") end):raises("unknown permission")
    expect(native.openedAppSettings()):eq({})
end)

test("the injection can be turned off and on, which empties the record", function(t)
    openAppSettings("camera")
    native.injectOpenAppSettings(true)
    expect(native.openedAppSettings()):eq({})
end)
