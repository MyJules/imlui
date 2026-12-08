-- The wall clock (os.time, os.date): pinned in every test at 2026-01-15 12:00:00 UTC, in UTC, moving with the app's
-- clock (imlui:/uitest/clock.lua); t:setDate moves it and sets the time zone.
test("starts at the same moment in every test", function(t)
    expect(os.time()):eq(1768478400)
    expect(os.date("%Y-%m-%d %H:%M:%S")):eq("2026-01-15 12:00:00")
    expect(os.date("!%H:%M")):eq("12:00")
    expect(os.date("%z %Z")):eq("+0000 UTC")
end)

test("moves with the app's clock", function(t)
    local start = os.time()
    t:wait(2000)
    -- Headless 2 s exactly (the simulated clock); in watch mode the real clock, which a frame or two may round up.
    local moved = os.time() - start
    expect(moved):ge(2)
    expect(moved):le(3)
    expect(os.date("%H:%M:%S")):matches("^12:00:0[23]$")
    if rawget(_G, "__uitest_watch") == nil then expect(moved):eq(2) end -- headless: exactly
end)

test("t:setDate: a local date in a time zone", function(t)
    t:setDate("2026-12-06T13:07:30", { utcOffset = 3600 })
    expect(os.date("%Y-%m-%d %H:%M:%S %z")):eq("2026-12-06 13:07:30 +0100")
    expect(os.date("!%H:%M:%S")):eq("12:07:30")
    expect(os.time()):eq(1796558850)
    expect(os.date("%Z")):eq("UTC+01:00")
    local d = os.date("*t")
    expect({ d.year, d.month, d.day, d.hour, d.min, d.sec, d.wday, d.isdst }):eq({ 2026, 12, 6, 13, 7, 30, 1, false })
    local u = os.date("!*t")
    expect(u.hour):eq(12)
    -- os.time(table): local time in the zone, normalized and written back.
    expect(os.time({ year = 2026, month = 12, day = 6, hour = 13, min = 7, sec = 30 })):eq(1796558850)
    local tt = { year = 2026, month = 13, day = 1, hour = 0 }
    expect(os.time(tt)):eq(os.time({ year = 2027, month = 1, day = 1, hour = 0 }))
    expect({ tt.year, tt.month, tt.day }):eq({ 2027, 1, 1 })
    expect(os.time({ year = 2026, month = 12, day = 6 })):eq(1796558850 - 3600 - 7 * 60 - 30) -- hour 12 by default
    -- Numbers as text, as Lua's own takes them (what string.match gives).
    expect(os.time({ year = "2026", month = "12", day = "06", hour = "13", min = "07", sec = "30.0" })):eq(1796558850)
    ---@diagnostic disable-next-line: param-type-mismatch
    expect(os.date("%H:%M", "1796558850")):eq("13:07")
    expect(function() return os.time({ year = 2026, month = "May", day = 1 }) end)
        :raises("field 'month' is not an integer")
    expect(function() return os.time({ year = 2026, month = "1.5", day = 1 }) end)
        :raises("field 'month' is not an integer")
    t:wait(1000)
    expect(os.date("%H:%M:%S")):matches("^13:07:3[12]$") -- 31 headless; the real clock in watch mode may be later
end)

test("t:setDate: an instant, a zone of its own, a number, the zone alone", function(t)
    t:setDate("2026-06-01T08:00:00Z")
    expect(os.date("%H:%M")):eq("08:00") -- the zone stays UTC
    t:setDate("2026-06-01T08:00:00-05:30", { zone = "IST" })
    expect(os.date("!%H:%M")):eq("13:30")
    t:setDate(nil, { utcOffset = -19800 })
    expect(os.date("%H:%M %z %Z")):eq("08:00 -0530 UTC-05:30")
    t:setDate(0)
    expect(os.date("!%Y-%m-%d")):eq("1970-01-01")
end)

test("a bad date is refused", function(t)
    local clock = require "uitest.clock" -- what t:setDate calls (a bad argument fails the test there)
    expect(function() clock.set("tomorrow") end):raises("YYYY-MM-DD")
    expect(function() clock.set(1.5) end):raises("whole seconds")
    expect(function() clock.set(nil, { utcOffset = 99 * 3600 }) end):raises("within 18 hours")
    expect(os.time()):eq(1768478400) -- unchanged
end)
