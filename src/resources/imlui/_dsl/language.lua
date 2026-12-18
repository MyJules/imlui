-- imlui._dsl.language: a part of the DSL, internal (not a module for scripts). src/resources/imlui.lua runs it
-- once per Lua state, after the parts before it, with `ui` and `dsl` (what the parts share): see "The parts" there.
--
-- The app's translations: tr(), language(), setLanguage(), languages(). A language is a file next to the entry script,
-- translations/<tag>.lua ("uk", "pt-BR"), which returns { ["English text"] = "its translation", ... }; the English text
-- in the scripts is the key, so one that isn't there shows in English. What the OS prefers, the app's choice (kept over
-- a reload) and imlui's own translated texts are C++'s (imlui.language).
local ui, dsl = ...
if type(dsl) ~= "table" then error("imlui._dsl.language is a part of the DSL, not a module: require \"imlui\"", 2) end
local native = dsl.native

local resourceOk, resource = pcall(require, "imlui.resource")
if not resourceOk then resource = nil end

-- The language the scripts are written in: its file is optional (it gives plurals, or other words).
local SOURCE = "en"

local files    -- { [lowercase tag] = tag as its file spells it }
local texts    -- the translations in use; nil until the first one is needed
local current  -- their language's tag
local plural   -- its rule, pluralRule()'s
local used = false -- a script got a text: another language takes a reload

-------------------------------------------------------------------------------
-- Plurals: the category of a number, by the rules of Unicode CLDR
-------------------------------------------------------------------------------

-- A rule gets the number (not negative), its remainders by 10 and by 100, and whether it is whole.
local function other() return "other" end
local function oneOther(n) return n == 1 and "one" or "other" end
local function oneManyOther(n, _, _, whole) -- "un millón de archivos"
    return n == 1 and "one" or whole and n ~= 0 and n % 1000000 == 0 and "many" or "other"
end
local function french(n, _, _, whole)
    return n < 2 and "one" or whole and n % 1000000 == 0 and "many" or "other"
end
local function zeroOneOther(n) return n <= 1 and "one" or "other" end
local function eastSlavic(_, d, h, whole)
    if not whole then return "other" end
    if d == 1 and h ~= 11 then return "one" end
    if d >= 2 and d <= 4 and (h < 12 or h > 14) then return "few" end
    return "many"
end
local function polish(n, d, h, whole)
    if not whole then return "other" end
    if n == 1 then return "one" end
    if d >= 2 and d <= 4 and (h < 12 or h > 14) then return "few" end
    return "many"
end
local function southSlavic(_, d, h, whole)
    if not whole then return "other" end
    if d == 1 and h ~= 11 then return "one" end
    if d >= 2 and d <= 4 and (h < 12 or h > 14) then return "few" end
    return "other"
end
local function czech(n, _, _, whole)
    if not whole then return "many" end
    return n == 1 and "one" or n >= 2 and n <= 4 and "few" or "other"
end

local RULES = {
    cs = czech, sk = czech, pl = polish, fr = french,
    es = oneManyOther, it = oneManyOther, ca = oneManyOther, pt = french, ["pt-pt"] = oneManyOther, hy = zeroOneOther,
    sl = function(_, _, h, whole)
        if not whole or h == 3 or h == 4 then return "few" end
        return h == 1 and "one" or h == 2 and "two" or "other"
    end,
    lt = function(_, d, h, whole)
        if not whole then return "many" end
        if h >= 11 and h <= 19 then return "other" end
        return d == 1 and "one" or d >= 2 and "few" or "other"
    end,
    lv = function(_, d, h, whole)
        if not whole then return "other" end
        if d == 0 or h >= 11 and h <= 19 then return "zero" end
        return d == 1 and "one" or "other"
    end,
    ro = function(n, _, h, whole)
        if n == 1 then return "one" end
        return (not whole or n == 0 or h >= 1 and h <= 19) and "few" or "other"
    end,
    ar = function(n, _, h, whole)
        if not whole then return "other" end
        if n <= 2 then return n == 0 and "zero" or n == 1 and "one" or "two" end
        return h >= 3 and h <= 10 and "few" or h >= 11 and "many" or "other"
    end,
    he = function(n, _, _, whole)
        return (n == 1 or not whole and n < 1) and "one" or n == 2 and "two" or "other"
    end,
    ga = function(n, _, _, whole)
        if n == 1 then return "one" elseif n == 2 then return "two" elseif not whole then return "other" end
        return n >= 3 and n <= 6 and "few" or n >= 7 and n <= 10 and "many" or "other"
    end,
    cy = function(n)
        return n == 0 and "zero" or n == 1 and "one" or n == 2 and "two" or n == 3 and "few" or n == 6 and "many" or "other"
    end,
}
for rule, languages in pairs {
    [other] = "ja zh ko vi th id ms lo my km",
    [eastSlavic] = "uk ru be",
    [southSlavic] = "sr hr bs",
    [zeroOneOther] = "hi bn fa gu kn am zu",
    [function(_, d) return d ~= 4 and d ~= 6 and d ~= 9 and "one" or "other" end] = "fil tl",
    [function(_, d, h, whole) return whole and d == 1 and h ~= 11 and "one" or "other" end] = "is mk",
} do
    for tag in languages:gmatch("%S+") do RULES[tag] = rule end
end

local CATEGORIES = { zero = true, one = true, two = true, few = true, many = true, other = true }

local function pluralRule(tag)
    tag = tag:lower()
    return RULES[tag] or RULES[tag:match("^%a+")] or oneOther
end

-- The form of `forms` ({ one =, few =, ... }) for the number n; one that isn't there falls back to "other", then "many".
local function formFor(forms, n)
    local category = "other"
    if type(n) == "number" and n == n and n ~= math.huge and n ~= -math.huge then
        n = math.abs(n)
        category = plural(n, n % 10, n % 100, n % 1 == 0)
    end
    return forms[category] or forms.other or forms.many or (select(2, next(forms)))
end

-------------------------------------------------------------------------------
-- The files
-------------------------------------------------------------------------------

local function folder() return (ui.__dir or "app:/") .. "translations/" end

local function findFiles()
    if files ~= nil then return files end
    files = {}
    for _, name in ipairs(resource ~= nil and resource.list and resource.list(folder()) or {}) do
        local tag = name:match("^(%a%a%a?[%w%-]*)%.lua$")
        if tag ~= nil then files[tag:lower()] = tag end
    end
    return files
end

-- The app's language for the first of `wanted` it has: the tag itself, else without its country ("uk-UA": "uk").
-- nil when it has none.
local function match(wanted)
    local have = findFiles()
    for _, tag in ipairs(wanted) do
        tag = tag:gsub("_", "-"):lower()
        while tag ~= nil do
            if have[tag] ~= nil then return have[tag] end
            if tag == SOURCE then return SOURCE end
            tag = tag:match("^(.*)%-[^%-]*$")
        end
    end
    return nil
end

local function wantedLanguage()
    local choice = native.languageChoice and (native.languageChoice()) or nil
    local found = choice ~= nil and match({ choice }) or nil
    return found or match(native.systemLanguages and native.systemLanguages() or {}) or SOURCE
end

-- What the file of `tag` returns; what is wrong with it is reported, and leaves those texts in English.
local function readFile(tag)
    local name = folder() .. tag .. ".lua"
    local chunk, err = resource.load(name, {}) -- data: no globals
    local ok, t = chunk ~= nil, nil
    if ok then ok, t = pcall(chunk) else t = err end
    if ok and type(t) ~= "table" then
        ok, t = false, name .. ": must return a table, { [\"English text\"] = \"translation\", ... }, not a " .. type(t)
    end
    if not ok then
        ui.reportError(tostring(t))
        return {}
    end
    local read = {}
    for english, translation in next, t do
        local wrong
        if type(english) ~= "string" then
            wrong = ("a %s as a key, the English text expected"):format(type(english))
        elseif type(translation) == "table" then
            if next(translation) == nil then wrong = ("no plural forms for \"%s\""):format(english) end
            for category, form in next, translation do
                if not CATEGORIES[category] or type(form) ~= "string" then
                    wrong = ("\"%s\": plural forms are texts named zero, one, two, few, many or other, got %s"):format(
                        english, tostring(category))
                end
            end
        elseif type(translation) ~= "string" then
            wrong = ("\"%s\": a text or its plural forms expected, got a %s"):format(english, type(translation))
        end
        if wrong ~= nil then
            ui.reportError(name .. ": " .. wrong)
        elseif translation ~= "" then -- "" isn't translated yet
            read[english] = translation
        end
    end
    return read
end

-- Loads the texts of the wanted language into `texts`, and returns them.
---@return table<string, string|table<string, string>>
local function loadTexts()
    current = wantedLanguage()
    plural = pluralRule(current)
    texts = findFiles()[current:lower()] ~= nil and readFile(current) or {}
    if native.setOwnTranslations then
        local own = {}
        for _, english in ipairs(native.ownTexts()) do
            if type(texts[english]) == "string" then own[english] = texts[english] end
        end
        native.setOwnTranslations(own)
    end
    return texts
end

--- After a script loaded (ui.__load): imlui's own texts are translated also for one that never called tr().
function ui.__translate()
    if texts == nil then loadTexts() end
end

--- The OS's languages changed (the engine): an app that follows them starts again in the new one.
function ui.__systemLanguages()
    if texts ~= nil and wantedLanguage() ~= current then native.reload() end
end

-------------------------------------------------------------------------------
-- The functions
-------------------------------------------------------------------------------

--- tr(text, values?) -> `text`, as the scripts have it in English, in the app's language; itself when it isn't
--- translated. `values` fills in its {names}: tr("Hello, {name}", { name = user.name }). `n` also picks the plural:
--- tr("{n} files", { n = #files }).
function ui.tr(text, values)
    if type(text) ~= "string" then error("tr: the text in English expected, got " .. type(text), 2) end
    if values ~= nil and type(values) ~= "table" then
        error("tr: a table of values expected, { name = ... }, got " .. type(values), 2)
    end
    local found = (texts or loadTexts())[text] or text
    used = true
    if type(found) == "table" then found = formFor(found, values and values.n) end
    if values == nil then return found end
    return (found:gsub("{([%a_][%w_]*)}", function(name)
        local v = values[name]
        if v == nil then return nil end -- left as it is
        if math.type(v) == "float" then v = math.tointeger(v) or v end
        return tostring(v)
    end))
end

--- language() -> the tag of the language in use: its file's name ("uk"), "en" without one.
function ui.language()
    if texts == nil then loadTexts() end
    return current
end

--- languages() -> the tags the app has, sorted: its files' and "en".
function ui.languages()
    local tags = { [SOURCE] = true }
    for _, tag in next, findFiles() do tags[tag] = true end
    local list = {}
    for tag in next, tags do list[#list + 1] = tag end
    table.sort(list)
    return list
end

--- setLanguage(tag) chooses the app's language, nil the system's again. The script runs again in it, as after a hot
--- reload (states keep their values); at the top of the entry script, before the first tr(), it takes effect at once.
--- A choice made while the app runs wins over one a script makes as it loads (the language an app saved), so the
--- script that runs again doesn't undo it. The choice isn't saved: an app keeps it in ui.storage.
function ui.setLanguage(tag)
    if tag ~= nil and (type(tag) ~= "string" or not tag:match("^%a%a%a?[%w%-_]*$")) then
        error("setLanguage: a language's tag (\"uk\", \"pt-BR\") or nil expected, got " .. tostring(tag), 2)
    end
    if tag ~= nil and match({ tag }) == nil then
        native.log("warn", ("setLanguage: no %s%s.lua: the system's language is used"):format(folder(), tag))
    end
    local running = not ui.__loading
    if not running and select(2, native.languageChoice()) then return end
    native.setLanguageChoice(tag, running)
    if texts == nil or wantedLanguage() == current then return end
    if used then native.reload() else loadTexts() end
end
