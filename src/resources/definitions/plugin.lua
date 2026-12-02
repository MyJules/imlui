-- LuaLS (lua-language-server) plugin for imlui scripts: makes app-level element ids known names in the editor.
-- Not loaded at run time: an app writes it next to the definitions (`--lua-defs <dir>`), and the editor's .luarc.json
-- loads it with `"runtime.plugin"` (imlui_add_lua_definitions(... LUARC ...) does both; docs/extending.md, "Editor
-- support: Lua definitions").
--
-- `Text { id = "title" }` registers the element as `title`, a free name of every UI script (imlui.lua, ui.registerId).
-- The language server sees only a string, so `title.text` is an undefined global to it. For each such id in a file,
-- this plugin adds `_G.title = Text {}` to the text the server analyses (the file itself is left alone, and the
-- server maps positions back, so its diagnostics keep their lines), so the name is defined in the whole workspace and
-- typed like what the constructor returns. The declarations go on one line under `---@diagnostic disable-next-line`,
-- right before the chunk's final `return` (nothing may follow it), or at the end of a file without one.
--
-- Not an app-level id, so skipped (the runtime registers it in a scope of its own, reached as `ids.name`):
--  * one inside the function given to `component(...)` (or `ui.component(...)`),
--  * inside a function assigned to `delegate` (Repeater, ListView),
--  * inside any function with a parameter named `ids` (a component builder or a delegate defined elsewhere).
-- Also skipped: an id that isn't a Lua name, and one that collides with a global the definitions declare (`state`,
-- a `ui` member, an element constructor, a singleton) or a Lua global: the runtime reports those (ui.checkId).
-- A heuristic over the text, not over the program: ids built by code (`id = name .. i`) aren't seen.

local KEYWORDS = {}
for word in ([[and break do else elseif end false for function global goto if in local nil not or repeat return then
true until while]]):gmatch("%a+") do KEYWORDS[word] = true end

-- Names an id must not take: the Lua 5.5 globals, `ui`, and what the definitions next to this file declare.
local TAKEN = { ui = true, _ENV = true }
for name in ([[_G _VERSION assert collectgarbage coroutine debug dofile error getmetatable io ipairs load loadfile math
next os package pairs pcall print rawequal rawget rawlen rawset require select setmetatable string table tonumber
tostring type utf8 warn xpcall]]):gmatch("[%w_]+") do TAKEN[name] = true end

local function readDefinitions()
    local source = debug.getinfo(1, "S").source
    if source:sub(1, 1) ~= "@" then return end
    local dir = source:sub(2):match("^(.*[/\\])") or ""
    for _, file in ipairs({ "imlui.lua", "types.lua" }) do
        local f = io.open(dir .. file, "r")
        if f then
            for line in f:lines() do
                local name = line:match("^function ui%.([%a_][%w_]*)") or line:match("^function ([%a_][%w_]*)%s*%(")
                    or line:match("^ui%.([%a_][%w_]*)%s*=") or line:match("^([%a_][%w_]*)%s*=")
                if name then TAKEN[name] = true end
            end
            f:close()
        end
    end
end
readDefinitions()

-- The tokens of `text` that matter here: { kind, value, start } with kind "name", "string" (value: its text when it
-- has no escapes, else false) or "op" (value: the operator; "==" is one), and the byte it starts at. Comments,
-- numbers and whitespace are dropped.
local function tokenize(text)
    local tokens, n, i, len = {}, 0, 1, #text
    local function push(kind, value, at)
        n = n + 1
        tokens[n] = { kind, value, at }
    end
    -- Skips a long bracket opening at `i` (`[[`, `[==[`); returns the index after it closes, or nil if it isn't one.
    local function longBracket(at)
        local eq = text:match("^%[(=*)%[", at)
        if not eq then return nil end
        local _, close = text:find("]" .. eq .. "]", at + #eq + 2, true)
        return (close or len) + 1
    end
    while i <= len do
        local c = text:sub(i, i)
        if c:find("%s") then
            i = (text:find("%S", i) or len + 1)
        elseif c == "-" and text:sub(i + 1, i + 1) == "-" then
            i = longBracket(i + 2) or (text:find("\n", i, true) or len) + 1
        elseif c == '"' or c == "'" then
            local j, escaped = i + 1, false
            while j <= len do
                local d = text:sub(j, j)
                if d == "\\" then
                    escaped = true
                    j = j + 2
                elseif d == c or d == "\n" then
                    break
                else
                    j = j + 1
                end
            end
            push("string", not escaped and text:sub(i + 1, j - 1), i)
            i = j + 1
        elseif c == "[" and text:find("^%[=*%[", i) then
            push("string", false, i)
            i = longBracket(i) or len + 1
        elseif c:find("[%a_]") then
            local _, e = text:find("^[%w_]+", i)
            push("name", text:sub(i, e), i)
            i = e + 1
        elseif c:find("%d") or (c == "." and text:find("^%.%d", i)) then
            local _, e = text:find("^[%w_.]+", i)
            i = e + 1
        elseif c == "=" and text:sub(i + 1, i + 1) == "=" then
            push("op", "==", i)
            i = i + 2
        else
            push("op", c, i)
            i = i + 1
        end
    end
    return tokens, n
end

local function isName(tok, value) return tok ~= nil and tok[1] == "name" and (value == nil or tok[2] == value) end
local function isOp(tok, value) return tok ~= nil and tok[1] == "op" and tok[2] == value end

-- The constructor `{` at token `k` is called with: the name chain right before it (`Text`, `ui.Text`), or nil.
local function constructorBefore(tokens, k)
    local j = k - 1
    if not isName(tokens[j]) or KEYWORDS[tokens[j][2]] then return nil end
    local chain = tokens[j][2]
    while isOp(tokens[j - 1], ".") and isName(tokens[j - 2]) and not KEYWORDS[tokens[j - 2][2]] do
        j = j - 2
        chain = tokens[j][2] .. "." .. chain
    end
    if isOp(tokens[j - 1], ":") or isOp(tokens[j - 1], ".") then return nil end -- a method call, or `a[b].c {}`
    return chain
end

-- Whether the function whose `function` keyword is token `k` builds in an id scope of its own (see the top).
local function isScopedFunction(tokens, k, n)
    local before, before2 = tokens[k - 1], tokens[k - 2]
    if isOp(before, "(") and isName(before2, "component") then return true end
    if isOp(before, "=") and isName(before2, "delegate") then return true end
    local j = k + 1
    while j <= n and not isOp(tokens[j], "(") do j = j + 1 end
    for p = j + 1, n do
        local tok = tokens[p]
        if isOp(tok, ")") then break end
        if isName(tok, "ids") then return true end
    end
    return false
end

-- The app-level ids of `text`, in order: { name, constructor }, and the byte of the chunk's own `return` (the last one
-- outside every block), or nil.
local function appLevelIds(text)
    local tokens, n = tokenize(text)
    local blocks, scoped = {}, 0  -- open blocks (true: a scoped function), and how many of them are scoped
    local brackets = {}           -- open brackets: { char, constructor or nil, #blocks when opened }
    local found, seen, chunkReturn = {}, {}, nil
    for k = 1, n do
        local tok = tokens[k]
        local kind, value = tok[1], tok[2]
        if kind == "name" then
            if value == "function" then
                local s = isScopedFunction(tokens, k, n)
                blocks[#blocks + 1] = s
                if s then scoped = scoped + 1 end
            elseif value == "do" or value == "if" or value == "repeat" then
                blocks[#blocks + 1] = false
            elseif value == "return" and #blocks == 0 then
                chunkReturn = tok[3]
            elseif (value == "end" or value == "until") and #blocks > 0 then
                if blocks[#blocks] then scoped = scoped - 1 end
                blocks[#blocks] = nil
            elseif value == "id" and scoped == 0 and isOp(tokens[k + 1], "=") then
                local top, str, after = brackets[#brackets], tokens[k + 2], tokens[k + 3]
                local prev = tokens[k - 1]
                if top and top[1] == "{" and top[2] and top[3] == #blocks
                    and (isOp(prev, "{") or isOp(prev, ",") or isOp(prev, ";"))
                    and str and str[1] == "string" and str[2]
                    and (isOp(after, ",") or isOp(after, ";") or isOp(after, "}")) then
                    local name = str[2]
                    if name:find("^[%a_][%w_]*$") and not KEYWORDS[name] and not TAKEN[name] and not seen[name] then
                        seen[name] = true
                        found[#found + 1] = { name, top[2] }
                    end
                end
            end
        elseif kind == "op" then
            if value == "{" then
                brackets[#brackets + 1] = { "{", constructorBefore(tokens, k), #blocks }
            elseif value == "(" or value == "[" then
                brackets[#brackets + 1] = { value, nil, #blocks }
            elseif (value == "}" or value == ")" or value == "]") and #brackets > 0 then
                brackets[#brackets] = nil
            end
        end
    end
    return found, chunkReturn
end

---@param uri string
---@param text string
---@return { start: integer, finish: integer, text: string }[]?
local function onSetText(uri, text)
    if not uri:find("%.lua$") then return nil end
    local ids, chunkReturn = appLevelIds(text)
    if #ids == 0 then return nil end
    -- Before the chunk's `return` (nothing may follow it), else at the end: after the locals they may name. One line,
    -- so one `disable-next-line` covers it and the diagnostics of the file's own lines stay as they are.
    local decls = {}
    for i, id in ipairs(ids) do decls[i] = ("_G.%s = %s {}"):format(id[1], id[2]) end
    local at = chunkReturn or #text + 1
    local inserted = "\n---@diagnostic disable-next-line\n" .. table.concat(decls, "; ") .. "\n"
    return { { start = at, finish = at - 1, text = inserted } }
end

-- The server reads its hooks from this chunk's environment. Set without a global assignment, so the editor, which
-- reads this file as part of the definitions, doesn't see an `OnSetText` global in the scripts.
rawset(_ENV, "OnSetText", onSetText)
