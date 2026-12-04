-- Back (the key AppBack: Android's Back button or gesture) through the runner: with nothing open it reaches the app's
-- onBack handlers, the newest first; a text field being typed in stops first. The rest (dialogs, drawers, menus, the
-- platform's default) is tests/back_test.cpp's.
test("Back reaches the app's handler", function(t)
    local seen = {}
    onBack(function() seen[#seen + 1] = "first"; return true end)
    onBack(function() seen[#seen + 1] = "second" end) -- passes it on
    t:press("AppBack")
    expect(table.concat(seen, ",")):eq("second,first")
end)

test("Back stops typing before it reaches the app", function(t)
    local backs = 0
    onBack(function() backs = backs + 1; return true end)
    t:type("name", "Ann")
    t:press("AppBack")
    expect(backs):eq(0)
    expect(counter.name):eq("Ann")
    t:press("AppBack")
    expect(backs):eq(1)
end)
