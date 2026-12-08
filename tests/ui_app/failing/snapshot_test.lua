-- Screenshots that don't match: a golden image of another text, and one that doesn't exist.
test("differs from its golden image", function(t)
    t:resize(400, 300)
    t:click("increment") -- the golden image (__snapshots__/snapshot_test/) shows "Count: 0"
    t:snapshot("label", { target = "label" })
end)

test("has no golden image", function(t)
    t:snapshot("missing")
end)

-- Two tests whose golden images are the same file, as their names differ only in what a file name can't hold, or in
-- case. Registered only with IMLUI_UI_SAME_GOLDEN set (failing_run.cmake), so the other runs' counts stay.
if os.getenv("IMLUI_UI_SAME_GOLDEN") then
    test("same golden: a b", function(t) t:snapshot("label", { target = "label" }) end)
    test("same golden: A/b", function(t)
        t:snapshot("other", { target = "label" }) -- a file of its own
        t:snapshot("label", { target = "label" })
    end)
end
