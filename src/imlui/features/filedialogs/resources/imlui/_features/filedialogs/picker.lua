-- imlui._features.filedialogs.picker: the file picker a terminal shows, where the system has no dialog. A part of the
-- filedialogs feature's DSL, internal (not a module for scripts): imlui._features.filedialogs runs it with `ui` and
-- `dsl` when the first one is to show.
--
-- C++ keeps the dialog that is up (native.shownFileDialog()) and its future; this shows it and answers
-- (native.closeFileDialog()). The picker is a Dialog of imlui's own over whatever the app shows (`__overApp`), with a path
-- field, a list and buttons. The list is one Tab stop that is given the keys (`__onKey`, imlui.ui.key_pane), so the
-- current row is the picker's, and a folder of 50,000 files costs what its rows in view do.
--
-- Nothing here waits for a drive: one that is gone (a network share, a dead mount) would hold the whole app. Where it
-- opens (native.startFolder), a folder's contents (native.listFolder) and what a typed path means
-- (native.resolvePath) come as futures, from the background; the folder around one comes from its text
-- (native.parentFolder). While a folder or where it opens is on its way the list says "Reading...", while a typed path
-- is looked at its field says so below it and the button waits (and a second Enter does nothing), and all the while the picker takes keys: Escape,
-- another folder, another path. An answer the user went on from (another folder, an edited path or name, the picker
-- closed) is dropped. A drive that doesn't answer at all (a call stuck in the OS) fails after a few seconds, and at once
-- from then on, with "The drive isn't answering" (C++: imlui.features.filedialogs.backends.tui.disk_calls): shown where
-- the listing's or the typed path's message is, or, for where it opens, over the places it then shows.
--
-- It returns open(request), which returns the picker: { number, update(), close() }.
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.filedialogs.picker is a part of the DSL, not a module: require \"imlui\"", 2)
end
local native, tr = dsl.native, ui.tr

local CELL_W, CELL_H = 8, 16   -- dp of a character (docs/terminal.md)
local MAX_COLUMNS = 96         -- the widest it gets
local READING_AFTER = 0.2      -- seconds a listing takes before the list says so
local TYPING_PAUSE = 1         -- seconds after which typed letters start a new name
local DOUBLE_CLICK = 0.4       -- seconds
local HIDDEN_KEY = "F8"        -- KDE's key too; Ctrl+H is Backspace in a terminal

local SEPARATOR = package.config:sub(1, 1)
local NAME = SEPARATOR == "\\" and "[^/\\]+" or "[^/]+" -- one name of a path: Windows takes both separators

local function join(folder, name)
    return folder:find(NAME .. "$") and folder .. SEPARATOR .. name or folder .. name
end
-- The last name in a path.
local function nameOf(path) return path:match("(" .. NAME .. ")[/\\]?$") end

-- The folder around `path`, nil at a root (and for nil). From the path's text: no drive is asked.
local function parentOf(path) return path and native.parentFolder(path) end

local function sizeText(bytes)
    if not bytes then return "" end
    if bytes < 1024 then return ("%d B"):format(bytes) end
    local n, unit = bytes / 1024, "KB"
    for _, larger in ipairs { "MB", "GB", "TB" } do
        if n < 1000 then break end
        n, unit = n / 1024, larger
    end
    return (n < 9.95 and "%.1f %s" or "%.0f %s"):format(n, unit)
end

-- Whether a file called `name` (in lower case) is one of `extensions`.
local function matches(name, extensions)
    for _, extension in ipairs(extensions) do
        if extension == "*" or name:sub(-#extension - 1) == "." .. extension:lower() then return true end
    end
    return false
end

local function filterText(filter)
    for _, extension in ipairs(filter.extensions) do
        if extension == "*" then return filter.name end
    end
    return ("%s (%s)"):format(filter.name, table.concat(filter.extensions, ", "))
end

local UP = { name = "..", folder = true, up = true } -- the row that leads to the folder around
local function isFile(row) return not row.folder and not row.place end

local function open(request)
    local kind, filters, number = request.kind, request.filters, request.number

    -- What the elements show and write. The lists are outside: `version` says they changed.
    local s = ui.state {
        open = true, confirm = false, hidden = false,
        path = "", pathError = "", name = request.name or "", nameError = "",
        filter = 1, marked = 0, version = 0,
    }
    local function changed() s.version = s.version + 1 end

    -- The folder shown: { path, entries, error? }, or the places above a root: { places = true, entries }.
    local current = { entries = {} }
    local pending              -- the listing asked for: { path, since, future }; no path while where it opens is looked for
    local checking             -- a typed path being looked at: { field, asked, since, future }
    local rows = {}            -- what the cursor moves over: UP, the entries that pass, places
    local shown = {}           -- what the list shows: the rows, or a note
    local cursor = 0           -- in `rows`; 0: none
    local marks, order = {}, {} -- of "files": [path] = true, and the paths as they were marked, in any folder
    local typedText, typedAt = "", 0
    local clicked = { at = 0 } -- the last click on a row: { row, at, opened }
    local replacing            -- the path the user is asked about
    local sizes                -- layout()'s

    local list, pathField, nameField, cancelReplace
    local showPlaces

    local function answer(value)
        if not s.open then return end
        native.closeFileDialog(number, value)
        s.open = false
    end

    -------------------------------------------------------------------------------
    -- The rows
    -------------------------------------------------------------------------------

    -- What a list without entries says.
    local function emptyNote(hiddenOnes)
        if current.error then return current.error end
        if hiddenOnes > 0 then return tr("Only hidden ones ({key} shows them)", { key = HIDDEN_KEY }) end
        if kind == "folder" then return tr "No folders in here" end
        if #current.entries > 0 then return tr("No files for \"{filter}\"", { filter = filters[s.filter].name }) end
        return tr "An empty folder"
    end

    -- The current row stays by its name, else by its place; `select`: the name it goes to.
    local function rebuild(select)
        local kept = select or rows[cursor] and rows[cursor].name
        local extensions = filters[s.filter] and filters[s.filter].extensions or { "*" }
        local hiddenOnes, at = 0, nil
        rows = {}
        if not current.places then rows[1] = UP end
        local first = #rows + 1
        for _, entry in ipairs(current.entries) do
            local passes = not isFile(entry) or kind ~= "folder" and matches(entry.name:lower(), extensions)
            if passes and entry.hidden and not s.hidden then
                passes, hiddenOnes = false, hiddenOnes + 1
            end
            if passes then
                rows[#rows + 1] = entry
                if entry.name == kept then at = #rows end
            end
        end
        if not select and kept == UP.name then at = 1 end
        cursor = at or math.min(select and first or math.max(cursor, 1), #rows)
        shown = rows
        if #rows < first then shown = { rows[1], { note = emptyNote(hiddenOnes) } } end
        changed()
        list:positionViewAtIndex(math.max(cursor, 1), "contain")
    end

    -- The folder shown, or the one on its way; nil for the places.
    local function folderNow() return pending and pending.path or current.path end

    local function moveTo(row)
        s.path, s.pathError = folderNow() or "", "" -- the list counts again, not a path typed and left
        if #rows == 0 then return end
        cursor = math.max(1, math.min(#rows, row))
        changed()
        list:positionViewAtIndex(cursor, "contain")
    end

    -------------------------------------------------------------------------------
    -- Going places
    -------------------------------------------------------------------------------

    local function stopListing()
        local listing = pending
        pending = nil
        if listing then listing.future:cancel() end
    end

    local function show(folder, select)
        -- Not over a path typed while it was read.
        if not pending or s.path == pending.path then s.path, s.pathError = folder.path or "", "" end
        pending, current, cursor = nil, folder, 0
        typedText = ""
        rebuild(select or "")
    end

    -- `keepPath`: the path field keeps what was typed in it.
    local function load(path, select, keepPath)
        stopListing()
        local listing = { path = path, since = native.time(), future = native.listFolder(path) }
        pending = listing
        if not keepPath then s.path, s.pathError = path, "" end
        -- One that comes after the user went on isn't the pending one any more.
        listing.future:next(function(folder)
            if pending == listing then show(folder, select) end
        end, function(message)
            if pending == listing then show({ path = path, entries = {}, error = tr(tostring(message)) }) end
        end)
        native.requestFrame(READING_AFTER)
        changed()
    end

    -- Where it opens, looked for in the background (the last folder may be on a drive that is gone): a listing with no
    -- path until then. A path typed meanwhile stays in its field. When it never comes (its drive isn't answering): the
    -- places, with why.
    local function loadStart()
        local listing = { since = native.time(), future = native.startFolder(request.folder) }
        pending = listing
        listing.future:next(function(path)
            if pending ~= listing then return end
            pending = nil
            load(path, nil, s.path ~= "")
        end, function(message)
            if pending ~= listing then return end
            pending = nil
            local typed = s.path
            showPlaces()
            if typed ~= "" then s.path = typed end
            s.pathError = tr(tostring(message))
        end)
        native.requestFrame(READING_AFTER)
        changed()
    end

    -- A typed path's answer is dropped, as when the user goes elsewhere.
    local function stopCheck()
        local c = checking
        checking = nil
        if c then
            c.future:cancel()
            changed()
        end
    end

    -- What `typed` means in `folder` (nil: where the picker opens), looked at in the background: done(path, kind), kind
    -- nil for nothing there, or done(nil, message) for what can't be a path. Dropped when another check or stopCheck()
    -- came first, or when the text of `field` ("path" or "name") isn't `asked` any more (by default `typed`).
    local function check(field, folder, typed, done, asked)
        stopCheck()
        local c = { field = field, asked = asked or typed, since = native.time(),
                    future = native.resolvePath(folder, typed) }
        checking = c
        local function settled(path, is)
            if checking ~= c then return end
            checking = nil
            changed()
            if s[field] == c.asked then done(path, is) end
        end
        c.future:next(function(at) settled(at.path, at.kind) end,
                      function(message) settled(nil, tostring(message)) end)
        native.requestFrame(READING_AFTER)
        changed()
    end
    -- Whether the text typed in `field` has been looked at for a while: the field says "Reading..." below it, where
    -- what is wrong with the text would be (a drive that doesn't answer takes seconds to say so).
    local readingText = tr "Reading..."
    local function reads(field)
        return checking ~= nil and checking.field == field and native.time() - checking.since >= READING_AFTER
    end
    -- What `field` says below it: what is wrong with its text, else that it is being looked at.
    local function noteBelow(field, problem)
        if problem ~= "" then return problem end
        return reads(field) and readingText or ""
    end
    -- Whether `text` in `field` is being looked at already: a second Enter waits for the first one's answer.
    local function checks(field, text)
        return checking ~= nil and checking.field == field and checking.asked == text
    end

    -- The drives and the home folder: what is above a root.
    function showPlaces(select)
        stopListing()
        local entries, at = {}, nil
        for i, place in ipairs(native.folderPlaces()) do
            entries[i] = { name = tr(place.name), path = place.path, place = true }
            if place.path == select then at = entries[i].name end
        end
        show({ places = true, entries = entries }, at)
    end

    -- To the folder around the one shown (or the one on its way), with the cursor on the one left. While where it opens
    -- is still looked for, to the places.
    local function goUp()
        stopCheck()
        if not pending and current.places then return end
        local from = folderNow()
        local parent = current.parent
        if pending or current.error then parent = parentOf(from) end
        if parent then load(parent, nameOf(from)) else showPlaces(from) end
    end

    -------------------------------------------------------------------------------
    -- Choosing
    -------------------------------------------------------------------------------

    local function setMark(path, on)
        if (marks[path] == true) == on then return end
        marks[path] = on or nil
        if on then
            order[#order + 1] = path
        else
            for i, marked in ipairs(order) do
                if marked == path then table.remove(order, i) break end
            end
        end
        s.marked = #order
    end

    local function acceptSave(inFolder)
        if not inFolder or s.name == "" or checks("name", s.name) then return end
        local name = s.name
        local function told(message)
            s.nameError = message
            nameField:focus() -- Enter ended the typing
        end
        check("name", inFolder, name, function(path, is)
            if path == nil then
                told(tr(is))
            elseif is == "folder" then
                s.name = ""
                load(path)
                list:focus()
            elseif is == "file" then
                replacing, s.confirm = path, true
                cancelReplace:focus()
            else
                -- Nothing there yet: what a save wants, in a folder that is there.
                local folder = parentOf(path) or path -- itself: a drive that isn't there
                check("name", folder, ".", function(_, around)
                    if around == "folder" and name:find(NAME .. "$") then
                        answer(path)
                    else
                        told(tr("There is no folder {path}", { path = nameOf(around == "folder" and path or folder) }))
                    end
                end, name)
            end
        end)
    end

    -- Enter or a double click on `row`.
    local function activate(row)
        if row == nil or pending then return end
        if not isFile(row) then stopCheck() end -- the user goes elsewhere
        if row.up then
            goUp()
        elseif row.place then
            load(row.path)
        elseif row.folder then
            load(join(current.path, row.name))
        elseif kind == "save" then
            s.name, s.nameError = row.name, ""
            acceptSave(current.path)
        elseif kind == "files" then
            answer(#order > 0 and order or { join(current.path, row.name) })
        else
            answer(join(current.path, row.name))
        end
    end

    -- What the path `text` typed into the field at the top turned out to be (`path`, `is`: check()'s done).
    local function wentTo(text, path, is)
        if path == nil then
            s.pathError = tr(tostring(is))
        elseif is == "folder" then
            load(path)
            list:focus()
        elseif is == nil then
            s.pathError = tr("There is nothing at {path}", { path = text })
        elseif kind == "folder" then
            s.pathError = tr "That is a file"
        elseif kind == "save" then
            s.name, s.nameError = nameOf(path), ""
            load(parentOf(path), s.name)
            nameField:focus()
        else
            answer(kind == "files" and { path } or path)
        end
        if s.pathError ~= "" then pathField:focus() end
    end

    -- A path typed into the field at the top: a blank one goes to the places; any other is looked at (in the folder
    -- shown or on its way, else where the picker opens), and the picker goes there when it still says so.
    local function goTo(text)
        if not text:find("%S") then
            stopCheck()
            showPlaces()
            list:focus()
            return
        end
        if checks("path", text) then return end
        check("path", folderNow(), text, function(path, is) wentTo(text, path, is) end)
    end

    -- The button (and Enter in the name), and whether it can be pressed. Of a folder: the one whose contents show,
    -- whatever the cursor is on. A path typed without Enter counts: never an answer from another folder than it says.
    local function pathWaits() return s.path ~= (folderNow() or "") end
    local function acceptIn(folder)
        if kind == "save" then
            acceptSave(folder)
        elseif kind == "folder" then
            answer(folder)
        elseif #order > 0 then
            answer(order)
        else
            activate(rows[cursor])
        end
    end
    local function accept()
        if not pathWaits() then return acceptIn(folderNow()) end
        local text = s.path
        if not text:find("%S") or kind ~= "save" and kind ~= "folder" then return goTo(text) end
        if checks("path", text) then return end
        check("path", folderNow(), text, function(path, is)
            if is == "folder" then acceptIn(path) else wentTo(text, path, is) end
        end)
    end
    local function canAccept()
        if checking then return false end -- the answer to the last Enter comes first
        if kind == "save" then return s.name ~= "" and (folderNow() ~= nil or pathWaits()) end
        if pathWaits() then return true end
        if kind == "folder" then return current.path ~= nil and not pending and not current.error end
        return s.marked > 0 or not pending and rows[cursor] ~= nil
    end

    -------------------------------------------------------------------------------
    -- The keys and clicks of the list
    -------------------------------------------------------------------------------

    -- To the next row that starts with what was typed; the same letter again goes on to the next one.
    local function typed(character)
        local now = native.time()
        if now - typedAt > TYPING_PAUSE then typedText = "" end
        typedAt = now
        character = character:lower()
        if typedText ~= character then typedText = typedText .. character end
        local first = typedText == character and cursor + 1 or cursor
        for i = 0, #rows - 1 do
            local at = (first - 1 + i) % #rows + 1
            if rows[at] ~= UP and rows[at].name:sub(1, #typedText):lower() == typedText then return moveTo(at) end
        end
    end

    local function onKey(_, key)
        if key == "Backspace" then return goUp() end
        if pending then return end -- the rows are of the folder the user leaves
        local row, page = rows[cursor], math.max(1, sizes.listRows - 1)
        if key == "Up" then moveTo(cursor - 1)
        elseif key == "Down" then moveTo(cursor + 1)
        elseif key == "PageUp" then moveTo(cursor - page)
        elseif key == "PageDown" then moveTo(cursor + page)
        elseif key == "Home" then moveTo(1)
        elseif key == "End" then moveTo(#rows)
        elseif key == "Enter" then activate(row)
        elseif key == "Space" then
            if kind ~= "files" then
                if typedText ~= "" and native.time() - typedAt <= TYPING_PAUSE then typed(" ") end
            elseif row and isFile(row) then
                local path = join(current.path, row.name)
                setMark(path, not marks[path])
            end
        elseif #key == 1 or key:byte() >= 0x80 then typed(key) -- not Left, Right, Delete, Insert
        end
    end

    -- A click takes the row, another one on it opens it. Of several files a click marks one, as Space does, and a double
    -- click opens.
    local function onRowClicked(row, index)
        list:focus()
        local now = native.time()
        local soon = now - clicked.at <= DOUBLE_CLICK
        -- The second click of a double click whose first one opened a folder: not for what is there now.
        if pending or soon and clicked.opened then return end
        local was = clicked.row == row and cursor == index -- not the row it opened with, which nobody clicked
        local again = soon and clicked.row == row
        clicked = { row = row, at = now }
        moveTo(index)
        if isFile(row) and kind == "files" then
            local path = join(current.path, row.name)
            setMark(path, again or not marks[path])
            if again then answer(order) end
        elseif was or again then
            clicked.opened = true
            activate(row)
        elseif isFile(row) and kind == "save" then
            s.name, s.nameError = row.name, ""
        end
    end

    -------------------------------------------------------------------------------
    -- What shows
    -------------------------------------------------------------------------------

    -- The sizes, in characters, for the terminal as it is now.
    local function layout()
        local width, height = ui.window.width, ui.window.height
        local l = { width = math.min(MAX_COLUMNS, width // CELL_W - 4) }
        l.wide = l.width >= 56 -- the filters fit next to the buttons
        l.hint = l.width >= (#filters > 1 and 72 or 56)
        local room = math.floor(height // CELL_H * 0.9 + 0.001) - 4 -- a dialog's tallest, less its border and padding
        l.roomy = room >= 13 -- empty rows between the parts
        local least = kind == "save" and 4 or 3 -- the path, the list, the name, the buttons
        l.filterRow = #filters > 1 and not l.wide and room > least
        local others = least - 1 + (l.filterRow and 1 or 0)
            + (l.roomy and 2 or 0) + (noteBelow("path", s.pathError) ~= "" and 1 or 0)
            + (noteBelow("name", s.nameError) ~= "" and 1 or 0)
        l.listRows = math.max(1, room - others)
        return l
    end
    sizes = layout()

    local READING = { { note = readingText } }
    local function showsReading() return pending ~= nil and native.time() - pending.since >= READING_AFTER end

    local function rowText(row)
        local text = row.folder and not row.up and row.name .. "/" or row.name
        if kind ~= "files" or row.place then return text end
        if row.folder then return "    " .. text end
        return (marks[join(current.path, row.name)] and "[x] " or "[ ] ") .. text
    end

    list = ui.ListView {
        height = function() return sizes.listRows * CELL_H end, itemHeight = CELL_H, spacing = 0,
        model = function() return showsReading() and READING or shown end,
        delegate = function(row, index)
            if row.note then
                return ui.Row { spacing = 0, ui.Spacer { width = CELL_W },
                                ui.Text { row.note, width = "fill",
                                          color = current.error and not pending and "error" or "onSurfaceVariant" } }
            end
            return ui.ListItem {
                text = function() return rowText(row) end,
                trailingText = row.place and row.path ~= row.name and row.path or sizeText(row.size),
                selected = function() return rows[cursor] == row end,
                onClicked = function() onRowClicked(row, index) end,
            }
        end,
        onClicked = function() end, -- what makes it a Tab stop, which a click beside the rows focuses too
        __onKey = onKey,
    }

    pathField = ui.TextField {
        text = ui.bind(s, "path"), width = "fill", __showEnd = true,
        error = function() return s.pathError ~= "" end,
        supportingText = function() return noteBelow("path", s.pathError) end,
        onTextChanged = function() s.pathError = "" end,
        onAccepted = function(_, text) goTo(text) end,
    }

    nameField = ui.TextField {
        text = ui.bind(s, "name"), width = "fill",
        error = function() return s.nameError ~= "" end,
        supportingText = function() return noteBelow("name", s.nameError) end,
        onTextChanged = function() s.nameError = "" end,
        onAccepted = accept,
    }

    local filterOptions = {}
    for i, filter in ipairs(filters) do filterOptions[i] = { filterText(filter), value = i } end
    local function filterBox(visible)
        return ui.ComboBox {
            options = filterOptions, value = ui.bind(s, "filter"), width = "fill", visible = visible,
            onValueChanged = function() if not pending then rebuild() end end,
        }
    end
    local function gap() return ui.Spacer { height = CELL_H, visible = function() return sizes.roomy end } end

    cancelReplace = ui.Button { tr "Cancel", variant = "text", onClicked = function()
        s.confirm = false
        nameField:focus()
    end }
    local confirm = ui.Dialog {
        title = tr "Replace the file?", open = ui.bind(s, "confirm"),
        ui.Text { text = function()
            return tr("{name} is already in that folder.", { name = replacing and nameOf(replacing) or "" })
        end, wrap = true },
        actions = {
            cancelReplace,
            ui.Button { tr "Replace", onClicked = function()
                s.confirm = false
                answer(replacing)
            end },
        },
    }

    local titles = { file = tr "Open a file", files = tr "Open files", save = tr "Save as", folder = tr "Choose a folder" }
    local verbs = { file = tr "Open", files = tr "Open", save = tr "Save", folder = tr "Choose" }
    local overlay = ui.Dialog {
        __overApp = true, title = request.title or titles[kind], open = ui.bind(s, "open"),
        width = function() return sizes.width * CELL_W end, spacing = 0,
        onOpenChanged = function(_, open) -- Escape, a field's too
            if not open then native.closeFileDialog(number, nil) end
        end,
        -- Wherever the focus is in it. Its layer of keys quiets the app's while it is up.
        ui.Shortcut { HIDDEN_KEY, onActivated = function()
            s.hidden = not s.hidden
            if not pending then rebuild() end
        end },
        pathField,
        gap(),
        list,
        gap(),
        ui.Row {
            align = "start", spacing = CELL_W, width = "fill", visible = kind == "save",
            ui.Text { tr "Name", color = "onSurfaceVariant" }, nameField,
        },
        filterBox(function() return sizes.filterRow end),
        ui.Row {
            width = "fill", spacing = CELL_W,
            filterBox(function() return #filters > 1 and sizes.wide end),
            ui.Spacer { width = "fill", visible = function() return #filters <= 1 or not sizes.wide end },
            ui.Text { tr("{key} hidden files", { key = HIDDEN_KEY }), color = "onSurfaceVariant",
                      visible = function() return sizes.hint end },
            ui.Button { tr "Cancel", variant = "text", onClicked = function() answer(nil) end },
            ui.Button {
                text = function() return s.marked > 0 and ("%s (%d)"):format(verbs[kind], s.marked) or verbs[kind] end,
                enabled = canAccept, onClicked = accept,
            },
        },
        confirm,
    }
    table.insert(ui.__overlays, overlay)

    loadStart()
    if kind == "save" then nameField:focus() else list:focus() end

    local picker = { number = number }

    --- Before each frame: the sizes.
    function picker.update()
        if not s.open then return end
        local before = sizes
        sizes = layout()
        if sizes.listRows ~= before.listRows then list:positionViewAtIndex(math.max(cursor, 1), "contain") end
    end

    --- Takes it away, answered or not. Returns a function: whether it is gone, which it is once its Dialog was drawn
    --- closed (an exit the skin plays included).
    function picker.close()
        stopListing()
        stopCheck()
        s.open, s.confirm = false, false
        local at = native.time()
        native.requestFrame(0)
        return function()
            if native.time() - at < 1 then return false end
            for i, element in ipairs(ui.__overlays) do
                if element == overlay then table.remove(ui.__overlays, i) break end
            end
            return true
        end
    end

    return picker
end

return open
