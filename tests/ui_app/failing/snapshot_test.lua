-- Screenshots that don't match: a golden image of another text, and one that doesn't exist.
test("differs from its golden image", function(t)
    t:resize(400, 300)
    t:click("increment") -- the golden image (__snapshots__/snapshot_test/) shows "Count: 0"
    t:snapshot("label", { target = "label" })
end)

test("has no golden image", function(t)
    t:snapshot("missing")
end)
