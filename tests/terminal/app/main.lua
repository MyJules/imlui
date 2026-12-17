-- The terminal demo: an ordinary imlui app. One cell is 8 x 16 dp, so its spacings are multiples of those. It names no
-- design: the terminal's is the terminal backend's own, and a window draws the program's first.

local s = state {
    tab = 1,
    name = "", email = "", agree = true, live = true, size = "Medium", volume = 40, color = "Blue",
    query = "", selected = "Lua",
    cpu = { 0.3, 0.5, 0.2, 0.7 }, memory = 0.46, download = 0, seconds = 0, paused = false,
    dialog = false,
}

-- ---- Form ---------------------------------------------------------------------------------------------------------

local sizes = { "Small", "Medium", "Large" }

local function emailError() return s.email ~= "" and not s.email:find("^[^@%s]+@[^@%s]+$") end

local form = Tab {
    title = "Form",
    Row {
        align = "start", spacing = 32,
        Column {
            width = 288, spacing = 16,
            TextField { id = "name", label = "Name", placeholderText = "Who are you?", text = bind(s, "name") },
            TextField { label = "E-mail", required = true, text = bind(s, "email"), error = emailError,
                        supportingText = function() return emailError() and "name@example.com" or "" end },
            ComboBox { label = "Color", options = { "Blue", "Green", "Orange", "Violet" }, width = "fill",
                       value = bind(s, "color") },
            Checkbox { text = "I agree to the terms", checked = bind(s, "agree") },
            Row {
                spacing = 16,
                Button { text = "Greet", enabled = bind(s, "agree"),
                         onClicked = function() snackbar("Hello, " .. (s.name == "" and "you" or s.name) .. "!") end },
                Button { text = "Reset", variant = "outlined", onClicked = function() s.dialog = true end },
            },
        },
        Column {
            width = "fill", spacing = 16,
            Card {
                variant = "outlined", width = "fill", spacing = 0,
                Text { text = function() return "Hello, " .. (s.name == "" and "you" or s.name) .. "!" end,
                       style = "titleMedium" },
                Text { text = function()
                           return ("%s, volume %d%%"):format(s.size, s.volume)
                       end, color = "onSurfaceVariant", wrap = true },
            },
            RadioGroup { options = sizes, orientation = "horizontal", value = bind(s, "size") },
            Row { spacing = 16, Switch { checked = bind(s, "live") }, Text { "Live updates" } },
            Column {
                width = "fill", spacing = 0,
                Text { text = function() return ("Volume %d"):format(s.volume) end, color = "onSurfaceVariant" },
                Slider { min = 0, max = 100, stepSize = 5, value = bind(s, "volume") },
            },
        },
    },
}

-- ---- List ---------------------------------------------------------------------------------------------------------

local languages = {}
for line in ([[
Ada 1980|C 1972|C++ 1985|C# 2000|Clojure 2007|COBOL 1959|Crystal 2014|D 2001|Dart 2011|Elixir 2012|Elm 2012
Erlang 1986|F# 2005|Forth 1970|Fortran 1957|Go 2009|Haskell 1990|Java 1995|JavaScript 1995|Julia 2012|Kotlin 2011
Lisp 1960|Lua 1993|Nim 2008|OCaml 1996|Pascal 1970|Perl 1987|PHP 1995|Prolog 1972|Python 1991|R 1993|Ruby 1995
Rust 2015|Scala 2004|Scheme 1975|Smalltalk 1972|SQL 1974|Swift 2014|Tcl 1988|TypeScript 2012|Zig 2016]]):gmatch("[^|\n]+") do
    local name, year = line:match("^(.-) (%d+)$")
    languages[#languages + 1] = { name = name, year = tonumber(year) }
end

local function found()
    local query, out = s.query:lower(), {}
    for _, l in ipairs(languages) do
        if l.name:lower():find(query, 1, true) then out[#out + 1] = l end
    end
    return out
end

-- Up and Down in the search field move the selection in what it found.
local function step(by)
    local items, at = found(), 0
    for i, l in ipairs(items) do if l.name == s.selected then at = i end end
    if #items == 0 then return end
    at = math.max(1, math.min(#items, at + by))
    s.selected = items[at].name
    languageList:positionViewAtIndex(at, "contain")
end

local list = Tab {
    title = "List", spacing = 16,
    Row {
        align = "end", spacing = 16,
        TextField { id = "search", label = "Search", placeholderText = "a language", width = 288, text = bind(s, "query"),
                    arrowKeys = true,
                    onArrowPressed = function(_, way) step(({ up = -1, down = 1 })[way] or 0) end,
                    onAccepted = function() snackbar(s.selected .. " it is.") end },
        Text { text = function() return ("%d of %d"):format(#found(), #languages) end },
        Text { "Up/Down select, Enter picks", color = "onSurfaceVariant" },
    },
    ListView {
        id = "languageList", height = "fill", spacing = 0,
        model = found, key = function(l) return l.name end,
        delegate = function(l)
            return ListItem {
                text = l.name, trailingText = tostring(l.year),
                selected = function() return s.selected == l.name end,
                onClicked = function() s.selected = l.name end,
            }
        end,
    },
}

-- ---- System -------------------------------------------------------------------------------------------------------

local function meter(label, value)
    return Row {
        spacing = 16,
        Text { text = label, width = 64 },
        ProgressBar { value = value, width = "fill" },
        Text { text = function() return ("%3d%%"):format(math.floor(value() * 100 + 0.5)) end },
    }
end

local cores = {}
for i = 1, 4 do cores[i] = meter("Core " .. i, function() return s.cpu[i] end) end

local system = Tab {
    title = "System", spacing = 16,
    Card { variant = "outlined", width = "fill", spacing = 0, table.unpack(cores) },
    meter("Memory", function() return s.memory end),
    meter("Update", function() return s.download end),
    Row {
        spacing = 16,
        Text { text = "Waiting", width = 64 },
        ProgressBar { indeterminate = true, width = "fill" },
        BusyIndicator { size = 16 },
    },
    Row {
        spacing = 16,
        Button { text = function() return s.paused and "Resume" or "Pause" end, variant = "tonal",
                 onClicked = function() s.paused = not s.paused end },
        Text { text = function() return ("up %d:%02d"):format(s.seconds // 60, s.seconds % 60) end,
               color = "onSurfaceVariant" },
    },
    Timer {
        interval = 250, running = function() return not s.paused end,
        onTriggered = function()
            local cpu = {}
            for i, v in ipairs(s.cpu) do cpu[i] = math.max(0.02, math.min(1, v + (math.random() - 0.5) * 0.2)) end
            s.cpu = cpu
            s.memory = math.max(0.3, math.min(0.9, s.memory + (math.random() - 0.5) * 0.02))
            s.download = s.download >= 1 and 0 or math.min(1, s.download + 0.013)
        end,
    },
    Timer { interval = 1000, running = function() return not s.paused end,
            onTriggered = function() s.seconds = s.seconds + 1 end },
}

-- ---- Window -------------------------------------------------------------------------------------------------------

local function hint(keys, what)
    return Row { spacing = 8, Text { text = keys, color = "primary" }, Text { text = what, color = "onSurfaceVariant" } }
end

return ApplicationWindow {
    title = "imlui in a terminal", padding = 16, scrollable = false,
    Shortcut { "F2", onActivated = function() s.tab = 1 end },
    Shortcut { "F3", onActivated = function() s.tab = 2 end },
    Shortcut { "F4", onActivated = function() s.tab = 3 end },
    Shortcut { "Ctrl+Q", scope = "app", onActivated = function() window:close() end },
    Column {
        width = "fill", height = "fill", spacing = 0,
        Row {
            width = "fill",
            Text { text = "imlui in a terminal", style = "titleLarge" },
            Spacer { width = "fill" },
            Text { text = "Lua " .. _VERSION:match("%d.*"), color = "onSurfaceVariant" },
        },
        Column { height = "fill", paddingBottom = 16, TabBar { currentIndex = bind(s, "tab"), form, list, system } },
        Row { spacing = 24, hint("Tab", "next"), hint("Space", "press"), hint("F2 F3 F4", "pages"), hint("Ctrl+Q", "quit") },
    },
    Dialog {
        title = "Reset the form?", open = bind(s, "dialog"),
        Text { "Everything you typed goes away.", wrap = true },
        actions = {
            Button { "Cancel", variant = "text", onClicked = function() s.dialog = false end },
            Button { "Reset", onClicked = function()
                s.name, s.email, s.agree, s.size, s.volume, s.color = "", "", true, "Medium", 40, "Blue"
                s.dialog = false
                snackbar("The form is empty again.")
            end },
        },
    },
}
