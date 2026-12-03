-- ui.platform: the OS of the build, from native.platform(), and what isPlatform and byPlatform pick for it.
test("the platform is the build's OS", function()
    expect(ui.platform):eq(ui.native.platform())
    -- Lua's own path separator agrees: a backslash on Windows only.
    expect(ui.platform == "windows"):eq(package.config:sub(1, 1) == "\\")
    expect(ui.isPlatform("windows", "macos", "linux", "android", "ios")):eq(ui.platform ~= "unknown")
    expect(ui.byPlatform { [ui.platform] = "mine", default = "other" }):eq("mine")
end)
