-- The DatePicker, the TimePicker and the Calendar (main.lua's, shown by `pickers.shown`), in both designs, with the
-- mouse and the keyboard. The clock is pinned (t:setDate) and so is what the OS prefers (English, weeks from Sunday).
local native = require("imlui.native")

local function open(t, design)
    ui.theme { design = design or "material" }
    t:setDate("2026-12-07T14:20:00")
    pickers.shown = true
    expect("due"):visible()
end

--- Parts of a picker: part("due", "2026-12-24"). They are on screen while its popup is.
local function part(id, name) return { id = id, part = name } end
local function shown(t, id, name)
    t:frames(2)
    return ui.rectOf(id, name) ~= nil
end
--- Material's popup, whose first box takes the focus.
local function openTime(t)
    t:click(part("at", "open"))
    t:frames(4)
end
--- Types digit by digit, as people do: a complete box hands the focus on.
local function digits(t, text)
    for c in text:gmatch(".") do
        t:type(c)
        t:frames(3)
    end
end
--- What a field shows is its own: read through the value, and typed over with the keyboard.
local function retype(t, id, text)
    t:click(id)
    t:frames(3) -- Fluent's label, clicked, hands the focus on
    t:press("Ctrl+A")
    if text == "" then t:press("Delete") else t:type(text) end
end

for _, design in ipairs({ "material", "fluent" }) do
    test(design .. ": a day is picked with the mouse", function(t)
        open(t, design)
        expect(shown(t, "due", "2026-12-18")):falsy()
        t:click(part("due", "open"))
        t:click(part("due", "2026-12-24"))
        if design == "material" then
            expect(pickers.date, "before OK"):eq("2026-12-18")
            t:click(part("due", "ok"))
        end
        expect(pickers.date):eq("2026-12-24")
        expect(pickers.last):eq("2026-12-24")
        expect(pickers.changes):eq(1)
        expect(shown(t, "due", "2026-12-18"), "closed"):falsy()
    end)

    test(design .. ": a disabled day can't be picked", function(t)
        open(t, design)
        t:click(part("due", "open"))
        t:click(part("due", "2026-12-25"))
        if design == "material" then t:click(part("due", "ok")) end
        expect(pickers.date):eq("2026-12-18")
    end)

    test(design .. ": the keyboard opens the calendar, moves over the months and picks", function(t)
        open(t, design)
        t:click("due")
        t:press("DownArrow")
        expect(shown(t, "due", "2026-12-18"), "open"):truthy()
        t:press("RightArrow", "DownArrow", "Enter") -- the 19th, the 26th
        expect(pickers.date):eq("2026-12-26")
        expect(shown(t, "due", "2026-12-18"), "closed"):falsy()
        -- The focus is back in the field.
        t:frames(3)
        t:press("DownArrow", "DownArrow", "Enter") -- over the year's end
        expect(pickers.date):eq("2027-01-02")
        t:frames(3)
        t:press("DownArrow", "PageUp", "Home", "Enter") -- December 2nd, a Wednesday: its week's Sunday
        expect(pickers.date):eq("2026-11-29")
        t:frames(3)
        t:press("DownArrow", "Shift+PageDown", "End", "Enter")
        expect(pickers.date):eq("2027-12-04")
        t:frames(3)
        t:press("DownArrow", "LeftArrow", "Escape")
        expect(pickers.date, "Escape drops it"):eq("2027-12-04")
        expect(shown(t, "due", "2027-12-04")):falsy()
        t:frames(3)
        t:type("3/4/2028") -- selected, in the field again
        t:press("Enter")
        expect(pickers.date):eq("2028-03-04")
    end)

    test(design .. ": a month and a year are picked", function(t)
        open(t, design)
        t:click(part("due", "open"))
        t:click(part("due", "year"))
        t:click(part("due", "2028"))
        if design == "material" then t:click(part("due", "month")) end
        t:click(part("due", "2028-02"))
        t:click(part("due", "2028-02-29"))
        if design == "material" then t:click(part("due", "ok")) end
        expect(pickers.date):eq("2028-02-29")
    end)

    test(design .. ": the arrows turn the months within min and max", function(t)
        open(t, design)
        pickerProps.date = { min = "2026-11-20", max = "2026-12-20" }
        t:click(part("due", "open"))
        t:click(part("due", "next"))
        expect(shown(t, "due", "2027-01-31"), "no day of January can be picked"):falsy()
        t:click(part("due", "previous"))
        expect(shown(t, "due", "2026-11-01")):truthy()
        t:click(part("due", "2026-11-19")) -- before min
        t:click(part("due", "2026-11-20"))
        if design == "material" then t:click(part("due", "ok")) end
        expect(pickers.date):eq("2026-11-20")
    end)

    test(design .. ": a click elsewhere closes it and picks nothing", function(t)
        open(t, design)
        t:click(part("due", "open"))
        native.injectMouse(630, 470, true)
        t:frames(2)
        native.injectMouse(630, 470, false)
        expect(shown(t, "due", "2026-12-18")):falsy()
        expect(pickers.date):eq("2026-12-18")
    end)

    test(design .. ": clearing", function(t)
        open(t, design)
        t:click(part("due", "open"))
        expect(shown(t, "due", "clear"), "not clearable"):falsy()
        t:press("Escape")
        retype(t, "due", "")
        t:press("Enter")
        expect(pickers.date, "an emptied text goes back"):eq("2026-12-18")

        pickerProps.date = { clearable = true }
        t:click(part("due", "open"))
        t:click(part("due", "clear"))
        expect(pickers.date):eq("")
        expect(pickers.last):eq("")
        -- Empty: the calendar shows today.
        t:click(part("due", "open"))
        expect(shown(t, "due", "2026-12-07")):truthy()
        t:press("Escape")
        pickers.date = "2026-12-18"
        t:frames(2)
        retype(t, "due", "")
        t:press("Tab")
        expect(pickers.date, "by deleting the text"):eq("")
    end)

    test(design .. ": a theme switched while the calendar is open", function(t)
        open(t, design)
        t:click(part("due", "open"))
        ui.theme { design = design, dark = true }
        t:frames(3)
        ui.theme { design = design == "material" and "fluent" or "material" }
        t:frames(3)
        expect(shown(t, "due", "2026-12-24")):truthy()
        ui.theme { design = design }
        t:frames(3)
        t:press("Escape")
        expect(shown(t, "due", "2026-12-24")):falsy()
    end)
end

test("a date is typed, leniently", function(t)
    open(t)
    for text, date in pairs({ ["1/5/27"] = "2027-01-05", ["12-31"] = "2026-12-31", ["2024-02-29"] = "2024-02-29",
                              ["Mar 3 2026"] = "2026-03-03", ["02292028"] = "2028-02-29" }) do
        retype(t, "due", text)
        t:press("Enter")
        expect(pickers.date, text):eq(date)
    end
    retype(t, "due", "7/4/2026")
    t:click("after") -- committed by leaving the field
    expect(pickers.date):eq("2026-07-04")
end)

-- What the format leaves out (the year, the century) isn't read back from the text the field wrote itself.
test("a date whose text is edited and put back stays", function(t)
    open(t)
    for format, date in pairs({ ["d MMM"] = "2025-12-07", ["MM/dd/yy"] = "1930-05-06" }) do
        pickerProps.date = { locale = { dateFormat = format } }
        pickers.date = date
        t:frames(2)
        t:click("due")
        t:press("End")
        t:type("1")
        t:press("Backspace", "Enter")
        expect(pickers.date, format):eq(date)
    end
    expect(pickers.changes):eq(0)
    expect(pickers.rejected):eq("")
end)

test("a text that isn't an allowed date is rejected and stays", function(t)
    open(t)
    pickerProps.date = { max = "2026-12-31" }
    for _, text in ipairs({ "nonsense", "2/30/2026", "1/1/2027", "12/25/2026" }) do
        retype(t, "due", text)
        t:press("Enter")
        expect(pickers.rejected):eq(text)
        expect(pickers.date):eq("2026-12-18")
    end
    expect(pickers.changes):eq(0)
    -- Set by the script, the value shows again; typed over, it is taken.
    retype(t, "due", "12/24/2026")
    t:press("Enter")
    expect(pickers.date):eq("2026-12-24")
end)

test("Escape in the field drops what was typed", function(t)
    open(t)
    retype(t, "due", "1/1/2030")
    t:press("Escape")
    t:click("after")
    expect(pickers.date):eq("2026-12-18")
    expect(pickers.rejected):eq("")
end)

-- A script's focus() on the field being typed in: what is typed next goes on, nothing is selected.
test("focus() while a date is typed changes nothing", function(t)
    open(t)
    retype(t, "due", "1/5/")
    ui.ids.due:focus()
    t:frames(3)
    t:type("27")
    t:press("Enter")
    expect(pickers.rejected):eq("")
    expect(pickers.date):eq("2027-01-05")
end)

test("an invalid value from the script is reported, and shows as none", function(t)
    open(t)
    t:expectError("a date \"YYYY-MM-DD\"", function()
        pickers.date = "2026-02-30"
        t:frames(2)
        pickers.date = "2026-12-18"
    end)
    t:expectError("a time \"HH:MM\"", function()
        pickers.time = "25:00"
        t:frames(2)
        pickers.time = ""
    end)
end)

test("min after max: nothing can be picked", function(t)
    open(t)
    pickerProps.date = { min = "2026-12-20", max = "2026-12-10" }
    t:click(part("due", "open"))
    t:click(part("due", "2026-12-15"))
    t:click(part("due", "ok"))
    t:click(part("due", "next"))
    t:press("PageDown", "PageUp", "Enter")
    t:press("Escape")
    expect(pickers.date):eq("2026-12-18")
    retype(t, "due", "12/15/2026")
    t:press("Enter")
    expect(pickers.rejected):eq("12/15/2026")
end)

test("the calendar's ends: the years 1 and 9999", function(t)
    open(t)
    for _, date in ipairs({ "0001-01-01", "9999-12-31" }) do
        pickers.date = date
        t:frames(2)
        t:click(part("due", "open"))
        t:press("PageUp", "PageDown", "LeftArrow", "RightArrow", "UpArrow", "DownArrow")
        t:click(part("due", "year"))
        t:click(part("due", "previousYear"))
        t:click(part("due", "nextYear"))
        t:press("Escape")
    end
    expect(pickers.changes):eq(0)
end)

test("not editable: the whole field opens the calendar", function(t)
    open(t)
    pickerProps.date = { editable = false }
    t:click("due", { x = 40 })
    expect(shown(t, "due", "2026-12-18")):truthy()
    t:press("Escape")
    expect(shown(t, "due", "2026-12-18")):falsy()
    t:press("Enter") -- the focus is on the field, a button
    expect(shown(t, "due", "2026-12-18")):truthy()
end)

test("a disabled field doesn't open", function(t)
    open(t)
    pickerProps.date = { enabled = false }
    t:frames(2)
    t:click(part("due", "open"))
    expect(shown(t, "due", "2026-12-18")):falsy()
end)

test("a value set while the field is focused shows in it", function(t)
    open(t)
    pickerProps.date = { clearable = true }
    t:click("due")
    pickers.date = "2027-01-05"
    t:frames(2)
    t:press("End", "Backspace")
    t:type("8") -- in 01/05/2027
    t:press("Enter")
    expect(pickers.date):eq("2028-01-05")
    t:click("due")
    pickers.date = ""
    t:frames(2)
    t:type("12/24/2026")
    pickers.date = "2027-02-02" -- what is being typed stays
    t:frames(2)
    t:press("Enter")
    expect(pickers.date):eq("2026-12-24")
end)

test("a tap opens the calendar, without editing the text", function(t)
    open(t)
    local r = t:rect("due")
    local x, y = (r.x + 40) * ui.contentScale(), (r.y + r.height / 2) * ui.contentScale()
    native.injectTouch(1, "down", x, y)
    t:frames(2)
    native.injectTouch(1, "up", x, y)
    expect(shown(t, "due", "2026-12-18")):truthy()
end)

test("the locale: of the app, of one picker, and back", function(t)
    open(t)
    local english = ui.dateLocale()
    expect({ english.firstDayOfWeek, english.dateFormat, english.hour24 }):eq({ "sunday", "MM/dd/yyyy", false })
    ui.dateLocale { firstDayOfWeek = "monday", dateFormat = "dd.MM.yyyy", hour24 = true }
    t:click(part("due", "open"))
    -- December 1st 2026 is a Tuesday: the second column of a week that starts on Monday.
    local first, second = t:rect(part("due", "2026-11-30")), t:rect(part("due", "2026-12-01"))
    expect(second.y):near(first.y, 0.5)
    expect(second.x):gt(first.x)
    expect(ui.rectOf("due", "2026-11-29")):falsy()
    t:press("Escape")
    retype(t, "due", "24.12.26")
    t:press("Enter")
    expect(pickers.date):eq("2026-12-24")
    -- The picker's own over it.
    pickerProps.date = { locale = { dateFormat = "yyyy-MM-dd", firstDayOfWeek = "sunday" } }
    t:click(part("due", "open"))
    expect(ui.rectOf("due", "2026-11-29")):truthy()
    t:press("Escape")
    ui.dateLocale {}
    expect(ui.dateLocale().dateFormat):eq("MM/dd/yyyy")
end)

test("the OS's preferences are the defaults", function(t)
    open(t)
    native.injectDatePreferences({ firstDayOfWeek = "monday", dateFormat = "dd/MM/yyyy", hour24 = true })
    local l = ui.dateLocale()
    expect({ l.firstDayOfWeek, l.dateFormat, l.hour24, l.months[12] }):eq({ "monday", "dd/MM/yyyy", true, "December" })
    ui.dateLocale { hour24 = false }
    expect(ui.dateLocale().hour24):eq(false)
    expect(ui.dateLocale().firstDayOfWeek):eq("monday")
end)

test("a mistake in a locale is reported", function(t)
    open(t)
    t:expectError("months: 12 names", function() pickerProps.date = { locale = { months = { "Jan" } } }; t:frames(2) end)
    ---@diagnostic disable-next-line: assign-type-mismatch
    expect(function() ui.dateLocale { firstDayOfWeek = "someday" } end):raises("firstDayOfWeek")
end)

test("fluent: today changes at midnight while the calendar is open", function(t)
    open(t, "fluent")
    pickers.date = ""
    t:setDate("2026-12-31T23:59:58")
    t:frames(2)
    t:click(part("due", "open"))
    t:wait(4000)
    t:click(part("due", "today")) -- 2027 by now
    expect(shown(t, "due", "2027-01-15")):truthy()
end)

test("the inline calendar", function(t)
    open(t)
    pickers.inline = true
    expect("month"):visible()
    expect(shown(t, "month", "2026-12-07")):truthy()
    t:click(part("month", "2026-12-09"))
    expect(pickers.day):eq("2026-12-09")
    t:frames(3)
    t:press("RightArrow", "Enter") -- the focus is on the day clicked
    expect(pickers.day):eq("2026-12-10")
    pickers.day = "2030-05-05" -- set by the script: its month shows
    expect(shown(t, "month", "2030-05-05")):truthy()
end)

test("material: a time is entered", function(t)
    open(t)
    openTime(t)
    digits(t, "0345p") -- the minute takes over after two digits, P is PM
    t:press("Enter")
    expect(pickers.time):eq("15:45")
    openTime(t)
    t:click(part("at", "am"))
    t:click(part("at", "ok"))
    expect(pickers.time):eq("03:45")
    openTime(t)
    t:press("UpArrow", "Tab")
    t:frames(3)
    t:press("DownArrow") -- 4, 44
    t:click(part("at", "cancel"))
    expect(pickers.time):eq("03:45")
    t:frames(3) -- the field takes the focus back
    openTime(t)
    t:press("UpArrow", "Tab")
    t:frames(3)
    t:press("DownArrow", "Enter")
    expect(pickers.time):eq("04:44")
    t:frames(3)
    t:press("DownArrow") -- the focus is back in the field
    expect(shown(t, "at", "hour")):truthy()
    t:press("Escape")
    expect(shown(t, "at", "hour"), "one Escape closes it"):falsy()
end)

test("material: a time that isn't one isn't taken", function(t)
    open(t)
    pickerProps.time = { locale = { hour24 = true }, min = "08:00", max = "18:00" }
    openTime(t)
    expect(ui.rectOf("at", "am")):falsy()
    digits(t, "2561")
    t:press("Enter")
    expect(shown(t, "at", "hour"), "stays open"):truthy()
    t:frames(3)
    digits(t, "0730")
    t:press("Enter")
    expect(pickers.time, "before min"):eq("")
    t:frames(3)
    digits(t, "0830")
    t:press("Enter")
    expect(pickers.time):eq("08:30")
end)

test("material: seconds and a step", function(t)
    open(t)
    pickerProps.time = { seconds = true, minuteStep = 15 }
    pickers.time = "10:20:30"
    t:frames(2)
    openTime(t)
    t:press("Tab", "UpArrow", "Tab")
    t:type("05")
    t:click(part("at", "ok"))
    expect(pickers.time):eq("10:30:05")
    -- Over half an hour too: round the hour's ends, to its whole steps.
    for step, minute in pairs({ [45] = "45", [60] = "00", [1440] = "00" }) do
        pickerProps.time = { minuteStep = step }
        pickers.time = "10:20"
        t:frames(2)
        openTime(t)
        t:press("Tab", "UpArrow")
        t:click(part("at", "ok"))
        expect(pickers.time, "minuteStep " .. step):eq("10:" .. minute)
    end
end)

test("fluent: a time is picked in the list", function(t)
    open(t, "fluent")
    openTime(t)
    expect(shown(t, "at", "14:30"), "it starts at now"):truthy()
    t:click(part("at", "15:00"))
    expect(pickers.time):eq("15:00")
    t:frames(3)
    t:press("DownArrow", "DownArrow", "Enter")
    expect(pickers.time):eq("15:30")
    pickerProps.time = { minuteStep = 20, min = "09:10", max = "10:00", clearable = true }
    openTime(t)
    expect(shown(t, "at", "09:10")):truthy()
    expect(ui.rectOf("at", "09:50")):truthy()
    expect(ui.rectOf("at", "10:10")):falsy()
    t:click(part("at", "clear"))
    expect(pickers.time):eq("")
end)

-- The list scrolls below its Clear row, whose place is above it.
test("fluent: Clear is in view wherever the time list is scrolled to", function(t)
    open(t, "fluent")
    pickerProps.time = { clearable = true }
    pickers.time = "14:30"
    t:frames(2)
    openTime(t)
    local field, clear, row = t:rect("at"), t:rect(part("at", "clear")), t:rect(part("at", "14:30"))
    expect(clear.y):gt(field.y + field.height)
    expect(row.y, "the time in view, below it"):gt(clear.y + clear.height)
    expect(row.y + row.height):lt(ui.window.height)
    t:press("DownArrow", "Enter") -- the focus is on the time
    expect(pickers.time):eq("15:00")
    expect(shown(t, "at", "clear"), "closed"):falsy()
    -- A finger scrolls the times; Clear stays.
    openTime(t)
    local from = t:rect(part("at", "15:00"))
    local x, y, scale = from.x + 20, from.y + 10, ui.contentScale()
    native.injectTouch(1, "down", x * scale, y * scale)
    for i = 1, 6 do
        t:frames(2)
        native.injectTouch(1, "move", x * scale, (y - 10 * i) * scale)
    end
    t:frames(2)
    expect(t:rect(part("at", "15:00")).y):lt(from.y - 20)
    expect(t:rect(part("at", "clear")).y):near(clear.y, 0.5)
    native.injectTouch(1, "up", x * scale, (y - 60) * scale)
    t:frames(2)
    expect(pickers.time, "a drag picks nothing"):eq("15:00")
    t:click(part("at", "clear"))
    expect(pickers.time):eq("")
    expect(shown(t, "at", "clear"), "closed"):falsy()
    -- With the keyboard: up from the first time.
    pickerProps.time = { clearable = true, min = "09:00", max = "10:00" }
    pickers.time = "09:30"
    t:frames(4)
    openTime(t)
    t:press("UpArrow", "UpArrow", "Enter")
    expect(pickers.time):eq("")
end)

-- Without the seconds a `min` that has them starts at the next whole minute, the first one the field can write.
test("limits with seconds in a field without them", function(t)
    open(t, "fluent")
    pickerProps.time = { min = "09:15:30", max = "09:20:30", minuteStep = 1 }
    openTime(t)
    expect(ui.rectOf("at", "09:15"), "before min"):falsy()
    expect(shown(t, "at", "09:20")):truthy()
    t:click(part("at", "09:16"))
    expect(pickers.time):eq("09:16")
    for text, time in pairs({ ["9:20"] = "09:20", ["9:16"] = "09:16" }) do
        retype(t, "at", text)
        t:press("Enter")
        expect(pickers.time, text):eq(time)
    end
    local before = pickers.time
    for _, text in ipairs({ "9:15", "9:21" }) do
        retype(t, "at", text)
        t:press("Enter")
        expect(pickers.rejected):eq(text)
    end
    expect(pickers.time):eq(before)
    -- No whole minute is left of the day: none can be picked.
    pickerProps.time = { min = "23:59:30" }
    t:press("Escape")
    retype(t, "at", "23:59")
    t:press("Enter")
    expect(pickers.rejected):eq("23:59")
    -- With the seconds the limits are as given.
    pickerProps.time = { min = "09:15:30", seconds = true }
    t:press("Escape")
    openTime(t)
    t:click(part("at", "09:15"))
    expect(pickers.time):eq("09:15:30")
end)

-- A time inside `min`'s own minute is after it, though no whole minute there is: the popup takes it as it is.
test("material: a time in the first minute of a min with seconds", function(t)
    open(t)
    pickerProps.time = { locale = { hour24 = true }, min = "09:15:30" }
    pickers.time = "09:15:45"
    t:frames(2)
    openTime(t)
    t:click(part("at", "ok"))
    expect(shown(t, "at", "hour"), "OK takes it"):falsy()
    expect(pickers.time, "with its seconds"):eq("09:15:45")
    openTime(t)
    digits(t, "0914")
    t:click(part("at", "ok"))
    expect(shown(t, "at", "hour"), "another time before min"):truthy()
    t:press("Escape")
    -- A time before `min` isn't taken, the field's own neither.
    pickers.time = "09:15:15"
    t:frames(2)
    openTime(t)
    t:click(part("at", "ok"))
    expect(shown(t, "at", "hour"), "the same minute, before min"):truthy()
    t:press("Escape")
    expect(pickers.time):eq("09:15:15")
end)

test("a time is typed", function(t)
    open(t)
    for text, time in pairs({ ["14:30"] = "14:30", ["2:30 pm"] = "14:30", ["930"] = "09:30", ["12 am"] = "00:00" }) do
        retype(t, "at", text)
        t:press("Enter")
        expect(pickers.time, text):eq(time)
    end
    retype(t, "at", "25:00")
    t:press("Enter")
    expect(pickers.rejected):eq("25:00")
end)

-- The rejected text goes when the popup's choice is the value the field has already, which changes nothing.
for _, design in ipairs({ "material", "fluent" }) do
    test(design .. ": the value chosen again replaces a rejected text", function(t)
        open(t, design)
        local function text(id)
            t:click(id)
            t:frames(3) -- Fluent's label, clicked, hands the focus on
            t:press("Ctrl+A", "Ctrl+C", "Escape")
            return clipboardText()
        end
        local function choose(id, name)
            t:click(part(id, "open"))
            t:frames(4)
            t:click(part(id, name))
            if design == "material" and name ~= "clear" then t:click(part(id, "ok")) end
            t:frames(4)
        end
        retype(t, "due", "nonsense")
        t:press("Enter")
        expect(pickers.rejected):eq("nonsense")
        choose("due", "2026-12-18")
        expect(text("due")):eq("12/18/2026")

        pickers.time = "14:30"
        pickerProps.time = { clearable = true, min = "14:00", max = "15:00" } -- a short list: Clear is in view
        t:frames(2)
        retype(t, "at", "25:00")
        t:press("Enter")
        choose("at", design == "material" and "pm" or "14:30")
        expect(text("at")):eq("2:30 PM")

        pickers.time = "" -- Clear in an empty field
        t:frames(2)
        retype(t, "at", "25:00")
        t:press("Enter")
        choose("at", "clear")
        expect(text("at")):eq("")
        expect(pickers.changes):eq(0)
    end)
end

test("two pickers make a range", function(t)
    open(t)
    pickerProps.date = { min = "2026-12-10" }
    pickers.date = "2026-12-05" -- before min: shown as it is
    t:frames(2)
    expect(t:prop("due", "date")):eq("2026-12-05")
    t:click(part("due", "open"))
    t:press("RightArrow", "Enter") -- the first day that can be picked
    expect(pickers.date):eq("2026-12-10")
end)
