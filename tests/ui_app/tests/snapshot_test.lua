-- t:snapshot: screenshots drawn on the CPU and compared with the golden images in __snapshots__/snapshot_test/ (made
-- with --update-snapshots). A small window keeps the PNGs small.
test("the whole window", function(t)
    t:resize(400, 300)
    t:snapshot("window")
end)

test("one element, after a click", function(t)
    t:resize(400, 300)
    t:click("increment")
    t:snapshot("label", { target = "label" })
    t:fill("name", "Ann")
    t:snapshot("field", { target = "name", tolerance = 0, maxDiffRatio = 0 })
end)
