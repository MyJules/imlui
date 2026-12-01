-- A test file in a folder: its id is nested/layout_test.lua::<name>.
test("every control is laid out", function(t)
    t:frames(2)
    for _, id in ipairs { "label", "increment", "name", "explode" } do
        expect(ui.rectOf(id) ~= nil):eq(true)
    end
    expect(ui.rectOf("increment").y > ui.rectOf("label").y):eq(true)
end)
