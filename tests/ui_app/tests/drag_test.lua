-- Drag and drop in a test: t:drag between the app's elements (mouse and finger, Escape, a refused drop) and t:drop from
-- another program, headless and in watch mode.
local function open(t)
    overlays.board = true
    t:wait(500)
    expect("task"):visible()
end

test("an element is dragged to another", function(t)
    open(t)
    t:drag("task", "done", { during = function()
        expect(ids.task.dragging):eq(true)
        expect(ids.done.dropHovered):eq(true)
    end })
    expect(board.dropped):eq("value Write tests")
    expect(ids.task.dragging):eq(false)
    expect(ids.done.dropHovered):eq(false)
end)

test("a finger holds it first", function(t)
    open(t)
    t:drag("task", "done", { touch = true })
    expect(board.dropped):eq("value Write tests")
end)

test("Escape cancels the drag and leaves the dialog open", function(t)
    open(t)
    t:drag("task", "done", { during = function() t:press("Escape") end })
    expect(board.dropped):eq("")
    expect(overlays.board):eq(true)
end)

test("a refused drop", function(t)
    open(t)
    board.full = true
    t:drag("task", "done", { during = function() expect(ids.done.dropHovered):eq(false) end })
    expect(board.dropped):eq("")
end)

test("files and text from another program", function(t)
    open(t)
    t:drop("done", { files = { "C:/a.txt", "C:/b.txt" } }, { during = function()
        expect(ids.done.dropHovered):eq(true)
    end })
    expect(board.dropped):eq("files C:/a.txt, C:/b.txt")
    t:drop("done", { text = "hello" })
    expect(board.dropped):eq("text hello")
    board.dropped = ""
    t:drop("done", nil, { during = function() expect(ids.done.dropHovered):eq(true) end })
    expect(board.dropped):eq("")
    expect(ids.done.dropHovered):eq(false)
end)
