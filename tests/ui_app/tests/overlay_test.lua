-- The overlays: drawn above the app in windows of their own, not laid out, yet on screen while they show, so queries
-- find them without `hidden = true` and the actions click them through hit testing (main.lua's Dialog and drawer, the
-- app-wide snackbar).
test("a snackbar is found while it shows", function(t)
    expect(t:count({ type = "Snackbar" })):eq(0)
    ui.snackbar("Saved")
    expect({ type = "Snackbar", text = "Saved" }):visible()
    expect(t:count({ type = "Snackbar" })):eq(1)
    t:wait(5000) -- its 4 s, then the fade
    expect({ type = "Snackbar" }):hidden()
end)

test("a snackbar's action is clicked", function(t)
    local undone = 0
    ui.snackbar("Row deleted", { action = "Undo", onAction = function() undone = undone + 1 end })
    expect({ type = "Snackbar", part = "action" }):visible()
    local bar, action = t:rect({ type = "Snackbar" }), t:rect({ type = "Snackbar", part = "action" })
    expect(action.x):ge(bar.x)
    expect(action.x + action.width):le(bar.x + bar.width)
    t:click({ type = "Snackbar", part = "action" })
    expect(undone):eq(1)
    expect({ type = "Snackbar" }):hidden() -- the action fades it out
end)

test("a snackbar's close icon is clicked", function(t)
    ui.snackbar("Synced", { closable = true })
    expect({ type = "Snackbar", part = "action" }):hidden(0) -- none: no action
    t:click({ type = "Snackbar", part = "close" })
    expect({ type = "Snackbar" }):hidden()
end)

test("a dialog's button is clicked", function(t)
    expect({ type = "Dialog" }):hidden()
    overlays.dialog = true
    expect({ type = "Dialog" }):visible()
    expect(t:find({ type = "Dialog" })):eq(confirm)
    expect({ text = "Every row goes.", within = "confirm" }):visible()
    t:click({ type = "Button", text = "Delete", within = { type = "Dialog" } })
    expect(overlays.answer):eq("delete")
    expect("confirm"):hidden()
end)

test("a drawer's item is clicked", function(t)
    overlays.drawer = true
    expect("drawer"):visible()
    t:wait(500) -- its slide in: a click lands where the item is when it is pressed
    t:click({ text = "Settings", within = "drawer" })
    expect(overlays.went):eq("settings")
end)

-- The frame its button asked for is rendered before the wait idles (the runner's "idle" step), so the sheet slides out
-- during the wait: it started in the long frame after it and slid out over 30 more, its scrim taking the next click.
test("a click after a bottom sheet closed by its own button lands", function(t)
    overlays.sheet = true
    expect("sheet"):visible()
    t:wait(400)
    t:click("sheetDone")
    expect(overlays.sheet):eq(false)
    t:wait(400)
    expect("sheet"):hidden()
    local before = counter.count
    t:click("increment")
    expect(counter.count):eq(before + 1)
end)
