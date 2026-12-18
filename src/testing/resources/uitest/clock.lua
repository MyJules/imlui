--[==[
  uitest.clock — the wall clock of a UI test: os.time() and os.date() pinned to a date that moves with the app's clock.

  Served as imlui:/uitest/clock.lua by imlui_testing, never part of an app. The runner installs it in every test's Lua
  state before the app's entry script runs (headless: imlui.testing.ui_tests; watch mode: imlui:/uitest/watch.lua), so
  an app that shows a date or a time shows the same one on every run and every machine:

      clock.install()     os.time() is clock.DEFAULT (2026-01-15 12:00:00 UTC) when it runs, and moves with ui.time()
                          from then on: the simulated clock headless (frames and t:wait), the real one in watch mode.
                          The time zone is UTC: os.date's local time is UTC.
      clock.set(when, opts)
                          t:setDate: `when` is the Unix time, or a date "YYYY-MM-DD[THH:MM[:SS]]" (a space for the
                          T too) in the zone's local time, or with a zone of its own ("Z", "+01:00", "-0530"); nil keeps
                          the instant. opts.utcOffset (seconds east of UTC) is the time zone from then on: os.date's
                          local time is UTC plus it. The clock goes on moving from there.
      clock.now()         os.time()

  What the pinned functions do, as Lua's do in a zone of that fixed offset (no daylight saving time):

      os.time()           the pinned instant, whole seconds
      os.time(t)          t's fields as local time in the pinned zone (hour 12, min 0, sec 0 when missing), normalized
                          (month 13 is next January) and written back into t, as Lua's os.time does
      os.date(fmt, t)     fmt as Lua's os.date takes it ("%c" by default; "!" for UTC; "*t" and "!*t" for a table
                          with isdst = false), at t (default: now), in the pinned zone; %z is its offset ("+0100") and
                          %Z its name ("UTC", "UTC+01:00", or opts.zone)

  clock.install() also pins how the OS writes dates (native.injectDatePreferences({})): the pickers are in English, the
  week from Sunday, MM/dd/yyyy and the 12-hour clock, unless the app sets its own (dateLocale).
  And the language: the system's is English, and no setLanguage() of the test before is left.

  os.clock() isn't pinned: it is the CPU time the process used, which code measures work with, and a loop that waits
  for it to move must see it move.
]==]

local ui = require("imlui")
local native = require("imlui.native")

local clock = {}

--- The instant os.time() starts at: 2026-01-15 12:00:00 UTC.
clock.DEFAULT = 1768478400

local realDate, realTime = os.date, os.time

local base = clock.DEFAULT -- the Unix time at `started`
local started = 0          -- ui.time() when `base` was set
local offset = 0           -- the zone's offset, seconds east of UTC
local zone = nil           -- the zone's name for %Z, nil: made from the offset

--- Days from 1970-01-01 to the civil date y-m-d (proleptic Gregorian; m 1-12, d any integer).
local function daysFromCivil(y, m, d)
    if m <= 2 then y = y - 1 end
    local era = y // 400
    local yoe = y - era * 400
    local doy = (153 * ((m + 9) % 12) + 2) // 5 + d - 1
    local doe = yoe * 365 + yoe // 4 - yoe // 100 + doy
    return era * 146097 + doe - 719468
end

--- Seconds since 1970-01-01 00:00 UTC of the fields as UTC (any range: month 13 is next January, day 0 the last of
--- the month before).
local function utcSeconds(year, month, day, hour, min, sec)
    local m0 = month - 1
    year, m0 = year + m0 // 12, m0 % 12
    return (daysFromCivil(year, m0 + 1, 1) + day - 1) * 86400 + hour * 3600 + min * 60 + sec
end

function clock.now() return base + math.floor(ui.time() - started) end

--- "+0100" for 3600, "-0530" for -19800.
local function offsetText(seconds, colon)
    local sign = seconds < 0 and "-" or "+"
    local a = math.abs(seconds)
    return ("%s%02d%s%02d"):format(sign, a // 3600, colon and ":" or "", a % 3600 // 60)
end

local function zoneName()
    if zone ~= nil then return zone end
    if offset == 0 then return "UTC" end
    return "UTC" .. offsetText(offset, true)
end

-- `v` as an integer, a number in a string too, as Lua's C functions take one; else raises `what`.
local function integer(v, what, level)
    if type(v) == "string" then v = tonumber(v) end
    if math.type(v) == "integer" then return v end
    if math.type(v) == "float" and v == math.floor(v) and v >= math.mininteger and v <= math.maxinteger then
        return math.tointeger(v)
    end
    error(what, level + 1)
end

local function date(fmt, t)
    if fmt == nil then fmt = "%c" end
    if type(fmt) ~= "string" then error("bad argument #1 to 'date' (string expected, got " .. type(fmt) .. ")", 2) end
    t = t == nil and clock.now() or integer(t, "bad argument #2 to 'date' (number has no integer representation)", 2)
    local utc = fmt:sub(1, 1) == "!"
    if utc then fmt = fmt:sub(2) end
    local shift = utc and 0 or offset
    if fmt:sub(1, 2) == "*t" then
        local r = realDate("!*t", t + shift)
        r.isdst = false
        return r
    end
    -- The zone's own %z and %Z (the C library's would name UTC, which "!" formats in); the rest as Lua formats it.
    fmt = fmt:gsub("%%(.)", function(c)
        if c == "z" then return utc and "+0000" or offsetText(offset) end
        if c == "Z" then return utc and "UTC" or (zoneName():gsub("%%", "%%%%")) end
        return nil
    end)
    return realDate("!" .. fmt, t + shift)
end

local function field(t, key, default)
    local v = rawget(t, key)
    if v == nil then
        if default == nil then error("field '" .. key .. "' missing in date table", 3) end
        return default
    end
    return integer(v, "field '" .. key .. "' is not an integer", 3)
end

local function time(t)
    if t == nil then return clock.now() end
    if type(t) ~= "table" then error("bad argument #1 to 'time' (table expected, got " .. type(t) .. ")", 2) end
    local s = utcSeconds(field(t, "year"), field(t, "month"), field(t, "day"), field(t, "hour", 12),
        field(t, "min", 0), field(t, "sec", 0)) - offset
    -- Normalized and written back, as Lua's os.time does after mktime.
    for k, v in pairs(realDate("!*t", s + offset) --[[@as osdate]]) do t[k] = v end
    t.isdst = false
    return s
end

-- "2026-12-06T13:07:30+01:00" -> its Unix time; the local part in the zone `localOffset` without a zone of its own.
local function parse(text, localOffset)
    local y, mo, d, rest = text:match("^(%d%d%d%d)%-(%d%d)%-(%d%d)(.*)$")
    if y == nil then return nil end
    local h, mi, s = 0, 0, 0
    local hh, mm, tail = rest:match("^[T ](%d%d):(%d%d)(.*)$")
    if hh ~= nil then -- (digits matched: tonumber can't fail)
        h, mi, rest = tonumber(hh) --[[@as integer]], tonumber(mm) --[[@as integer]], tail
        local ss, tail2 = rest:match("^:(%d%d)(.*)$")
        if ss ~= nil then s, rest = tonumber(ss) --[[@as integer]], tail2 end
    end
    local off = localOffset
    if rest == "Z" then
        off = 0
    elseif rest ~= "" then
        local sign, oh, om = rest:match("^([+-])(%d%d):?(%d%d)$")
        if sign == nil then return nil end
        off = (tonumber(oh) * 3600 + tonumber(om) * 60) * (sign == "-" and -1 or 1)
    end
    y, mo, d = tonumber(y), tonumber(mo), tonumber(d)
    if mo < 1 or mo > 12 or d < 1 or d > 31 or h > 23 or mi > 59 or s > 60 then return nil end
    return utcSeconds(y, mo, d, h, mi, s) - off
end

--- Pins the clock: see the header. Raises on a bad argument (the message without a location: the caller adds it).
function clock.set(when, opts)
    if opts ~= nil and type(opts) ~= "table" then error("the options must be a table, got " .. type(opts), 0) end
    local newOffset = offset
    if opts ~= nil and opts.utcOffset ~= nil then
        local o = opts.utcOffset
        local whole = type(o) == "number" and math.tointeger(o) or nil
        if whole == nil or math.abs(whole) > 18 * 3600 then
            error("utcOffset is whole seconds east of UTC, within 18 hours, got " .. tostring(o), 0)
        end
        newOffset = whole
    end
    if opts ~= nil and opts.zone ~= nil and type(opts.zone) ~= "string" then
        error("zone is the name %Z shows, a string, got " .. type(opts.zone), 0)
    end
    local instant
    if when == nil then
        instant = clock.now()
    elseif type(when) == "number" then
        instant = math.tointeger(when)
        if instant == nil then error("the Unix time must be whole seconds, got " .. tostring(when), 0) end
    elseif type(when) == "string" then
        instant = parse(when, newOffset)
        if instant == nil then
            error("a date \"YYYY-MM-DD\", \"YYYY-MM-DDTHH:MM[:SS]\" (optionally with \"Z\" or \"+HH:MM\") expected, got \""
                .. when .. "\"", 0)
        end
    else
        error("a Unix time or a date string expected, got " .. type(when), 0)
    end
    base, started, offset = instant, ui.time(), newOffset
    if opts ~= nil and opts.zone ~= nil then
        zone = opts.zone
    elseif opts ~= nil and opts.utcOffset ~= nil then
        zone = nil
    end
end

--- Pins os.time and os.date at clock.DEFAULT, in UTC, from now on (see the header).
function clock.install()
    base, started, offset, zone = clock.DEFAULT, ui.time(), 0, nil
    os.time, os.date = time, date
    native.injectDatePreferences({})
    native.injectSystemLanguages({ "en" })
    native.setLanguageChoice(nil)
end

--- The real os.time and os.date, for the library's own use (none today) and tools.
clock.realTime, clock.realDate = realTime, realDate

return clock
