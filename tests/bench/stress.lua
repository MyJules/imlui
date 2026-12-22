-- The stress scenarios of imlui_bench (tests/bench/main.cpp): lots of elements at once, ported from the gallery app's
-- stress page. Runs in the UI script environment (ui.env) of a test::HeadlessFrame. Defines the global `stress`:
--
--   stress.scenarios           the scenario names, in order
--   stress.build(name, count)  the root element: a page-like ScrollView holding the scenario, with a Timer that bumps
--                              stress.s.tick every frame while stress.s.animate is true (the harness's frames are
--                              1/60 s apart, longer than its 16 ms interval)
--   stress.s                   state { tick, animate }: every item reads `tick` through a binding

local s = state { tick = 0, animate = false }

-- A value that moves while animating; each item reads it, so every binding is evaluated every frame.
local function phase(i) return ((s.tick + i * 7) % 100) / 100 end

-- A Grid of cards, each with text, a button, a switch, a slider and a progress bar.
local function tiles(count)
    return Grid {
        columns = 6, spacing = 12,
        Repeater {
            model = function() return count end,
            delegate = function(i)
                local item = state { on = i % 3 == 0, level = (i % 10) / 10 }
                return Card {
                    variant = "outlined", padding = 12, spacing = 6,
                    Text { text = "Tile " .. i, style = "titleSmall" },
                    Button { text = "Open", variant = "tonal", width = "fill" },
                    Switch { checked = bind(item, "on") },
                    Slider { value = bind(item, "level") },
                    ProgressBar { value = function() return phase(i) end, width = "fill" },
                }
            end,
        },
    }
end

-- A row of mixed controls, bound to its own state.
local function controlRow(i)
    local item = state { done = i % 4 == 0, picked = false, amount = i % 100, on = false }
    return Row {
        spacing = 12,
        Checkbox { checked = bind(item, "done") },
        Text { text = function() return ("Row %d · %.2f"):format(i, phase(i)) end, width = 140 },
        Chip { "Tag " .. (i % 9), checked = bind(item, "picked") },
        Slider { value = bind(item, "amount"), min = 0, max = 100, stepSize = 1 },
        IconButton { icon = "star", checked = bind(item, "on") },
        Switch { checked = bind(item, "on"), showIcons = false },
        CircularProgress { value = function() return phase(i) end, size = 24 },
    }
end

-- Rows of mixed controls, each bound to its own state.
local function controls(count)
    return Column {
        spacing = 4,
        Repeater { model = function() return count end, delegate = controlRow },
    }
end

-- `controls` built by the script itself, without a Repeater: its rows exist before the first frame, so `build` is the
-- constructors' time (the Lua tables and the C++ instances), and `first` the first frame's without building them.
local function eager(count)
    local rows = {}
    for i = 1, count do rows[i] = controlRow(i) end
    rows.spacing = 4
    return Column(rows)
end

-- A ListView with ten items per count unit.
local function list(count)
    return ListView {
        height = 560, spacing = 0, border = true,
        model = function() return count * 10 end,
        delegate = function(i)
            return ListItem {
                "Item " .. i, supportingText = "Second line of item " .. i,
                icon = "description", trailingText = tostring(i % 60) .. " min",
            }
        end,
    }
end

-- A Table with a hundred rows per count unit. Only the rows in view are drawn.
local function tableView(count)
    local rows = {}
    for i = 1, count * 100 do
        rows[i] = { i, "Name " .. i, ("%.2f"):format((i * 37 % 1000) / 10), (i % 2 == 0) and "yes" or "no" }
    end
    return Table {
        columns = { "#", "Name", "Value", "Even" },
        rowHeight = 40,
        rows = function() return rows end,
    }
end

-- Cards with stacks nested eight levels deep.
local function nestedStack(i, depth)
    if depth == 0 then
        return Text { text = function() return ("Leaf %d · %.2f"):format(i, phase(i)) end }
    end
    if depth % 2 == 0 then
        return Column { spacing = 2, nestedStack(i, depth - 1) }
    end
    return Row { spacing = 2, nestedStack(i, depth - 1) }
end
local function nested(count)
    return Grid {
        columns = 5, spacing = 8,
        Repeater {
            model = function() return count end,
            delegate = function(i) return Card { variant = "filled", padding = 8, nestedStack(i, 8) } end,
        },
    }
end

-- Plots: one per ten count units, each with a hundred points that shift while animating.
local function plots(count)
    return Grid {
        columns = 4, spacing = 12,
        Repeater {
            model = function() return math.max(1, count // 10) end,
            delegate = function(i)
                return Card {
                    variant = "outlined", padding = 8,
                    Plot {
                        title = "Series " .. i, height = 120, kind = (i % 2 == 0) and "bars" or "lines",
                        values = function()
                            local v = {}
                            for k = 1, 100 do v[k] = math.sin((k + s.tick + i * 13) / 8) * 10 + 10 end
                            return v
                        end,
                    },
                }
            end,
        },
    }
end

-- Cards: elevated cards (their shadow drawn every frame) with a title and a line that changes while animating.
local function cards(count)
    return Grid {
        columns = 6, spacing = 16,
        Repeater {
            model = function() return count end,
            delegate = function(i)
                return Card {
                    padding = 12, spacing = 4,
                    Text { text = "Card " .. i, style = "titleSmall" },
                    Text { text = function() return ("tick %d"):format(s.tick) end },
                }
            end,
        },
    }
end

-- Small rounded squares, all laid out on top of each other in the middle (a column whose spacing takes back each one's
-- height) and moved away from there by `offsetX` and `offsetY` while animating. `element(i, props)` builds one.
local squareSize = 16
local squareColors = { "primary", "secondary", "tertiary", "error" }
local function squares(count, element)
    return Box {
        height = 660,
        Column {
            anchor = "center", spacing = -squareSize,
            Repeater {
                model = function() return count end,
                delegate = function(i)
                    return element {
                        width = squareSize, height = squareSize, rounding = 4, color = squareColors[i % 4 + 1],
                        offsetX = function() return math.cos(i * 0.1 + s.tick * 0.02) * (40 + i % 480) end,
                        offsetY = function() return math.sin(i * 0.13 + s.tick * 0.02) * (40 + i % 280) end,
                    }
                end,
            },
        },
    }
end
local function rectangles(count) return squares(count, Rectangle) end
-- The same squares as Cards, each an ImGui child window.
local function cardboxes(count)
    return squares(count, function(props)
        props.variant, props.padding = "filled", 0
        return Card(props)
    end)
end

-- `controls`, plus a Loader whose item function builds a new Text on every call: the old item is dropped every frame
-- (the cost of a container that drops content while a Timer ticks, see ui.__tick).
local function loader(count)
    return Column {
        spacing = 4,
        Loader { item = function() return Text { text = ("tick %d"):format(s.tick) } end },
        controls(count),
    }
end

-- A Repeater over a plain Lua table of `count` small item tables, each a static Text: the per-frame cost is the
-- Repeater's own walk over an unchanged model (with `keyed`, what its `key` function adds), not bindings.
local function items(count, keyed)
    local model = {}
    for i = 1, count do model[i] = { id = i, name = "Item " .. i } end
    return Column {
        spacing = 0,
        Repeater {
            model = model,
            key = keyed and function(item) return item.id end or nil,
            delegate = function(item) return Text { text = item.name } end,
        },
    }
end
local function itemsKeyed(count) return items(count, true) end

-- A ScrollView 600 dp tall of `count` static Texts built by the script (no Repeater: no model walk), most of them culled,
-- scrolled on by 40 dp on every animated frame (and back to the top past the end): the cost of a stack's walk over a
-- long page's children, culled or not.
local function scrolled(count)
    local rows = {}
    for i = 1, count do rows[i] = Text { text = "Row " .. i } end
    rows.height, rows.spacing = 600, 0
    local view = ScrollView(rows)
    return Column {
        spacing = 0,
        Timer { interval = 16, running = function() return s.animate end,
                onTriggered = function() view:scrollTo(nil, (s.tick * 40) % (count * 20)) end },
        view,
    }
end

local builders = {
    tiles = tiles, controls = controls, eager = eager, listview = list, table = tableView, nested = nested,
    plots = plots, cards = cards, rectangles = rectangles, cardboxes = cardboxes, loader = loader,
    items = items, itemskey = itemsKeyed, scroll = scrolled,
}

-- The global the harness reads (the header), on purpose.
---@diagnostic disable-next-line: lowercase-global
stress = {
    s = s,
    scenarios = { "tiles", "controls", "eager", "listview", "table", "nested", "plots", "cards", "rectangles",
                  "cardboxes", "loader", "items", "itemskey", "scroll" },
    -- `content`: the scenario's element, when page.lua builds it (scenarios whose code must run in a UI script's own
    -- environment); otherwise the builder of `name` builds it.
    build = function(name, count, content)
        local builder = builders[name]
        if content == nil and not builder then error("unknown scenario '" .. tostring(name) .. "'", 2) end
        return ScrollView {
            padding = 24,
            Column {
                spacing = 24,
                Timer { interval = 16, running = function() return s.animate end,
                        onTriggered = function() s.tick = s.tick + 1 end },
                Text { text = function() return ("%s, count %d, tick %d"):format(name, count, s.tick) end,
                       style = "titleLarge" },
                content or builder(count),
            },
        }
    end,
}
