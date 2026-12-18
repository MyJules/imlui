-- An app that asks for files: imlui's own picker in a terminal, where the system has no dialog. A button for each kind, and
-- one in a Dialog of the app's. `s.answer` is what the last one gave. Its BottomSheet and its drawer are also what
-- sheet_test.lua uses with the keys.
-- `s.folder`: where the buttons' dialogs open. `s.listen`: keys a test listens for, each { key, scope }; `s.heard`:
-- those that came, each followed by a space. These and the other lowercase globals below are the tests' to read and
-- call, on purpose: lua-language-server's lowercase-global (a missing `local`?) is off in this file.
---@diagnostic disable: lowercase-global
s = state { answer = "nothing yet", folder = nil, export = false, sheet = false, drawer = false, where = "",
            chosen = 0, listen = {}, heard = "" }

images = { name = "Images", extensions = { "png", "jpg" } }
archives = { name = "Archives", extensions = { "tar.gz" } }
everything = { name = "All files", extensions = { "*" } }

-- Without a folder: the one of the last pick, or the working directory. `picking`: its future.
function ask(pick, options)
    options.folder = options.folder or s.folder
    s.answer = "asking"
    picking = pick(options)
    picking:next(function(answer)
        s.answer = type(answer) == "table" and table.concat(answer, "\n") or answer or "cancelled"
    end, function(message) s.answer = "failed: " .. tostring(message) end)
end

return ApplicationWindow {
    title = "Files", padding = 16, spacing = 16,
    Shortcut { "Ctrl+Q", onActivated = function() window:close() end },
    Repeater { model = function() return s.listen end, delegate = function(listened)
        return Shortcut { listened.key, scope = listened.scope, onActivated = function()
            s.heard = s.heard .. listened.key .. " "
        end }
    end },
    Text { "Files", style = "titleLarge" },
    Row {
        spacing = 8,
        Button { "Open", id = "openOne", onClicked = function()
            ask(pickFile, { title = "Open a picture", filters = { images, archives, everything } })
        end },
        Button { "Open several", id = "openSeveral", onClicked = function() ask(pickFiles, {}) end },
        Button { "Save", id = "saveAs", onClicked = function()
            ask(pickSaveFile, { name = "notes.txt" })
        end },
        Button { "Folder", id = "openFolder", onClicked = function() ask(pickFolder, {}) end },
        Button { "Export", id = "export", onClicked = function() s.export = true end },
        Button { "Sheet", id = "openSheet", onClicked = function() s.sheet = true end },
        Button { "More", id = "more", menu = Menu {
            MenuItem { "Import", onClicked = function() ask(pickFile, {}) end },
            MenuItem { "Places", onClicked = function() s.drawer = true end },
        } },
    },
    Text { id = "answer", text = function() return s.answer end, wrap = true },
    BottomSheet {
        open = bind(s, "sheet"),
        Button { "From the sheet", id = "fromSheet", onClicked = function() ask(pickFile, {}) end },
        Button { "Export", id = "exportFromSheet", onClicked = function() s.export = true end },
        Repeater { model = 20, delegate = function(i) -- more than fits
            return Button { "Choice " .. i, onClicked = function() s.chosen = i end }
        end },
    },
    ModalNavigationDrawer {
        open = bind(s, "drawer"),
        Repeater { model = { "Home", "Downloads", "Music" }, delegate = function(place)
            return NavigationItem { place, onClicked = function() s.answer = place end }
        end },
    },
    Dialog {
        title = "Export", open = bind(s, "export"), width = 480,
        TextField { id = "where", label = "To", text = bind(s, "where") },
        actions = {
            Button { "Close", id = "closeExport", variant = "text", onClicked = function() s.export = false end },
            Button { "Browse", id = "browse", onClicked = function()
                ask(pickFolder, { title = "Where to?" })
                picking:next(function(path) if path then s.where = path end end)
            end },
        },
    },
}
