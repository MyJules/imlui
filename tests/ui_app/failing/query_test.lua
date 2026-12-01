-- Queries that fail: more than one element matches, and none does (after the wait).
test("ambiguous query", function(t)
    t:click({ type = "Button" })
end)

test("no element matches", function(t)
    t:click({ type = "Button", text = "Nope" })
end)
