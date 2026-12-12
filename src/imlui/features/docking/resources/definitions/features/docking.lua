---@meta imlui_feature_docking
-- The docking feature's editor definitions (imlui_add_app's FEATURES docking): written next to imlui.lua as
-- feature_docking.lua by the Lua definitions step when the program links the feature. Shipped with the feature's files
-- as imlui:/definitions/features/docking.lua. The DockSpace element's own fields and props are in types.lua, generated
-- from the program's registered types (DockSpace among them when the feature is linked); this is the form of its
-- `layout`, of `saveLayout()` and of `loadLayout(layout)`.

---An area of a DockSpace's layout: its name (what `Window { dock }` names), the Windows docked there as tabs (by
---`layoutName`, else `title`) in order, and the selected one.
---@class DockLayoutArea
---@field area? string The area's name.
---@field windows? string[] The Windows docked there as tabs, in order.
---@field selected? string The tab shown.

---A split of an area in two along a side: `first` (the side's part, `ratio` of it) and `second`.
---@class DockLayoutSplit
---@field split "left"|"right"|"up"|"down" The side the first part lies on.
---@field ratio? number The first part's share, 0..1 (0.5).
---@field [1] DockLayout The first part.
---@field [2] DockLayout? The second part.

---A DockSpace's arrangement: an area's name, an area, or a split; the root may also leave Windows `floating`.
---@alias DockLayout string|DockLayoutArea|DockLayoutSplit
