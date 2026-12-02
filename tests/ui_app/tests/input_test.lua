-- Typing, keys and matchers through the runner (the uitest library's own tests: tests/uitest_lua_test.cpp).
test("typing fills the bound state", function(t)
    t:type("name", "Ann")
    t:waitUntil(function() return counter.name == "Ann" end)
    expect(counter.name):eq("Ann")
end)

-- A `bind(counter, "name")` text reads through the binding, as the renderer reads it: t:prop, t:text and a `text`
-- query see the bound value, not the binding table.
test("a bound text reads its value", function(t)
    t:type("name", "Ann")
    t:waitUntil(function() return counter.name == "Ann" end)
    expect(t:prop("name", "text")):eq("Ann")
    expect(t:text("name")):eq("Ann")
    expect(t:find({ type = "TextField", text = "Ann" })):eq(t:find("name"))
end)

test("fill replaces the text", function(t)
    t:type("name", "first")
    t:fill("name", "second")
    t:waitUntil(function() return counter.name == "second" end)
    expect(counter.name):matches("^sec")
end)

test("the label follows the count", function(t)
    t:click("increment")
    t:click("increment")
    t:frames(1)
    expect(t:text("label")):eq("Count: 2")
    expect("label"):visible()
    expect("no_such_element"):hidden()
end)

test("an error the app reports can be expected", function(t)
    local errors = t:expectError("the Fail button failed", function()
        t:click("explode")
    end)
    expect(#errors):eq(1)
    expect(errors[1]):contains("the Fail button failed")
    t:click("increment") -- the app goes on
    expect(counter.count):eq(1)
end)

test("an error the test's own call raises can be expected", function(t)
    expect(function() error("bad input") end):raises("bad input")
    expect(function() error({ code = 1 }) end):raises() -- any error, a table too
end)
