-- The controls of the table, calendar and colorpicker features in the terminal, on one page: the dump program and the
-- skin's tests show it (tests/terminal/skin_test.cpp).

local s = state { row = 2, sort = 1, down = false, day = "2026-12-13", time = "09:30", color = "#7AA2F7" }

local rows = {}
for i, name in ipairs { "Ada", "Brian", "Grace", "Dennis", "Barbara", "Ken", "Margaret", "Linus" } do
    rows[i] = { name, ({ "Admin", "User" })[i % 2 + 1], 17 * i }
end

return ApplicationWindow {
    title = "Data", padding = 16, scrollable = false,
    Row {
        align = "start", spacing = 24,
        Column {
            width = "fill", spacing = 0,
            Table {
                id = "people", width = "fill", height = 112, sortable = true, rows = rows,
                columns = { "Name", "Role", { title = "Commits", align = "end", width = 96 } },
                currentRow = bind(s, "row"), sortColumn = bind(s, "sort"), sortDescending = bind(s, "down"),
            },
            TreeNode { "src", expanded = true, Text { "main.lua" }, TreeNode { "views", Text { "form.lua" } } },
            DatePicker { label = "Date", date = bind(s, "day"), clearable = true, width = 224 },
            TimePicker { label = "Time", time = bind(s, "time"), width = 224 },
            ColorPicker { label = "Accent", color = bind(s, "color"), width = 224 },
        },
        Calendar { date = bind(s, "day"), width = 232 },
    },
}
