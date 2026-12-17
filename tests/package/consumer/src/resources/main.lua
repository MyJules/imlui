-- The consumer app (tests/package): checks that the library's files (embedded or from its source folder), the app's
-- and the .pak built by imlui_add_pak are all mounted, then shows a window. An assert fails the run (exit code 1).
assert(ui.resource.exists("imlui:/imlui.lua"), "imlui:/imlui.lua is missing")
assert(ui.resource.exists("imlui:/fonts/Roboto-Regular.ttf"), "imlui:/fonts/ is missing")
-- imlui_add_app's SKINS material fluent: both registered, Fluent (imlui::skin_fluent) with its fonts.
local designs = ui.designs()
assert(#designs == 2 and designs[1].name == "fluent" and designs[2].name == "material", "designs: " .. #designs)
assert(ui.resource.exists("imlui:/fonts/Selawik-Regular.ttf"), "imlui:/fonts/Selawik-Regular.ttf is missing")
-- ... and both skins' icon packs: Material Icons and Fluent UI System Icons, each with its font.
local packs = ui.iconPacks()
assert(#packs == 2 and packs[1] == "material" and packs[2] == "fluent", table.concat(packs, ", "))
assert(ui.resource.exists("imlui:/fonts/MaterialIconsRound-Regular.otf"), "Material Icons is missing")
assert(ui.resource.exists("imlui:/fonts/FluentSystemIcons-Regular.ttf"), "Fluent UI System Icons is missing")
assert(ui.hasIcon("home") and ui.hasIcon("fluent:dismiss"), "an icon does not resolve")
local greeting = assert(ui.resource.read("app:/pak/greeting.lua"))
assert(greeting:find("consumer", 1, true), "app:/pak/greeting.lua has the wrong contents")
-- The whole debug library only where the build of imlui's files says so (tests/package/run.cmake sets what to expect).
local full = os.getenv("IMLUI_CONSUMER_FULL_DEBUG") == "1"
assert(ui.native.fullDebug == full, "ui.native.fullDebug is " .. tostring(ui.native.fullDebug))
assert((debug.getinfo ~= nil) == full, full and "debug.getinfo is missing" or "scripts got the whole debug library")
-- imlui_add_app's PERMISSIONS (camera notifications) reached the library: those two answer (the camera is blocked
-- when Windows' privacy settings deny it), a name not declared raises, and a request settles at once on a desktop.
local camera = permission("camera")
assert(camera == "granted" or camera == "blocked", "permission('camera') is " .. tostring(camera))
assert(permission("notifications") == "granted", "permission('notifications') isn't granted")
local ok, err = pcall(permission, "contacts")
assert(not ok and tostring(err):find("isn't declared", 1, true), "permission('contacts'): " .. tostring(err))
local request = requestPermission("notifications")
assert(request.state == "done", "requestPermission('notifications') is " .. tostring(request.state))
-- FEATURES notifications audio filedialogs twemoji: the installed features are linked, their functions are their own
-- (not the "isn't linked" stubs), and Twemoji's font and license are there (the window's text below draws an emoji).
assert(table.concat(features(), ",") == "notifications,audio,filedialogs,twemoji",
    "features() is " .. table.concat(features(), ","))
assert(type(playSound) == "function", "the audio feature's playSound is missing")
assert(type(notify) == "function" and type(cancelNotification) == "function", "the notifications' functions are missing")
assert(type(pickFile) == "function" and type(readFile) == "function", "the file dialogs' functions are missing")
assert(ui.resource.exists("imlui:/fonts/Twemoji.Mozilla.ttf"), "Twemoji is missing")
assert(ui.resource.exists("imlui:/fonts/LICENSE-Twemoji.txt"), "Twemoji's license is missing")

return ApplicationWindow {
    title = "imlui consumer", width = 320, height = 200,
    Column { Text { text = "Consumer \u{1F680}", style = "headlineSmall" }, Button { text = "OK", icon = "check" } },
}
