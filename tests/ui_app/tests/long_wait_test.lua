-- A long t:wait: headless the simulated clock jumps; in watch mode the wait sleeps --max-wait (2 s by default) and
-- skips the app's clock ahead by the rest, so these take seconds to watch, not minutes. Either way the timers due by
-- then fire once each, in due order, at the frame after the wait (an interval late by many periods fires once and
-- skips the missed ones), and the wall clock moves with the app's. ui_tests.watch_long_wait runs it watched.
test("a ten-minute wait fires the timers due by then", function(t)
    local fired = {}
    local ticks = 0
    local interval = ui.setInterval(function()
        ticks = ticks + 1
        fired[#fired + 1] = "interval"
    end, 60 * 1000)
    ui.setTimeout(function() fired[#fired + 1] = "3 min" end, 3 * 60 * 1000)
    local late = false
    ui.setTimeout(function() late = true end, 30 * 60 * 1000)
    local startTime, startDate = ui.time(), os.time()

    t:wait(10 * 60 * 1000)
    expect(fired):eq({ "interval", "3 min" })
    expect(ticks):eq(1)
    expect(late):eq(false)
    local moved = os.time() - startDate
    expect(moved):ge(600)
    expect(moved):le(605) -- watch mode: a few real frames on top
    expect(os.date("%H:%M")):eq("12:10")
    expect(ui.time() - startTime >= 600):eq(true)

    -- The interval's next period: 11 minutes after it was set.
    t:wait(60 * 1000)
    expect(ticks):eq(2)
    expect(late):eq(false)
    ui.clearTimer(interval)
end)

test("the clock goes on from where the wait left it", function(t)
    local before = ui.time()
    t:wait(5 * 60 * 1000)
    local after = ui.time()
    expect(after - before >= 300):eq(true)
    t:frames(2)
    expect(ui.time() >= after):eq(true) -- monotonic past the skip
    expect(os.date("%H:%M")):eq("12:05")
end)
