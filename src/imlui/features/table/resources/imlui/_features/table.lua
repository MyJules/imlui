-- imlui._features.table: the table feature's part of the DSL, internal (not a module for scripts).
-- src/resources/imlui.lua runs it once per Lua state, after the core's parts, when the program links the feature
-- (imlui_add_app's FEATURES table), with `ui` and `dsl`. The Table and TreeNode element types are the feature's
-- (src/imlui/features/table/), registered with the program's types when it links the feature.
local ui, dsl = ...
if type(dsl) ~= "table" then
    error("imlui._features.table is a part of the DSL, not a module: require \"imlui\"", 2)
end
local resolve, lastIndex, isElement, EMPTY = dsl.resolve, dsl.lastIndex, dsl.isElement, dsl.EMPTY
local listCount, listRange = dsl.listCount, dsl.listRange
local dropEntry, filterKeyed, keepNone = dsl.dropEntry, dsl.filterKeyed, dsl.keepNone

ui.TreeNode = ui.element("TreeNode")
dsl.KEEPS_UI_STATE.TreeNode = true -- its open state (TreeNode::saveUiState)

-- The cells of a Table's columns with a `cell` function. The C++ element (imlui.features.table.table) asks for a row's as
-- for a ListView's delegates (`rows` is the model), by the row's index in `rows`, however the rows are sorted. A row's
-- delegate is a Row whose child `c` is the cell of column c; it holds them (their parent, their id scope), and the
-- table renders each in its column.
--
-- tableCount(self, cacheSize): listCount, which drops every row built for other columns first: a cell built for a
-- column would show in the one that took its place. Columns are told apart by their title, key and whether they have a
-- `cell`, not by the function: `columns = function() ... end` makes new ones on each read. One without a title in a list
-- that isn't made on each read is told apart by its table.
--
-- columnTitle(c, made): what stands for the title of column `c`; `made`: the list is made on each read.
local function columnTitle(c, made)
    if type(c) ~= "table" then return c end
    local title = c.title
    if title == nil and not made then return c end
    return title
end

local function tableCount(self, cacheSize)
    local given = self.columns
    local made = type(given) == "function"
        or (type(given) == "table" and rawget(given, "__bind") and not rawget(given, "t"))
    local columns = resolve(self, given) or EMPTY
    local known = rawget(self, "__columns")
    local n, same = lastIndex(columns), known ~= nil
    if same then same = known.n == n end
    for i = 1, n do
        if not same then break end
        local c = columns[i]
        local t = type(c) == "table"
        same = known[3 * i - 2] == columnTitle(c, made) and known[3 * i - 1] == (t and c.key)
            and known[3 * i] == (t and c.cell ~= nil)
    end
    if not same then
        known = { n = n }
        for i = 1, n do
            local c = columns[i]
            local t = type(c) == "table"
            known[3 * i - 2], known[3 * i - 1], known[3 * i] = columnTitle(c, made), t and c.key, t and c.cell ~= nil
        end
        rawset(self, "__columns", known)
        local st = rawget(self, "__view")
        if st then
            for i, c in pairs(st.cache) do st.cache[i] = nil; dropEntry(st, c) end
            filterKeyed(st, keepNone)
        end
    end
    return listCount(self, cacheSize)
end

-- The delegate of row `row`: its columns' cells. A column without a cell has `false` at its index, not a hole: the Row's
-- children are read up to lastIndex, which stops at the border `#` picks when the holes outnumber the cells (a cell in
-- the last of many columns only), and the cells past it would get no parent.
local function tableCells(self, row, index, ids)
    local cells = {}
    local columns = resolve(self, self.columns) or EMPTY
    for i = 1, lastIndex(columns) do
        cells[i] = false
        local c = columns[i]
        local cell = type(c) == "table" and c.cell
        if type(cell) == "function" then
            local el = cell(row, index, ids)
            if el then
                if not isElement(el) then
                    error(("Table: columns[%d].cell must return an element, got a %s"):format(i, type(el)), 0)
                end
                if rawget(el, "__inline") then el = ui.Row { el } end -- an If or a Repeater shows its children in it
                cells[i] = el
            end
        end
    end
    return ui.Row(cells)
end

local newTable = ui.element("Table")
local WEAK_VALUES = { __mode = "v" }
--- Table { columns = { "Name", { title = "Size", key = "size" } }, rows = ... }
function ui.Table(p)
    local self = newTable(p)
    rawset(self, "__modelProp", "rows")
    rawset(self, "__count", tableCount)
    rawset(self, "__range", listRange)
    rawset(self, "__sorted", setmetatable({}, WEAK_VALUES)) -- [1]: the list the C++ element sorted last
    rawset(self, "__cells", function(row, index, ids) return tableCells(self, row, index, ids) end)
    return self
end
