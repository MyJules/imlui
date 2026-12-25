-- The UI test runner's sample app (tests/ui_app/CMakeLists.txt): a counter, a text field and a button whose handler
-- fails, driven by the scripted UI tests in tests/ (imlui_ui_app_tests) and failing/ (imlui_ui_app_failing).
-- `counter` is a global so the tests can read it (a test sees the app's globals), like the other lowercase globals
-- below: on purpose here, so lua-language-server's lowercase-global (a missing `local`?) is off in this file.
---@diagnostic disable: lowercase-global
counter = state { count = 0, name = "" }

-- For the queries' tests (tests/query_test.lua): rows a Repeater's delegate builds (their ids are in the delegate's
-- scope, not app-level), a text that shows a while after a click, and a virtualized ListView.
picks = state { picked = "", more = false }
fruits = { "Apple", "Banana", "Cherry" }

-- For the overlays' tests (tests/overlay_test.lua): a Dialog, a ModalNavigationDrawer and a BottomSheet, opened by the
-- tests through this state (no button opens them: the window's snapshot and the queries' counts stay as they were).
overlays = state {
    dialog = false, drawer = false, about = false, board = false, sheet = false, answer = "", went = "", link = "",
}

-- For the keys' tests (tests/keys_test.lua): a Dialog with controls and Shortcuts on the keys they use.
keys = state { open = false, played = 0, pressed = 0, stopped = 0, removed = 0, seeked = 0, position = 65 }

-- For the drag and drop tests (tests/drag_test.lua): a task dragged to a column, in a Dialog for the same reason.
board = state { dropped = "", full = false }

-- For the pickers' tests (tests/pickers_test.lua): shown instead of the rest of the window while `shown`. The props a
-- test sets are read through functions from `props`.
pickers = state { shown = false, date = "2026-12-18", time = "", day = "", rejected = "", changes = 0 }
pickerProps = state { date = {}, time = {}, calendar = {} }
local function prop(of, name) return function() return pickerProps[of][name] end end

-- The app's first work, started by a 0 ms timer once the window is up (as an app starts its first load): the location
-- permission as it is then. tests/first_frame_test.lua sets it in the test's first line, which runs before the app's
-- first frame, headless and watched.
firstLoad = { permission = nil }
ui.setTimeout(function() firstLoad.permission = ui.permission("location") end, 0)

-- IMLUI_UI_APP_VIEWPORTS=1: multi-viewports on (ui_tests.watch_viewports: injected clicks with viewports on).
local viewports = os.getenv("IMLUI_UI_APP_VIEWPORTS") == "1"

-- IMLUI_UI_APP_MINIMIZED=1: the window minimized, as someone may do while the tests run (ui_tests.watch_minimized).
if os.getenv("IMLUI_UI_APP_MINIMIZED") == "1" then ui.window:minimize() end

-- Picked by platform while the app builds (tests/platform_test.lua: the runner's --platform is set by then). A global,
-- not an element, so the snapshots don't depend on it.
saveShortcut = byPlatform { macos = "Cmd+S", default = "Ctrl+S" }
-- Likewise the language it builds in (tests/language_test.lua, the runner's --language).
saveLabel = tr "Save"

return ApplicationWindow {
    title = "UI test app", width = 640, height = 480, viewports = viewports,
    org = "imlui", app = "ui_test_app", -- ui.storage (in a temporary folder per test)
    Column {
        padding = 16, spacing = 8, visible = function() return pickers.shown end,
        DatePicker {
            id = "due", label = "Due", date = bind(pickers, "date"), min = prop("date", "min"), max = prop("date", "max"),
            clearable = prop("date", "clearable"), editable = prop("date", "editable"), enabled = prop("date", "enabled"),
            locale = prop("date", "locale"), dateEnabled = function(d) return d ~= "2026-12-25" end,
            onDateChanged = function(_, d) pickers.changes = pickers.changes + 1; pickers.last = d end,
            onRejected = function(_, text) pickers.rejected = text end,
        },
        TimePicker {
            id = "at", label = "At", time = bind(pickers, "time"), min = prop("time", "min"), max = prop("time", "max"),
            seconds = prop("time", "seconds"), minuteStep = prop("time", "minuteStep"),
            clearable = prop("time", "clearable"), locale = prop("time", "locale"),
            onRejected = function(_, text) pickers.rejected = text end,
        },
        If { condition = function() return pickers.inline end,
            Calendar { id = "month", date = bind(pickers, "day"), min = prop("calendar", "min"), max = prop("calendar", "max") },
        },
        Button { id = "after", "After" },
    },
    Column {
        padding = 16, spacing = 8, visible = function() return not pickers.shown end,
        Text { id = "label", text = function() return ("Count: %d"):format(counter.count) end },
        Button { id = "increment", text = "Increment", onClicked = function() counter.count = counter.count + 1 end },
        TextField { id = "name", label = "Name", text = bind(counter, "name") },
        Button { id = "explode", text = "Fail", onClicked = function() error("the Fail button failed") end },
        Column {
            id = "fruitList", spacing = 4,
            Repeater {
                model = fruits,
                delegate = function(fruit)
                    return Row {
                        spacing = 8,
                        onClicked = function() picks.picked = fruit end,
                        Text { id = "fruitName", fruit },
                        Button { id = "pick", "Pick", onClicked = function() picks.picked = fruit .. " (button)" end },
                    }
                end,
            },
        },
        Text { id = "picked", text = function() return "Picked: " .. picks.picked end },
        Button { id = "more", "More", onClicked = function() ui.setTimeout(function() picks.more = true end, 300) end },
        If { condition = function() return picks.more end, Text { "Extra" }, otherwise = Text { "No extra" } },
        ListView {
            id = "numbers", height = 120, itemHeight = 24, model = 30,
            delegate = function(i) return Text { "Row " .. i } end,
        },
        Dialog {
            id = "confirm", title = "Delete the list?", open = bind(overlays, "dialog"),
            Text { "Every row goes." },
            actions = {
                Button { variant = "text", "Keep", onClicked = function() overlays.answer = "keep"; overlays.dialog = false end },
                Button { "Delete", onClicked = function() overlays.answer = "delete"; overlays.dialog = false end },
            },
        },
        Dialog { -- tests/rich_text_test.lua
            id = "about", title = "About", open = bind(overlays, "about"),
            Text {
                id = "notes", selectable = true, wrap = true,
                spans = {
                    { "Version 2", bold = true }, " is out. Read ",
                    { "the notes", link = "https://example.com/notes" }, " first.",
                },
                onLinkClicked = function(_, link) overlays.link = link end,
            },
        },
        Dialog {
            id = "boardDialog", title = "Board", open = bind(overlays, "board"),
            Rectangle { id = "task", width = 200, height = 40, color = "primary", dragging = false, dragValue = "Write tests" },
            Rectangle {
                id = "done", width = 200, height = 80, color = "surfaceVariant", dropHovered = false,
                onDragOver = function() return not board.full end,
                onDropped = function(self, drop)
                    board.dropped = drop.files and "files " .. table.concat(drop.files, ", ") or
                        drop.text and "text " .. drop.text or "value " .. drop.value
                end,
            },
        },
        Dialog {
            id = "keysDialog", title = "Player", open = bind(keys, "open"),
            Shortcut { "Space", onActivated = function() keys.played = keys.played + 1 end },
            Shortcut { "RightArrow", repeats = true, onActivated = function() keys.seeked = keys.seeked + 1 end },
            Button { id = "stop", "Stop", onClicked = function() keys.stopped = keys.stopped + 1 end },
            Slider {
                id = "seek", width = 200, max = 100, stepSize = 5, value = bind(keys, "position"),
                format = function(v) return ("%d:%02d"):format(v // 60, math.floor(v % 60)) end,
            },
            ListItem {
                id = "song", "Song", width = 300, trailingIcon = "close",
                onClicked = function() keys.pressed = keys.pressed + 1 end,
                onTrailingClicked = function() keys.removed = keys.removed + 1 end,
            },
        },
        ModalNavigationDrawer {
            id = "drawer", open = bind(overlays, "drawer"),
            NavigationItem { text = "Settings", icon = "settings", onClicked = function() overlays.went = "settings" end },
        },
        BottomSheet {
            id = "sheet", open = bind(overlays, "sheet"),
            Button { id = "sheetDone", "Done", onClicked = function() overlays.sheet = false end },
        },
    },
}
