-- ui.platform: the OS of the build, from native.platform(), unless the runner's --platform says otherwise.
-- IMLUI_UI_APP_PLATFORM: the platform the CTest passed with --platform (ui_tests.platform, ui_tests.watch_platform).
local asked = os.getenv("IMLUI_UI_APP_PLATFORM")

test("the platform is the build's OS", function()
    -- Lua's own path separator agrees with the native one: a backslash on Windows only.
    expect(ui.native.platform() == "windows"):eq(package.config:sub(1, 1) == "\\")
    if asked == nil then expect(ui.platform):eq(ui.native.platform()) end
end)

test("the app is built for the platform asked for", function()
    expect(ui.platform):eq(asked or ui.native.platform())
    expect(saveShortcut):eq(ui.platform == "macos" and "Cmd+S" or "Ctrl+S")
    expect(ui.isPlatform("windows", "macos", "linux", "android", "ios")):eq(ui.platform ~= "unknown")
end)
