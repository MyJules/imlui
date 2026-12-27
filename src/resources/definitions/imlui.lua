---@meta imlui
-- LuaLS (lua-language-server) definitions of the imlui DSL: what src/resources/imlui.lua (the prelude) gives a UI
-- script, as free names and as `ui.*`. Not loaded at run time: an app writes it, with types.lua (the element types and
-- singletons it registered from C++), into a folder by running with `--lua-defs <dir>`, and points the editor's
-- `workspace.library` at that folder (docs/extending.md, "Editor support: Lua definitions").
-- Hand-written: keep it in step with the prelude (lua_definitions_test.cpp checks that every `ui` member is here, or,
-- for `connect` and the element constructors, which depend on the registered types, in the generated types.lua).

---`ui`, imlui's namespace: everything below, plus the element constructors (types.lua). Its members are also free
---names, the same values, unless the app has a name of its own that hides one (a C++ singleton): `ui.x` is always
---imlui's.
---@class ui
ui = {}

-------------------------------------------------------------------------------
-- Values
-------------------------------------------------------------------------------

---A color spec: a scheme role (`"primary"`, `"error"`, `"success"`, `"warning"`), `"role/alpha"` (`"primary/0.5"`),
---hex (`"#6750A4"`, `"#6750A480"`) or `{ r, g, b, a }` with components 0..1.
---@alias Color string|number[]

---A `width` or `height`: dp, or all the space that is left.
---@alias Size number|"fill"

---A two-way binding made by `bind(t, key)` or `bind(getter, setter)`: a widget's edits write through it.
---@class Binding

-- `SizeClass` (sizeClass()'s result, NavigationSuite's drawerFrom) is declared in types.lua, with the other C++ enums.

---The OS a build runs on (`ui.platform`).
---@alias Platform "windows"|"macos"|"linux"|"android"|"ios"|"web"|"unknown"

---A platform name, or a group of them, as `isPlatform` and `byPlatform` take.
---@alias PlatformName "windows"|"macos"|"linux"|"android"|"ios"|"web"|"desktop"|"mobile"

---A runtime permission's short name, or a full `"android.permission.X"` name.
---@alias PermissionName "camera"|"microphone"|"location"|"notifications"|"photos"|"contacts"|"bluetooth"|"internet"|string

---Where a runtime permission is: `granted`; `prompt` (requestPermission() asks); `denied` (refused, may ask again);
---`blocked` (only the system settings grant it); `limited` (approximate location, or only the photos the user picked).
---@alias PermissionStatus "granted"|"prompt"|"denied"|"blocked"|"limited"

---A color scheme: `{ role = "#RRGGBB" }`.
---@alias Scheme table<string, string>

-- `TextStyle` (ui.textSize's style) is declared in types.lua, with the other C++ enums.

-------------------------------------------------------------------------------
-- Elements
-------------------------------------------------------------------------------

---An element table: what a constructor returns. Its fields are its props (the C++ ones in types.lua), its `on*`
---handlers and its methods (`element:method()`).
---Element tables reached by id (`ids.name`, a component's `ids`): any element type, so any field.
---@alias Ids table<string, any>

---What a target's `onDropped` and `onDragOver` get: an element of the app (`value`, `source`) or something from another
---program (`external`; `files` or `text` once it is dropped).
---@class Drop
---@field x number dp from the target's left edge
---@field y number dp from the target's top edge
---@field value any The dragged element's `dragValue`.
---@field source? Element The dragged element.
---@field external? boolean True: from another program.
---@field files? string[] The dropped files' paths.
---@field text? string The dropped text.

---Any element. `Self` is the element's own class (`Text: Element<Text>`, in types.lua), so the `self` of a common
---handler (`onHoveredChanged`) is typed like the element.
---@class Element<Self>
---@field id? string
---@field keepUiState? boolean With an `id`: keeps its scroll position, open state or tab over a hot reload.
---@field parent? Element The element that lays this one out (read-only; nil for the root).
---@field visible? boolean
---@field enabled? boolean
---@field tooltip? string
---@field tooltipAppearance? "normal"|"inverted" The tooltip's look: `"inverted"` is dark in both themes under design "fluent" (Material's tooltip is already inverse).
---@field contextMenu? Element A `Menu` opened at the pointer by a right click, a long press, or the Menu key or Shift+F10 on the focused element (visual elements only).
---@field hovered? boolean True while the mouse is over the element (opt-in: give it `hovered = false` or `onHoveredChanged`; visual elements only).
---@field onHoveredChanged? fun(self: Self, hovered: boolean) Called when `hovered` changes (visual elements only).
---@field focus fun(self: Self) Gives the keyboard focus to the element, or to the first control inside it, on the next frame it shows.
---@field pressed? boolean True while the primary pointer button, pressed on the element, is held (opt-in: give it `pressed = false` or `onPressedChanged`; visual elements only).
---@field onPressedChanged? fun(self: Self, pressed: boolean) Called when `pressed` changes (visual elements only).
---@field focused? boolean True while the keyboard focus is on the element's control or inside it (opt-in: give it `focused = false` or `onFocusedChanged`).
---@field onFocusedChanged? fun(self: Self, focused: boolean) Called when `focused` changes.
---@field windowDrag? boolean Its rect drags the window (where nothing inside takes the pointer), for an app that draws its own title bar (visual elements only).
---@field dragValue? any What the element is dragged as inside the app: what the target's `onDropped` gets as `drop.value` (visual elements only; nil or false: not draggable).
---@field dragPreview? Element What shows beside the pointer while it is dragged (a label or its outline without one).
---@field dragging? boolean True while the element is dragged (opt-in: give it `dragging = false` or `onDraggingChanged`; with `dragValue`).
---@field onDraggingChanged? fun(self: Self, dragging: boolean) Called when `dragging` changes: also when the drag ended without a drop.
---@field onDropped? fun(self: Self, drop: Drop) Called when something is dropped on the element: files or text from another program, or an element's `dragValue` (visual elements only).
---@field onDragOver? fun(self: Self, drop: Drop): boolean? Whether the element takes what is dragged over it: `false` refuses it.
---@field dropHovered? boolean True while something the element takes is dragged over it (opt-in: give it `dropHovered = false` or `onDropHoveredChanged`; with `onDropped`).
---@field onDropHoveredChanged? fun(self: Self, hovered: boolean) Called when `dropHovered` changes.
---@field opacity? number 0 to 1: fades what the element draws (its layout stays; 0 still renders).
---@field offsetX? number dp: moves what the element draws right (its layout and hit area stay).
---@field offsetY? number dp: moves what the element draws down (its layout and hit area stay).
---@field scale? number Scales what the element draws about its center (its layout and hit area stay).
---@field scaleX? number Multiplies `scale` horizontally.
---@field scaleY? number Multiplies `scale` vertically.
---@field width? Size dp, or "fill": all the space that is left. Unset: automatic.
---@field height? Size dp, or "fill": all the space that is left. Unset: automatic.
---@field transition? Transitions Animates the props it names to whatever they resolve to.
---@field enter? VisualValues The visual props' values it starts from when it appears.
---@field exit? VisualValues The visual props' values it moves to before it goes.
---@field enterOnStart? boolean `false`: no enter on the tree's first frame (the app's start, a hot reload).
---@field anchor? Anchor Inside a `Box`: where the element sits in it.
---@field margin? number Inside a `Box`: dp from its anchored edges, every side.
---@field marginLeft? number
---@field marginTop? number
---@field marginRight? number
---@field marginBottom? number

---An animation's curve: the progress drawn over its duration (`"standard"`: quick to start, slow to settle).
---@alias Easing "linear"|"inQuad"|"outQuad"|"inOutQuad"|"inCubic"|"outCubic"|"inOutCubic"|"outBack"|"standard"

---How a prop moves to a new value: a duration in ms (with the `"standard"` easing), a table, or `false` (no transition,
---to leave a prop out of `default`).
---@alias TransitionSpec number|false|TransitionOptions

---A tween (`duration`, `easing`) or, with `spring = true` or a `stiffness` or `damping`, a spring (`spring = false`
---makes it a tween whatever else it gives).
---@class TransitionOptions
---@field duration? number A tween's length in ms (200; at most 60000). A spring has none.
---@field easing? Easing A tween's curve (`"standard"`).
---@field spring? boolean Moves as a spring that keeps its velocity instead of a tween.
---@field stiffness? number The spring's stiffness (170).
---@field damping? number The spring's damping ratio (1: no overshoot; below 1 it overshoots).

---The common `transition` prop: a spec per animatable prop (the visual props, `width` and `height` between fixed
---sizes, a type's number and color props), and `default` for every one it doesn't name.
---@class Transitions
---@field default? TransitionSpec
---@field [string] TransitionSpec

---The visual props' values of an `enter` or `exit` (only these props enter and exit).
---@class VisualValues
---@field opacity? number
---@field offsetX? number dp
---@field offsetY? number dp
---@field scale? number
---@field scaleX? number
---@field scaleY? number

---Where an element sits in a `Box`: a corner, the middle of an edge, or the center.
---@alias Anchor "topLeft"|"top"|"topRight"|"left"|"center"|"right"|"bottomLeft"|"bottom"|"bottomRight"

---What every constructor takes: the common props and the children (positional values). `Self` is the element's class
---(`TextProps: ElementProps<Text>`): the `self` of a binding or handler given to a common prop.
---@class ElementProps<Self>
---@field [integer] Element|string|number|false|nil A child, or the type's positional prop.
---@field id? string Makes the element reachable by name (`nameField.text`, `ids.nameField` in a component).
---@field keepUiState? boolean With an `id`: the element keeps its UI state over a hot reload (a `ScrollView`'s or `ListView`'s scroll position, a `TreeNode`'s open state, a `TabBar`'s tab), matched by its id and its component or delegate scope. On by default for those four types; `false` opts out. Read when it is built.
---@field visible? boolean|(fun(self: Self): boolean?)|Binding
---@field enabled? boolean|(fun(self: Self): boolean?)|Binding
---@field tooltip? string|(fun(self: Self): string?)|Binding
---@field tooltipAppearance? "normal"|"inverted"|(fun(self: Self): string?)|Binding `"normal"` (default) or `"inverted"`: Fluent 2's inverted tooltip, dark in both themes (Material's plain tooltip is already the inverse surface and draws both alike).
---@field contextMenu? Element *Raw.* A `Menu { ... }` opened at the pointer by a right click, a long press of a finger, or the Menu key or Shift+F10 while the focus is on the element (visual elements only; the innermost wins).
---@field hovered? boolean|(fun(self: Self): boolean?)|Binding Opt-in hover tracking on a visual element: imlui keeps it true while the mouse is over it.
---@field onHoveredChanged? fun(self: Self, hovered: boolean) Called when `hovered` changes; turns hover tracking on (visual elements only).
---@field pressed? boolean|(fun(self: Self): boolean?)|Binding Opt-in press tracking on a visual element: imlui keeps it true while the primary pointer button, pressed on it, is held (only the innermost element that takes the press).
---@field onPressedChanged? fun(self: Self, pressed: boolean) Called when `pressed` changes; turns press tracking on (visual elements only).
---@field focused? boolean|(fun(self: Self): boolean?)|Binding Opt-in focus tracking: imlui keeps it true while the keyboard focus is on the element's control or on a control inside it (a field being typed in, a control whose focus ring shows).
---@field onFocusedChanged? fun(self: Self, focused: boolean) Called when `focused` changes; turns focus tracking on.
---@field onClicked? fun(self: Self, x: number, y: number) A click (press and release) on a visual element whose type has no `onClicked` of its own, at (x, y) dp from its top-left corner; Space or Enter on it when focused (at its center).
---@field windowDrag? boolean|(fun(self: Self): boolean?)|Binding `true`: the visual element's rect is a drag area of a window without the system title bar (`ApplicationWindow { titleBar = false }`): a press there where nothing inside takes it moves the window, a double click maximizes it.
---@field dragValue? any Makes a visual element draggable inside the app: any value, or a binding or `bind()` read when the drag starts (nil or false: not then). The target's `onDropped` gets it as `drop.value`.
---@field dragPreview? Element|(fun(self: Self): Element?) What shows beside the pointer while it is dragged: an element of its own, or a function that makes one as the drag starts. Without one: a label with the element's `text` or the dragged string, else its outline.
---@field dragging? boolean|(fun(self: Self): boolean?)|Binding Opt-in, with `dragValue`: imlui keeps it true while the element is dragged.
---@field onDraggingChanged? fun(self: Self, dragging: boolean) Called when `dragging` changes: after the target's `onDropped`, or when the drag was cancelled.
---@field onDropped? fun(self: Self, drop: Drop) Makes a visual element a target of drops: files or text from another program, or an element's `dragValue`. The innermost target under the pointer that accepts gets it.
---@field onDragOver? fun(self: Self, drop: Drop): boolean? With `onDropped`: called on each frame something is over the element, and before the drop; `false` refuses it (the target around it is asked then). Another program tells what it drags only when it is dropped.
---@field dropHovered? boolean|(fun(self: Self): boolean?)|Binding Opt-in, with `onDropped`: imlui keeps it true while something the element takes is dragged over it.
---@field onDropHoveredChanged? fun(self: Self, hovered: boolean) Called when `dropHovered` changes.
---@field opacity? number|(fun(self: Self): number?)|Binding 0 to 1 (default 1): fades what a visual element draws; its layout stays, and at 0 it still lays out and renders.
---@field offsetX? number|(fun(self: Self): number?)|Binding dp: moves what a visual element draws right; its layout slot and hit area stay.
---@field offsetY? number|(fun(self: Self): number?)|Binding dp: moves what a visual element draws down; its layout slot and hit area stay.
---@field scale? number|(fun(self: Self): number?)|Binding Scales what a visual element draws about its center (default 1); its layout slot and hit area stay.
---@field scaleX? number|(fun(self: Self): number?)|Binding Multiplies `scale` horizontally.
---@field scaleY? number|(fun(self: Self): number?)|Binding Multiplies `scale` vertically.
---@field width? Size|(fun(self: Self): Size?)|Binding dp, or "fill": all the space that is left.
---@field height? Size|(fun(self: Self): Size?)|Binding dp, or "fill": all the space that is left.
---@field transition? Transitions|(fun(self: Self): Transitions?)|Binding Animates the props it names (the visual props, `width` / `height` between fixed sizes, the type's number and color props) to whatever they resolve to: `{ opacity = 150, width = { duration = 200, easing = "outCubic" }, offsetY = { spring = true } }`.
---@field enter? VisualValues|(fun(self: Self): VisualValues?)|Binding Where its visual props start when it appears (`visible` turns true, its first frame, added by an `If`, `Loader` or `Repeater`), moving from there by its `transition` (or a 200 ms tween): `{ opacity = 0, offsetY = 12 }`. On an `If`, `Loader` or `Repeater`: its content's.
---@field exit? VisualValues|(fun(self: Self): VisualValues?)|Binding Where its visual props move before it goes (`visible` turns false, taken out by an `If`, `Loader` or `Repeater`): it keeps its slot, takes no input, and is removed once they settle (2 s at most). On an `If`, `Loader` or `Repeater`: its content's.
---@field enterOnStart? boolean `false`: its `enter` doesn't play on the tree's first frame (the app's start, a hot reload); it does on any later appearance.
---@field anchor? Anchor|(fun(self: Self): Anchor?)|Binding Inside a `Box`: where the element sits in it (`"topLeft"` by default).
---@field margin? number|(fun(self: Self): number?)|Binding Inside a `Box`: dp from its anchored edges, every side.
---@field marginLeft? number|(fun(self: Self): number?)|Binding Inside a `Box`; overrides `margin` on that side.
---@field marginTop? number|(fun(self: Self): number?)|Binding Inside a `Box`; overrides `margin` on that side.
---@field marginRight? number|(fun(self: Self): number?)|Binding Inside a `Box`; overrides `margin` on that side.
---@field marginBottom? number|(fun(self: Self): number?)|Binding Inside a `Box`; overrides `margin` on that side.

---Returns a constructor for element type `name`. Calling it with a table turns that table into the element.
---@param name string
---@return fun(props?: table|string|number): Element
function element(name) end

---The registered element type names, sorted.
---@return string[]
function types() end

---Registers `props.id` in the current id scope (constructors do this).
---@param props table
function registerId(props) end

---Whether an app-level id can be referenced by name (not a `ui` member or a Lua global); reports it otherwise.
---@param id any
---@return boolean
function checkId(id) end

---App-level element ids (weak): `ids.nameField`, also as the free name `nameField`.
---@type Ids
ids = {}

---The environment UI scripts run in.
---@type table
env = {}

---Rows that live in C++ (`imlui::ListModel`, `imlui::VectorModel<T>`): `model[i]` is row `i` (1-based; nil out of
---range), `#model` the row count, `ipairs(model)` walks the rows. A row is converted when it is first read, and an
---unchanged row reads as the same table while something holds it. Give it to a `Repeater` or `ListView` as its
---`model`. A model that was destroyed reads as empty. `model:set(i, v)` writes a row when the C++ side allows it, and
---`connect(model, "onRowsInserted", fn)` listens to its changes (`ListModelSignal`).
---@class ListModel<T>: { [integer]: T }
---@operator len: integer
local ListModel = {}

---The number of rows (`#model`).
---@return integer
function ListModel:count() end

---Row `i`'s key (an integer or a string); nil when the model has no keys.
---@param i integer
---@return integer|string|nil
function ListModel:key(i) end

---Whether the model identifies its rows by key: delegates are then kept by key without a `key` function.
---@return boolean
function ListModel:hasKeys() end

---A number that changes with every change of the model; -1 once the model was destroyed.
---@return integer
function ListModel:revision() end

---Replaces row `i` (1-based) with `v`, converted to the row type, when the C++ side made the model writable
---(`VectorModel::setScriptWritable`); raises otherwise, out of range or for a value that doesn't convert. Notifies like
---a C++ edit (`onRowsChanged`).
---@param i integer
---@param v any A row: a value of the model's row type (a table for a struct).
function ListModel:set(i, v) end

---The signals of a list model, for `connect(model, signal, fn)`: `onRowsInserted(first, count)`,
---`onRowsRemoved(first, count)`, `onRowsChanged(first, count)`, `onRowsMoved(first, count, destination)` (1-based),
---`onRowsRemapped()` (a sort, a replace) and `onReset()`. Called right after the change.
---@alias ListModelSignal "onRowsInserted"|"onRowsRemoved"|"onRowsChanged"|"onRowsMoved"|"onRowsRemapped"|"onReset"

-- The Lua-side containers' own props (their constructors and classes are in types.lua).

---@alias ModelValue any[]|ListModel<any>|integer

---A `Repeater` / `ListView` delegate whose `item` is a `T`. LuaLS doesn't infer a callback's parameter from a generic
---field, so type the delegate where it is written, with the model's row type (`ListModel<LogLine>` -> `LogLine`):
---
---```lua
---ListView { model = backend.logs,
---    ---@type Delegate<LogLine>
---    delegate = function(line) return Text { line.text } end }
---```
---@alias Delegate<T> fun(item: T, index: integer, ids: Ids): Element?

---A `key` function for items of type `T` (see `Delegate`).
---@alias KeyFunction<T> fun(item: T, index: integer): any

---Where the item of the delegate whose id scope is `ids` (the delegate's third argument) is in the model now, 1-based:
---a delegate kept by `key` follows its item when rows are inserted or removed before it, while the `index` it was
---built with stays. nil for a table that isn't a delegate's ids.
---@param ids Ids
---@return integer?
function delegateIndex(ids) end

---@class RepeaterProps
---@field model ModelValue|(fun(self: Repeater): ModelValue)|Binding The items: a list, a C++ list model, or a number n for 1..n.
---@field delegate Delegate<any> Builds one item's element (`---@type Delegate<Row>` above it types `item`).
---@field key? KeyFunction<any> Keeps delegates by key instead of by index (a list model's own keys without it).

---@class ListViewProps
---@field model? ModelValue|(fun(self: ListView): ModelValue)|Binding The items: a list, a C++ list model, or a number n for 1..n.
---@field delegate? Delegate<any> Builds one item's element (`---@type Delegate<Row>` above it types `item`).
---@field key? KeyFunction<any> Keeps delegates by key instead of by index (a list model's own keys without it).

---@class IfProps
---@field condition any|(fun(self: If): any)|Binding Shows the children while truthy.
---@field otherwise? Element Shown while `condition` is falsy.

---@class LoaderProps
---@field item Element|(fun(self: Loader): Element?)|Binding|nil The element shown.

---Each size class takes an element, `false` (nothing) or a function returning one; a `bind` is reported, not shown.
---@class ResponsiveProps
---@field compact? Element|false|(fun(self: Responsive): Element?)
---@field medium? Element|false|(fun(self: Responsive): Element?)
---@field expanded? Element|false|(fun(self: Responsive): Element?)
---@field large? Element|false|(fun(self: Responsive): Element?)
---@field extraLarge? Element|false|(fun(self: Responsive): Element?)

-------------------------------------------------------------------------------
-- State and bindings
-------------------------------------------------------------------------------

---An observable table: a write that changes a top-level value calls the watchers of its key, then the `"*"` ones.
---A hot reload carries its plain data over to the new script's matching state: by order within the file, or by
---`name` (`state("prefs", { ... })`).
---@param init? table
---@return table<string, any>
---@overload fun(name: string, init?: table): table<string, any>
function state(init) end

---A state() kept between runs in the app's storage file `file` (`ui.storage`'s names; the app must be named): the
---file's values replace `defaults` (one of another type is the default), keys the file has and `defaults` doesn't are
---kept. Saved 1 s after the last change (5 s after the first at most), at quit, in the background and before a hot
---reload, only when the text changed. The file is Lua literals, read without running code; a malformed one is kept as
---`<file>.broken`. The same file again gives the same state.
---@generic T: table
---@param file string
---@param defaults T
---@return T
function savedState(file, defaults) end

---Calls `fn(new, old, key)` whenever `state[key]` changes (`"*"`: any key). `state` may also be a C++ singleton such as
---`window`: then `key` is a property's name, and `fn` runs when its `on<Key>Changed` does. Returns a function that removes
---it.
---@param state table|AppWindow A table made by state(), or a C++ singleton.
---@param key any
---@param fn fun(new: any, old: any, key: any)
---@return fun() stop
function watch(state, key, fn) end

---The data table behind a state() proxy (any other value as it is).
---@generic T
---@param state T
---@return T
function raw(state) end

---A two-way binding to `t[key]`, or to a getter and a setter.
---@param t table|fun(): any A table, or a getter.
---@param key any The key in `t`, or the setter `fun(value)`.
---@return Binding
function bind(t, key) end

---A reusable component: `fn(props, ids)` builds one instance; `ids` is the instance's own id scope.
---@generic P: table
---@param fn fun(props: P, ids: Ids): Element?
---@return fun(props?: P): Element
function component(fn) end

-------------------------------------------------------------------------------
-- Resources
-------------------------------------------------------------------------------

---@class ui.resource
local resource = {}

---The full, normalized resource name of `name` (relative names resolve against the calling script's folder).
---@param name string
---@return string
function resource.url(name) end

---The contents of resource `name`, or nil and a message when there is no such file.
---@param name string
---@return string? text
---@return string? error
function resource.read(name) end

---Whether resource `name` is a file or a folder. For a system font (`system:/fonts/<file>`): whether a theme that names
---it loads it in this run.
---@param name string
---@return boolean
function resource.exists(name) end

ui.resource = resource

-------------------------------------------------------------------------------
-- Storage
-------------------------------------------------------------------------------

---The app's own files, kept between runs in the per-user folder the OS gives the app named by
---`ApplicationWindow { org, app }` (`%APPDATA%\org\app` on Windows, `~/Library/Application Support/org/app` on macOS,
---`~/.local/share/org/app` elsewhere). Names are plain file names (`"settings.lua"`): no folders, no `..`, no drive.
---A bad name, or a call before the ApplicationWindow named the app, raises an error.
---@class ui.storage
local storage = {}

---The contents of `name`; nil when there is no such file; nil and a message when it can't be read.
---@param name string
---@return string? bytes
---@return string? error
function storage.read(name) end

---Replaces the contents of `name` with `bytes`, atomically (a crash leaves the old contents or the new ones).
---@param name string
---@param bytes string
---@return boolean ok
---@return string? error
function storage.write(name, bytes) end

---Deletes `name` (true also when there was none).
---@param name string
---@return boolean ok
---@return string? error
function storage.remove(name) end

---Whether `name` is a file in the app's storage.
---@param name string
---@return boolean
function storage.exists(name) end

---The names of the app's stored files, sorted; nil and a message when the folder can't be read.
---@return string[]? names
---@return string? error
function storage.list() end

---The storage folder as an OS path, to show the user; nil and a message when the OS gives none.
---@return string? folder
---@return string? error
function storage.folder() end

ui.storage = storage

---Names the app whose files `ui.storage` keeps, in its per-user folder: call it first in the entry script, before any
---`require`, and `ui.storage` works from the next line on. `ApplicationWindow { org, app }` is a shorthand (taking effect
---only when the window is made); naming the app again in one load must give the same names, else it's an error.
---@param t { org?: string, app: string }
function ui.app(t) end

-------------------------------------------------------------------------------
-- Window size and adaptive layouts
-------------------------------------------------------------------------------

---The size classes, smallest first.
---@type SizeClass[]
SIZE_CLASSES = { "compact", "medium", "expanded", "large", "extraLarge" }

---`t[class]`, else the value of the nearest smaller class `t` has, else of the smallest one it has.
---@generic V
---@param t table<SizeClass, V>
---@param class SizeClass
---@return V?
function pickSizeClass(t, class) end

---The name of each `on<Name>Changed` signal of the `window` object.
---@alias AppWindowSignal "onWidthChanged"|"onHeightChanged"|"onZoomChanged"|"onMaximizedChanged"|"onFullscreenChanged"|"onFocusedChanged"|"onNormalWidthChanged"|"onNormalHeightChanged"

---The app window: its size, zoom and state, and minimize, restore and close (`window`, `ui.window`). A write takes
---effect after the current frame; until then the property reads what was written, and several writes in one frame
---are one change. Each property's `on<Name>Changed(value)` runs (and `connect(window, "on<Name>Changed", fn)`'s
---listeners) at the start of the frame after it changed, whoever changed it: the script, the user or the OS.
---Writing a read-only property, or reading or writing a name it doesn't have, raises.
---@class AppWindow
---@field width number The width in dp, as the layout measures it (pixels / dpiScale(): zooming in makes it smaller). Writing resizes the window (a value that isn't a finite positive number is ignored, one above 100000 is clamped).
---@field height number The height in dp, like `width`.
---@field zoom number The user zoom (1 = 100 %), clamped to 0.5..3. Fixed at 1 in a terminal.
---@field maximized boolean Whether it is maximized; while fullscreen, whether it was before. `true` maximizes it, `false` restores it.
---@field fullscreen boolean Whether it fills its monitor (borderless, no mode change). `false` puts it back as it was.
---@field focused boolean Read-only: whether it has the keyboard focus (it is the active window).
---@field normalWidth integer Read-only: the width a restore returns to, in dp at 100 % zoom (ApplicationWindow's `width`).
---@field normalHeight integer Read-only: the height a restore returns to, in dp at 100 % zoom.
---@field onWidthChanged? fun(width: number)
---@field onHeightChanged? fun(height: number)
---@field onZoomChanged? fun(zoom: number)
---@field onMaximizedChanged? fun(maximized: boolean)
---@field onFullscreenChanged? fun(fullscreen: boolean)
---@field onFocusedChanged? fun(focused: boolean)
---@field onNormalWidthChanged? fun(normalWidth: integer)
---@field onNormalHeightChanged? fun(normalHeight: integer)
local AppWindow = {}

---Closes the window as the OS's close button does: the app quits.
function AppWindow:close() end

---Minimizes the window, after the current frame.
function AppWindow:minimize() end

---Restores the window from maximized or minimized to its normal size, after the current frame.
function AppWindow:restore() end

---Zooms `steps` presets in, or out when negative: 50, 67, 75, 80, 90, 100, 110, 125, 150, 175, 200, 250, 300 %.
---@param steps integer
function AppWindow:zoomBy(steps) end

---The app window.
---@type AppWindow
window = nil

---The safe area's insets in dp: how far the system bars (a phone's status bar, its navigation or gesture bar) and
---the display cutout reach into the window, this frame. All 0 on a desktop.
---@return { top: number, right: number, bottom: number, left: number }
function safeArea() end

---How high the on-screen keyboard (a phone's) reaches over the window's bottom edge, in dp, this frame: 0 while it is
---down, and on a desktop. The content already lays out above it.
---@return number
function keyboardInset() end

---The size class of the window's width (`window.width`).
---@return SizeClass
function sizeClass() end

---The size class of a width in dp.
---@param width number
---@return SizeClass
function sizeClassFor(width) end

-------------------------------------------------------------------------------
-- Platform
-------------------------------------------------------------------------------

---The group of each platform: `{ windows = "desktop", ..., android = "mobile", ios = "mobile" }`. `web`: "mobile" in a
---phone's or a tablet's browser, else "web".
---@type table<Platform, "desktop"|"mobile"|"web">
PLATFORMS = {}

---The OS this build runs on. Fixed for the process; a plain field, so a test can set it before building a UI.
---@type Platform
platform = "windows"

---Whether the app runs in the terminal it was started in (the program's BACKENDS), not in a window. Fixed for the
---process; a plain field, so a test can set it before building a UI.
---@type boolean
inTerminal = false

---The program's arguments (UTF-8), but imlui's own (the script's path, `--lua-defs`, `--screenshot`...); each one after
---`--` is the script's. Empty on a phone, in a browser and for a shipped app started without any. A plain field.
---@type string[]
args = {}

---The value of option `name` (without the dashes) in `args`: `--name=value`, or `--name value` when the next argument
---doesn't start with `-`; `true` for `--name` alone; `default` when it isn't there.
---@param name string
---@param default? any
---@return string|boolean|any
function option(name, default) end

---The full path of `path`, taken from the folder the program was started in: what a file name among `args` means. An
---absolute one stays; `.` and `..` are resolved. The file needn't exist.
---@param path string
---@return string
function absolutePath(path) end

---Whether `platform` is one of `names`, or in one of the groups among them (`desktop`, `mobile`).
---@param ... PlatformName
---@return boolean
function isPlatform(...) end

---The value for `platform`: its own key, else its group's (`desktop`, `mobile`), else `default`, else nil.
---`false` counts as a value. The value is returned as it is (a function stays a binding).
---@generic V
---@param t { windows?: V, macos?: V, linux?: V, android?: V, ios?: V, desktop?: V, mobile?: V, default?: V }
---@return V?
function byPlatform(t) end

---The runtime permission's status. Cached: a binding may read it. Raises for a name it doesn't know, or one the app
---didn't declare (imlui_add_app's PERMISSIONS).
---@param name PermissionName
---@return PermissionStatus
function permission(name) end

---Asks the user for the permission with the system's dialog (one at a time: requests queue). A future of the new
---status; at once, without a dialog, when it is granted or blocked already, and on a desktop.
---@param name PermissionName
---@return Future<PermissionStatus>
function requestPermission(name) end

---Opens the system settings where the user grants a permission: the app's page (Android), the privacy page for
---`name` (Windows). False where there is none.
---@param name? PermissionName
---@return boolean
function openAppSettings(name) end

---The text on the system's clipboard, "" when it holds none. Read it when the user pastes, not in a binding.
---@return string
function clipboardText() end

---Puts `text` on the system's clipboard. False when the system refuses.
---@param text string
---@return boolean
function setClipboardText(text) end

---Whether the clipboard holds text, without reading it (a binding may ask).
---@return boolean
function hasClipboardText() end

-------------------------------------------------------------------------------
-- Theme
-------------------------------------------------------------------------------

---A theme table (docs/theming.md). Every field is optional.
---@class ThemeTable
---@field design? "material"|"fluent"|"terminal"|string The design: a skin the app's build chose (imlui_add_app's SKINS: `"material"`, `"fluent"`, `"terminal"`) or registered in C++ (`registerSkin`), or a design registered from Lua (`registerDesign`, before the theme names it). Default: the first skin SKINS names. The theme starts from the design's values; its own win. An unknown name reports an error, listing the registered ones, and keeps the default.
---@field tokens? ThemeTokens Overrides of the design's tokens: the shared metrics (control height, radii, strokes, ...) every skin draws with, and the design's skin's own (Fluent's alias colors, Material's state-layer opacities; `tokensOf(design)` lists them).
---@field preset? "design"|"imgui-dark"|"imgui-light"|"imgui-classic" How ImGui's own style is set: from the design (default `"design"`) or a stock ImGui style.
---@field seed? Color The color the scheme is generated from (default `"#6750A4"`).
---@field dark? boolean|"system" Dark or light scheme (default: the design's `dark`, its default mode, else `true`); `"system"` follows the OS's light or dark mode (dark where it doesn't say).
---@field dynamicColor? boolean Android 12+: the scheme from the system's dynamic color palettes (the wallpaper's colors); elsewhere `seed` makes it (default `false`).
---@field highContrast? boolean|"system" High contrast: the colors of the OS's contrast theme, or imlui's own where it has none, in place of the design's and the theme's (default `"system"`: when the OS has it on).
---@field reducedMotion? boolean|"system" No animations: transitions, sliding and fading end at once (default `"system"`: when the OS has animations off).
---@field spacing? number Base spacing unit in dp (default 8).
---@field fontScale? number Multiplies every text size, 0.25 to 4 (default 1).
---@field shape? table<string, number> Corner radii in dp: `extraSmall`, `small`, `medium`, `large`, `extraLarge`.
---@field colors? table<string, Color> Color role overrides.
---@field imgui? table<string, Color> Raw `ImGuiCol_*` overrides by name.
---@field style? table<string, number|number[]> Raw `ImGuiStyle` overrides by field name.
---@field fonts? table<string, string|string[]> Text fonts by resource name: `regular`, `medium`, `fallback`, named fonts.
---@field icons? table<string, string> Icon aliases: a plain icon name -> the name it draws, plain or qualified (`{ close = "dismiss", back = "material:arrow_back" }`), looked up before the packs for the icons the app names (not the ones a skin draws for its controls).

---A design's tokens (docs/theming.md, Tokens): what `theme { tokens = { ... } }` overrides. The shared metrics are
---here; each linked skin's own (Fluent's alias colors, Material's opacities) are in the generated skin_tokens.lua.
---Every field is optional; lengths are dp. An unknown token or a value out of range reports an error and keeps the
---default.
---@class ThemeTokens
---@field controlHeight? number A standard control's height: buttons, text fields, combo boxes (8..200; Fluent 32).
---@field compactHeight? number A compact control's height: menu rows, small buttons (8..200; Fluent 24).
---@field controlRadius? number The corner radius of controls (0..100; Fluent 4).
---@field overlayRadius? number The corner radius of overlays and containers: cards, flyouts, dialogs (0..100; Fluent 8).
---@field strokeWidth? number A control's border width; 0: none (0..8; Fluent 1).
---@field focusStrokeWidth? number The keyboard focus rectangle's outer stroke width; 0: none (0..8; Fluent 2).
---@field focusOffset? number How far the focus rectangle lies outside the control (0..16; Fluent 0).
---@field inputUnderline? boolean Whether inputs carry an accent underline when focused (Fluent true).
---@field inputUnderlineWidth? number The focused input underline's width (0..8; Fluent 2).
---@field buttonFill? "filled"|"outline" How accent buttons (`filled`, `tonal`) are drawn (Fluent `"filled"`).
---@field paddingX? number The horizontal padding inside controls (0..100; Fluent 12).
---@field gap? number The gap between a control's parts: icon and label, label and glyph (0..100; Fluent 8).
---@field iconSize? number The size of icons inside controls (8..64; Fluent 20).
---@field submenuGap? number The space between a menu and the submenu beside it; 0: edge to edge (0..100; Fluent 4).
---@field density? number Multiplies heights, paddings and gaps, not radii, strokes or submenuGap (0.5..2; Fluent 1).
---@field selectedFill? Color A selected row's or item's background in the features' neutral looks (default: the scheme's secondaryContainer).
---@field selectedContent? Color Text and icons on selectedFill (default: the scheme's onSecondaryContainer).
---@field hoverFill? Color The layer over a hovered row or item in the features' neutral looks (default: onSurface/0.08).
---@field pressedFill? Color The layer over a pressed row or item in the features' neutral looks (default: hoverFill at 1.5x its alpha; an opaque one with onSurface/0.08 over it).

---Applies theme table `t` at the start of the next frame and returns the scheme it produces (docs/theming.md).
---@param t ThemeTable
---@return Scheme
function theme(t) end

---The scheme of the theme in effect.
---@return Scheme
function scheme() end

---The scheme `t` would produce, without applying it.
---@param t ThemeTable
---@return Scheme
function schemeFor(t) end

---A design's values for both modes, or for one (`modes.light`, `modes.dark`): color specs whose roles are the generated
---scheme's, and token overrides (a color token's roles are the theme's final scheme's).
---@class DesignColors
---@field seed? Color The seed of a theme with the design and no `seed` of its own.
---@field colors? table<string, Color> Color role overrides.
---@field imgui? table<string, Color> Raw `ImGuiCol_*` overrides by name.
---@field tokens? ThemeTokens Token overrides: the shared ones and the skin's own, a mode's over the ones for both.

---A design's `modes`: the seed and colors of each mode.
---@class DesignModes
---@field light? DesignColors The seed, colors and tokens in light mode, over the ones for both.
---@field dark? DesignColors The seed, colors and tokens in dark mode, over the ones for both.

---A text style of a design's type ramp: what `type` changes in its base's.
---@class DesignTextStyle
---@field size? number The size in dp (1..512).
---@field lineHeight? number dp from one line's top to the next one's; 0: the size (0..1024).
---@field weight? "regular"|"medium"

---A design table (docs/theming.md, Designs from Lua): `registerDesign(name, t)`. Every field but `base` is optional; a
---theme with the design starts from them and its own values win.
---@class DesignTable: DesignColors
---@field base string The design it is built on, registered before it: a skin (`"material"`, `"fluent"`, `"terminal"`) or a Lua design. Its skin draws the controls; the new design is a copy of it with this table's values over it.
---@field label? string What `designs()` lists (default: the name).
---@field dark? boolean|"system" The design's default mode: the mode of a theme with no `dark` of its own.
---@field modes? DesignModes Each mode's seed and colors, over the ones for both.
---@field shape? table<string, number> The shape scale a theme starts from: `extraSmall`, `small`, `medium`, `large`, `extraLarge`.
---@field spacing? number The spacing a theme starts from.
---@field type? table<string, DesignTextStyle> Its type ramp: changes of its base's text styles, by name (`bodyMedium`).
---@field fonts? table<string, string|string[]> Its fonts by resource name (relative ones to the registering script): `regular`, `medium`, `fallback`, named fonts; a theme's win, each on its own.
---@field icons? table<string, string> Icon aliases, under the theme's.
---@field style? table<string, number|number[]> Raw `ImGuiStyle` overrides, under the theme's.

---Registers design `name` (a letter, then letters, digits, `_` or `-`), built on `t.base`: a snapshot of that design
---with `t` over it, drawn by its skin. `theme { design = name }` picks it. Registering the design of the theme in effect
---again makes the theme again. A field's problem is reported and the field skipped; a bad name, a `t` that isn't a
---table, an unknown base, a base built on `name` or a C++ design's name is an error and registers nothing. The script's designs go with it on
---a reload.
---@param name string
---@param t DesignTable
function registerDesign(name, t) end

---A design a theme can name.
---@class DesignInfo
---@field name string
---@field label string Its label, else its name.
---@field base? string The design it was built on; nil for a skin.
---@field skin string The skin that draws it.
---@field dark? boolean|"system" Its default mode, the mode of a theme with no `dark` of its own (a design table's `dark`); nil when it has none.
---@field source? string The script that registered it (a full resource name, `app:/main.lua`); nil for a design registered in C++, or when the registering script isn't known (a tail call, a chunk from `load()` or C++).

---Every name `theme { design = ... }` accepts, sorted by name: the skins and the designs registered from Lua.
---@return DesignInfo[]
function designs() end

---A token's value: a number, a boolean, an enum's choice or a color (`"#RRGGBBAA"`).
---@alias TokenValue number|boolean|string

---A token's values in each mode.
---@class TokenModes
---@field light TokenValue
---@field dark TokenValue

---A token a design takes (`tokensOf(design)`): a shared one, or one its skin declares.
---@class TokenInfo
---@field name string What `tokens = { ... }` names it.
---@field kind "number"|"boolean"|"enum"|"color"
---@field skin? string The skin that declares it; nil for a shared token (every skin draws with it).
---@field min? number A number's least value.
---@field max? number A number's greatest value.
---@field choices? string[] An enum's choices.
---@field doc string What it does.
---@field default TokenModes What a theme with the design and no `tokens` of its own has.
---@field value? TokenValue The theme in effect's, when its design is this one.

---The tokens design `design` (default: the theme's) takes: the shared ones, then its skin's (Fluent's alias colors,
---Material's state-layer opacities), with their defaults in light and dark. An unknown design is an error.
---@param design? string
---@return TokenInfo[]
function tokensOf(design) end

---One of Android's system tonal palettes, by its stop names: `[0]` (tone 100, white), `[10]`, `[50]`, `[100]`, ...,
---`[900]`, `[1000]` (tone 0, black), each `"#RRGGBB"`.
---@alias SystemPalette table<integer, string>

---The colors of a contrast theme (`systemColors().contrast`), each `"#RRGGBB"`.
---@class ContrastColors
---@field window string The background.
---@field text string Text on it.
---@field highlight string What is selected or stands out.
---@field highlightText string Text on the highlight.
---@field link string
---@field disabledText string

---What the OS says about the app's look (docs/theming.md, System colors and dynamic color).
---@class SystemColors
---@field dark? boolean The OS is in dark mode; nil when it doesn't say.
---@field palettes? { accent1: SystemPalette, accent2: SystemPalette, accent3: SystemPalette, neutral1: SystemPalette, neutral2: SystemPalette } Android 12 and later: the dynamic color palettes.
---@field highContrast? boolean The user wants high contrast; nil when the OS doesn't say.
---@field contrast? ContrastColors The contrast theme's colors (Windows).
---@field reducedMotion? boolean The user turned animations off; nil when the OS doesn't say.

---What the OS says about the app's look: its light or dark mode, high contrast, reduced motion and Android 12+'s dynamic
---color palettes.
---@return SystemColors
function systemColors() end

---A state() that applies itself as the theme now and on every change. Carried over a hot reload like a state().
---@generic T: table
---@param init T
---@return T
---@overload fun(name: string, init: table): table
function themeState(init) end

---How the app writes dates and times (DatePicker, Calendar, TimePicker): `dateLocale { firstDayOfWeek = "monday",
---dateFormat = "dd.MM.yyyy", hour24 = true }`. What the table leaves out is the OS's preference, else English. Without
---an argument: the locale in effect, every field set.
---@param t DateLocale
---@overload fun(): DateLocale
function dateLocale(t) end

---A text in the app's language: `text`, in English, is the key in `translations/<language>.lua`; itself when it isn't
---translated. `values` fills in its {names}: `tr("Hello, {name}", { name = user })`; `n` also picks the plural:
---`tr("{n} files", { n = #files })`.
---@param text string
---@param values? table<string, any>
---@return string
function tr(text, values) end

---The tag of the language in use: its file's name ("uk"), "en" without one.
---@return string
function language() end

---The languages the app has, sorted: the tags of its files in `translations/`, and "en".
---@return string[]
function languages() end

---Chooses the app's language; nil: the system's again. The script runs again in it, as after a hot reload; a call at
---its top (the saved language) doesn't undo a choice made while the app runs. Not saved: keep it in `ui.storage`.
---@param tag? string
function setLanguage(tag) end

---Color functions; they return `"#RRGGBB"` (or `"#RRGGBBAA"`) and raise for an invalid color.
---@class ui.color
color = {}

---Linear sRGB interpolation from `a` to `b`.
---@param a Color
---@param b Color
---@param t number 0..1
---@return string
function color.mix(a, b, t) end

---The tone `t` (lightness: 0 = black, 100 = white) of `c`'s hue and chroma.
---@param c Color
---@param t number
---@return string
function color.tone(c, t) end

---`c` with alpha `a`.
---@param c Color
---@param a number
---@return string
function color.alpha(c, a) end

---A spec resolved against the current scheme.
---@param c Color
---@return string
function color.resolve(c) end

---Whether the current theme is dark.
---@return boolean
function isDark() end

---Whether the theme in effect is a high-contrast one (`theme { highContrast = ... }`): colors an app draws itself should
---be the scheme's roles then.
---@return boolean
function isHighContrast() end

---Whether the UI moves without animations (`theme { reducedMotion = ... }`): an app's own clock-driven drawing should
---stand still then.
---@return boolean
function isReducedMotion() end

---The optional features this program links, in its build's order (imlui_add_app's FEATURES: "notifications", ...).
---A feature's functions raise "not linked" in a program built without it.
---@return string[]
function features() end

---The icon packs the app links, in the order a plain icon name tries them after its design's own pack: `"material"`
---(Material Icons), `"fluent"` (Fluent UI System Icons), an app's own. The packs of the skins its build chose
---(imlui_add_app's SKINS) and those it added (ICONS); what a qualified icon name `"<pack>:<name>"` accepts.
---@return string[]
function iconPacks() end

---Whether icon `name` draws: a plain name (`"home"`, `"dismiss"`), looked up in the theme's `icons` map, then in the
---design's pack and then the other packs by their own names, or a qualified one (`"fluent:dismiss"`, `"material:home"`):
---that pack's own glyph only. An icon whose name is false here draws a placeholder box.
---@param name string
---@return boolean
function hasIcon(name) end

-------------------------------------------------------------------------------
-- Timers and frames
-------------------------------------------------------------------------------

---Calls `fn()` once after `ms` milliseconds (nil or 0: next frame).
---@param fn fun()
---@param ms? number
---@return integer id
function setTimeout(fn, ms) end

---Calls `fn()` every `ms` milliseconds (a positive, finite number).
---@param fn fun()
---@param ms number
---@return integer id
function setInterval(fn, ms) end

---Cancels a timeout or interval (nil is ignored).
---@param id integer?
function clearTimer(id) end

---Calls `fn(time)` at the start of every rendered frame, after the timers. Returns a function that removes it.
---@param fn fun(time: number)
---@return fun() stop
function onFrame(fn) end

---A Shortcut element as `shortcuts()` lists it.
---@class ShortcutInfo
---@field keys string[] The chords as written, without those a focused control keeps now; the first is the one to show.
---@field hint string? The `hint` prop; nil when unset, "" or false.
---@field keyLabel string? The `keyLabel` prop; nil when "".
---@field description string? The `description` prop; nil when "".
---@field priority number
---@field scope "layer"|"app"
---@field hintOnly boolean True for one without `onActivated`: it takes no key.
---@field element Shortcut
---@field run fun()? Calls its `onActivated`; nil for a hint-only one.

---The Shortcut elements of the last frame rendered, in tree order. Without `element`: those that would fire now
---(enabled, in the top layer of keys or with scope = "app", on a key no focused control keeps), hint-only ones too.
---With an element: the enabled ones of
---the layer it renders in (empty until it rendered once after the first call).
---@param element? table
---@return ShortcutInfo[]
function shortcuts(element) end
---The key chord `keys` (written as for a `Shortcut`) as the user presses it where the app runs: "Ctrl+S", "?" for
---"Shift+Slash" (in a window the keyboard layout's character), "r" for "R" in a terminal, "⌘S" for "Cmd+S" on a Mac. A
---chord it can't read is an error.
---@param keys string
---@return string
function keyLabel(keys) end

---keyLabel()'s keys apart, modifiers first, one keycap each: { "Ctrl", "Shift", "S" }, { "?" }, { "⌘", "S" }.
---@param keys string
---@return string[]
function keyParts(keys) end

---Calls `fn()` once when the app is about to quit (close button, window:close(), the OS), after the last frame, with
---the window still there. Not on a hot reload, nor when the process is killed. Returns a function that removes it.
---@param fn fun()
---@return fun() stop
function onQuit(fn) end

---Calls `fn()` when Back is pressed (Android's Back button or gesture, a keyboard's Browser Back key) and nothing in the
---UI took it (no dialog, drawer, menu or popup closed, no text field stopped). Return true when it handled it; the
---newest runs first; unhandled, Android minimizes the app (a desktop does nothing). Returns a function that removes it.
---@param fn fun(): boolean?
---@return fun() stop
function onBack(fn) end

---Calls `fn()` when the app goes to the background (a phone's home button, another app in front): right away, before
---the OS may kill it without a quit, so save what must survive here. No frames until it is back. Returns a function
---that removes it.
---@param fn fun()
---@return fun() stop
function onBackground(fn) end

---Calls `fn()` when the app is back in the foreground; a frame follows. Returns a function that removes it.
---@param fn fun()
---@return fun() stop
function onForeground(fn) end

---Calls `fn()` when the OS runs low on memory: drop what the app can rebuild. imlui then trims its own caches and
---collects garbage. Returns a function that removes it.
---@param fn fun()
---@return fun() stop
function onLowMemory(fn) end

---Asks for a frame now, or after `ms` milliseconds.
---@param ms? number
function requestFrame(ms) end

---Where an element was laid out on the last frame rendered, in dp from the window's top-left (the layout's rect, not
---moved by `offsetX` / `scale`), or nil when it wasn't rendered on that frame (culled, hidden, not in the tree) or isn't
---visual. An open Dialog or ModalNavigationDrawer and a shown snackbar have the rect where they show. `target`: an
---element, or the id of one in the app scope; `part`: a piece of it the element records (the snackbar's `"action"`,
---`"close"`). For UI tests and tools, not per frame.
---@param target table|string
---@param part? string
---@return { x: number, y: number, width: number, height: number }?
function rectOf(target, part) end

-------------------------------------------------------------------------------
-- Async
-------------------------------------------------------------------------------

---A value that arrives later: a C++ method's result, sleep(), an async function's result, future().
---@class Future<T>
---@field state "pending"|"done"|"failed"|"cancelled"
---@field value? T The first value, once done.
---@field error? any The error, once failed; "cancelled" once cancelled.
---@field progress? number The last progress reported while pending.
local Future = {}

---When done, `onValue(values...)`; when failed, `onError(err)`. The new future settles with what the handler returns.
---@param onValue? fun(...: any): any
---@param onError? fun(err: any): any
---@return Future<any>
function Future:next(onValue, onError) end

---`f:next(nil, onError)`.
---@param onError? fun(err: any): any
---@return Future<any>
function Future:catch(onError) end

---Settles a pending future as cancelled and stops what it waits on. False when it already settled.
---@return boolean
function Future:cancel() end

---Calls `fn(progress)` at each progress reported until the future settles. Returns the future.
---@param fn fun(progress: number)
---@return self
function Future:onProgress(fn) end

---Only for a future made by future(): reports progress `p`. False once settled.
---@param p number
---@return boolean
function Future:report(p) end

---Only for a future made by future(): settles it with `values`. Whether it settled it.
---@param ... any
---@return boolean
function Future:resolve(...) end

---Only for a future made by future(): fails it with `err`. Whether it settled it.
---@param err any
---@return boolean
function Future:reject(err) end

---Calling the result runs `fn(...)` in a coroutine and returns a future of its results.
---@param fn fun(...: any): ...
---@return fun(...: any): Future<any>
function async(fn) end

---Inside an async function: waits for future `f` and returns its values, or raises its error.
---@generic T
---@param f Future<T>
---@return T
---@overload fun(v: any): any
function await(f) end

---A future done after `ms` milliseconds.
---@param ms? number
---@return Future<nil>
function sleep(ms) end

---Saves the window's next presented frame as a PNG at `path`, in physical pixels: done with `path` once written, failed
---with why it couldn't be.
---@param path string
---@return Future<string>
function screenshot(path) end

---A future done with the list of the first values of `list` once all are done; failed or cancelled like the first
---input that fails or is cancelled, and then the others are released. The list runs to `list.n` when set, else to its
---largest index: a `nil` among the inputs is a value (`table.pack(...)` works as it is).
---@param list { [integer]: any, n: integer? }
---@return Future<any[]>
function all(list) end

---A future that settles like `f`, or fails with "timed out after <ms> ms" (releasing `f`) if `f` is still pending
---after `ms` milliseconds.
---@generic T
---@param f Future<T>
---@param ms number
---@return Future<T>
function timeout(f, ms) end

---A future that settles like the first of `list` to settle (done, failed or cancelled); the others are released. The
---list runs to `list.n` when set, else to its largest index: a `nil` among the inputs is a value, which wins at once.
---@param list { [integer]: any, n: integer? }
---@return Future<any>
function race(list) end

---A pending future the script settles with `f:resolve(...)` / `f:reject(err)`.
---@return Future<any>
function future() end

-------------------------------------------------------------------------------
-- Snackbar, logging, misc
-------------------------------------------------------------------------------

---@class SnackbarOptions
---@field action? string Action button label.
---@field onAction? fun() Called when the action is clicked.
---@field duration? number Visible time in ms (default 4000).
---@field closable? boolean Shows a close icon.
---@field body? string More text below the message (Fluent: the toast's body under its Semibold title).
---@field intent? ToastIntent `"info"` (default), `"success"`, `"warning"` or `"error"`: the toast's icon and color under design "fluent", the bar's color under "terminal" (Material ignores it).

---Shows a brief message at the bottom of the window.
---@param text string
---@param opts? SnackbarOptions
function snackbar(text, opts) end

---Logging through the C++ logger: `string.format(fmt, ...)` when arguments are given, else `tostring(fmt)`. At a
---level that's off the message isn't built (no `string.format`, no `__tostring`).
---@class ui.log
log = {}
---@param fmt any
---@param ... any
function log.trace(fmt, ...) end
---@param fmt any
---@param ... any
function log.debug(fmt, ...) end
---@param fmt any
---@param ... any
function log.info(fmt, ...) end
---@param fmt any
---@param ... any
function log.warn(fmt, ...) end
---@param fmt any
---@param ... any
function log.error(fmt, ...) end
---Whether `log[level]` logs: check it before gathering an expensive message.
---@param level "trace"|"debug"|"info"|"warn"|"error"
---@return boolean
function log.enabled(level) end

---Shows a script error in the error overlay (logged once).
---@param message string
function reportError(message) end

---Seconds on the app clock.
---@return number
function time() end

---Duration of the last frame, in seconds.
---@return number
function deltaTime() end

---Current frame rate.
---@return number
function fps() end

---The Dear ImGui version.
---@return string
function imguiVersion() end

---The renderer the window runs on, as it started (`ApplicationWindow`'s `renderer = "auto"` picks one and falls back).
---@class RendererInfo
---@field api "opengl"|"gpu" OpenGL (OpenGL ES on Android) or SDL_GPU.
---@field backend "opengl"|"opengles"|"direct3d12"|"vulkan"|"metal"|string What it draws with: the OpenGL flavour, or the SDL_GPU driver (the `renderer` prop's value for it).
---@field version? string The driver's version as the API reports it (GL_VERSION; SDL_GPU's driver version where SDL tells it).
---@field device? string The GPU's name, where the API tells it.
---@field requested "auto"|"opengl"|"gpu"|"direct3d12"|"vulkan"|"metal" The renderer asked for (`renderer` prop or IMLUI_RENDERER).
---@field fallback boolean The renderer asked for didn't start and this is the other one.

---The renderer the window runs on: for an "about" screen or diagnostics. nil before the window opens (while the
---script first loads) and without a window (the UI test harness).
---@return RendererInfo?
function renderer() end

---Ends the frame loop and exits.
function quit() end

---Reloads the script before the next frame. The states keep their values; `fresh = true` starts them from their
---initial values.
---@param opts? { fresh?: boolean }
function reload(opts) end

---Opens `url` with the system: a web page in the browser, another scheme or a file in the app for it. Returns whether
---the system took it. Check a URL that isn't yours first: `if url:match("^https?://") then openUrl(url) end`.
---@param url string
---@return boolean
function openUrl(url) end

---Size of `text` in dp for a text style (default "bodyLarge"), in a named font when given.
---@param text string|number
---@param style? TextStyle
---@param font? string
---@return number w
---@return number h
function textSize(text, style, font) end

---The effective dp -> pixel factor: contentScale() * window.zoom.
---@return number
function dpiScale() end

---The monitor content scale.
---@return number
function contentScale() end

---Turns culling on or off for every container.
---@param on boolean
function setCulling(on) end

---Whether culling is on.
---@return boolean
function culling() end

-------------------------------------------------------------------------------
-- native
-------------------------------------------------------------------------------

---What `native.memoryStats()` returns (docs/lua-api.md).
---@class imlui.MemoryStats
---@field process { privateBytes?: number, privateWorkingSet?: number } Absent where the OS can't tell.
---@field imgui { windows: integer, tables: integer, tableIds: integer, tabBars: integer, storageEntries: integer, openPopups: integer, textures: integer, fonts: integer, bakedFonts: integer, fontAtlasBytes: integer }
---@field elements integer Live elements.
---@field scriptObjects integer Live ScriptObjects (elements and singletons included).
---@field lua { heapBytes: integer, registryRefs: integer }
---@field images { bytes: integer, entries: integer, textures: integer }
---@field caches table<string, { entries: integer, bytes?: integer, bound: "ownedByElement"|"ownedByScript"|"lru"|"age"|"cap"|"budget"|"swept"|"perState"|"drained", limit?: integer }> Every registered cache, by name.
---@field frame integer ImGui's frame count.

---The C++ library behind the functions above (`require "imlui.native"`).
---@class imlui.native
---@field setTheme fun(t: ThemeTable, script?: string): Scheme `script`: the full resource name of the script that declared the theme; relative font names resolve against its folder.
---@field schemeFor fun(t: table): Scheme
---@field scheme fun(): Scheme
---@field isDark fun(): boolean
---@field isHighContrast fun(): boolean
---@field isReducedMotion fun(): boolean
---@field refreshDefaultTheme fun() Makes the theme of a script that sets none again, for the OS's contrast now.
---@field registerDesign fun(name: string, t: DesignTable, script?: string, source?: string): boolean, string? Registers a design; false and the error of a call that registers nothing. `script`: the full resource name relative font names resolve against (its folder); `source`: the registering script, what `designs()` reports (nil: not known).
---@field designs fun(): DesignInfo[]
---@field tokensOf fun(design?: string): TokenInfo[]
---@field designFollowsSystem fun(name?: string): boolean Whether design `name` (nil: the default one) gives a theme with no `dark` the OS's mode.
---@field iconPacks fun(): string[]
---@field hasIcon fun(name: string): boolean
---@field systemColors fun(): SystemColors
---@field injectSystemColors fun(t: SystemColors): boolean Sets the system colors as the OS would (UI tests, tools); when they changed, a theme that follows them is made again. Returns whether they changed.
---@field dateLocale fun(t?: DateLocale): DateLocale?
---@field systemLanguages fun(): string[] The languages the user prefers, best first ("uk-UA").
---@field injectSystemLanguages fun(tags?: string[]) Sets them, instead of the platform's (UI tests, tools); nil: the platform's again.
---@field languageChoice fun(): string?, boolean
---@field setLanguageChoice fun(tag?: string, running?: boolean)
---@field ownTexts fun(): string[] The texts imlui itself shows, in English.
---@field setOwnTranslations fun(texts: table<string, string>)
---@field injectDatePreferences fun(t?: { firstDayOfWeek?: Weekday, dateFormat?: string, hour24?: boolean }) Sets what the OS prefers for dates and times, instead of the platform's (UI tests, tools); nil: the platform's again.
---@field color fun(c: Color): string
---@field tone fun(c: Color, t: number): string
---@field mix fun(a: Color, b: Color, t: number): string
---@field alpha fun(c: Color, a: number): string
---@field time fun(): number
---@field deltaTime fun(): number
---@field fps fun(): number
---@field dpiScale fun(): number
---@field contentScale fun(): number
---@field setCulling fun(on: boolean)
---@field culling fun(): boolean
---@field safeArea fun(): { top: number, right: number, bottom: number, left: number }
---@field keyboardInset fun(): number
---@field sizeClass fun(): SizeClass
---@field permission fun(name: PermissionName): PermissionStatus?, string? Backs `permission()`: nil and the message for a bad name.
---@field requestPermission fun(name: PermissionName): Future<PermissionStatus>?, string? Backs `requestPermission()`.
---@field openAppSettings fun(name?: PermissionName): boolean?, string? Backs `openAppSettings()`.
---@field injectPermission fun(name: PermissionName, status?: PermissionStatus, answer?: PermissionStatus) The permission's status from now on, in place of the OS's (UI tests): a request settles at once with `answer` (default: the status), which becomes the status; no status: the OS's again.
---@field injectOpenAppSettings fun(on: boolean) `openAppSettings()` records what it is asked for and returns true, opening nothing (UI tests); false or a new Lua state: the OS's settings again. Either way the record starts empty.
---@field openedAppSettings fun(): (PermissionName|false)[] What `openAppSettings()` was asked for while injected, oldest first (false: no name).
---@field clipboardText fun(): string
---@field setClipboardText fun(text: string): boolean?, string? Backs `setClipboardText()`: nil and the message for a bad argument.
---@field hasClipboardText fun(): boolean
---@field injectClipboard fun(on: boolean) An in-memory clipboard, empty, in place of the system's, for scripts and text fields (UI tests); false or a new Lua state: the system's again.
---@field sizeClassFor fun(width: number): SizeClass
---@field platform fun(): Platform The OS this build targets (backs `ui.platform`).
---@field mobileBrowser fun(): boolean Whether the app runs in a browser on a phone or a tablet.
---@field keyLabel fun(keys: string): string Backs `keyLabel()`: the label where the app runs, or an error.
---@field keyParts fun(keys: string): string[] Backs `keyParts()`: the label's keys apart, or an error.
---@field shortcuts fun(element?: table): table[] Backs `shortcuts()`: the Shortcut elements of the last frame, without `run`.
---@field runShortcut fun(element: table): boolean Backs `shortcuts()`' `run`: calls the element's `onActivated`; false when it is gone.
---@field requestFrame fun(seconds?: number)
---@field textSize fun(text: string|number, style?: TextStyle, font?: string): number, number
---@field openUrl fun(url: string): boolean
---@field quit fun()
---@field reload fun()
---@field imguiVersion fun(): string
---@field renderer fun(): RendererInfo?
---@field absolutePath fun(path: string): string? Backs `ui.absolutePath`; nil when it isn't UTF-8 (Windows).
---@field screenshot fun(path: string): integer Starts a capture of the next presented frame (backs `ui.screenshot`).
---@field screenshotResult fun(id: integer): boolean?, string? nil while pending, then true, or false and why.
---@field log fun(level: "trace"|"debug"|"info"|"warn"|"error", message: any)
---@field logEnabled fun(level: "trace"|"debug"|"info"|"warn"|"error"): boolean
---@field elementRect fun(element: table, part?: string): number?, number?, number?, number? Where the element (or its named `part`) was laid out or shown on the last frame rendered (x, y, width, height in dp from the window's top-left), or nil when it wasn't on it.
---@field injectMouse fun(x: number, y: number, down?: boolean, wheel?: number)
---@field injectKey fun(key: string, down: boolean, ctrl?: boolean, shift?: boolean, alt?: boolean)
---@field injectLifecycle fun(event: "background"|"foreground"|"lowMemory"|"terminating", ms?: number) The OS's lifecycle event after `ms` milliseconds (0: once the current call is over), as a phone sends it (UI tests, tools).
---@field injectDeviceLoss fun(failures?: integer) Loses the graphics device once the current call is over, as a driver update does; the renderer starts again after `failures` (default 0) tries that fail (tests, tools).
---@field injectText fun(text: string) Typed characters (UTF-8) for the focused text field (UI tests), as a backend's text input.
---@field injectSafeArea fun(top?: number, right?: number, bottom?: number, left?: number) The safe area's insets in dp from the next frame on, in place of the platform's (UI tests); no arguments: the platform's again.
---@field injectKeyboard fun(height?: number) An on-screen keyboard `height` dp high, shown, from the next frame on, in place of the platform's (UI tests); no argument: the platform's again.
---@field injectTouch fun(id: integer, phase: "down"|"move"|"up"|"cancel", x: number, y: number, pressure?: number) A finger event in window pixels (UI tests); the first finger also moves the mouse, as a touch screen.
---@field injectDrop fun(phase: "over"|"drop"|"leave", x?: number, y?: number, content?: { files?: string[], text?: string }) Something another program drags over the window, in window pixels (UI tests); `content` with "drop".
---@field injectPen fun(x: number, y: number, opts?: { down?: boolean, pressure?: number, tiltX?: number, tiltY?: number, rotation?: number, distance?: number, slider?: number, tangentialPressure?: number, eraser?: boolean, barrel?: boolean, proximity?: boolean }) One pen update in window pixels (UI tests), with the pen's mouse; a field left out keeps its value.
---@field pen fun(): { x: number, y: number, down: boolean, pressure: number, tiltX: number, tiltY: number, rotation: number, distance: number, slider: number, tangentialPressure: number, eraser: boolean, barrel: boolean }? The pen in dp from the window's top-left, or nil when none is near the tablet.
---@field touches fun(): { id: integer, x: number, y: number, pressure: number }[] The fingers on the screen, in dp from the window's top-left, in the order they went down.
---@field reportError fun(message: string)
---@field memoryStats fun(): imlui.MemoryStats Tooling: what the app holds now (process memory, ImGui, elements, Lua, images, every registered cache). Walks a few tables: a few calls a second, not per element.
---@field features fun(): string[], table<string, true> Backs `features()`: the linked features' names (and those with a Lua part).
---@field featureNames fun(): table<string, string> Every feature declared in the build (imlui_feature's NAMES, linked or not): its Lua names, each to its feature's name. The prelude's stubs for the unlinked ones.
---@field args string[] The program's arguments for scripts (backs `ui.args`).
---@field backend "gui"|"tui" What the app is shown in: the backend's name.
---@field inTerminal fun(): boolean Whether the host's renderer shows the app in a terminal's characters (backs `ui.inTerminal`; `keyLabel()` and the key hints follow it too).
---@field fullDebug boolean Internal: whether scripts get the whole `debug` library (dev builds); read once by the prelude.
---@field checkProps boolean Internal: whether a prop an element's type doesn't take is warned about (dev builds, UI tests); read once by the prelude.
---@field firstWarning fun(message: string): boolean Internal: whether a warning about a prop is to be logged (a UI test run says each once).
---@field setScopeHooks fun(scopeOf: table, inScope: (fun(scope: table|false, fn: function, ...: any): ...), scopeStack?: table) Internal: called once by the prelude (`scopeStack[1]`: the scope stack in use).
---@field presenceLeave fun(el: Element): boolean Internal: a container took `el` out of its children; true while it exits (the prelude's `If`, `Loader`, `Repeater`).
---@field presenceGone fun(el: Element): boolean Internal: whether the exit of an element presenceLeave kept has ended.
---@field presenceReturn fun(el: Element) Internal: `el` is back among its container's children.
---@field lastIndex fun(t: table): integer Internal: where a walk over the positional children of `t` ends, as the renderer's: its largest positive integer key (a `nil` among the children is skipped, whatever `#t` says).
native = {}

-------------------------------------------------------------------------------
-- The same functions as members of `ui`
-------------------------------------------------------------------------------

ui.native = native
ui.element = element
ui.types = types
ui.registerId = registerId
ui.checkId = checkId
ui.ids = ids
ui.env = env
ui.state = state
ui.savedState = savedState
ui.watch = watch
ui.raw = raw
ui.bind = bind
ui.component = component
ui.SIZE_CLASSES = SIZE_CLASSES
ui.pickSizeClass = pickSizeClass
ui.safeArea = safeArea
ui.keyboardInset = keyboardInset
ui.window = window
ui.sizeClass = sizeClass
ui.sizeClassFor = sizeClassFor
ui.PLATFORMS = PLATFORMS
ui.platform = platform
ui.inTerminal = inTerminal
ui.args = args
ui.option = option
ui.absolutePath = absolutePath
ui.isPlatform = isPlatform
ui.byPlatform = byPlatform
ui.permission = permission
ui.requestPermission = requestPermission
ui.openAppSettings = openAppSettings
ui.clipboardText = clipboardText
ui.setClipboardText = setClipboardText
ui.hasClipboardText = hasClipboardText
ui.theme = theme
ui.scheme = scheme
ui.schemeFor = schemeFor
ui.registerDesign = registerDesign
ui.designs = designs
ui.tokensOf = tokensOf
ui.systemColors = systemColors
ui.themeState = themeState
ui.dateLocale = dateLocale
ui.tr = tr
ui.language = language
ui.languages = languages
ui.setLanguage = setLanguage
ui.color = color
ui.isDark = isDark
ui.isHighContrast = isHighContrast
ui.isReducedMotion = isReducedMotion
ui.features = features
ui.iconPacks = iconPacks
ui.hasIcon = hasIcon
ui.setTimeout = setTimeout
ui.setInterval = setInterval
ui.clearTimer = clearTimer
ui.onFrame = onFrame
ui.shortcuts = shortcuts
ui.keyLabel = keyLabel
ui.keyParts = keyParts
ui.onQuit = onQuit
ui.onBack = onBack
ui.onBackground = onBackground
ui.onForeground = onForeground
ui.onLowMemory = onLowMemory
ui.requestFrame = requestFrame
ui.rectOf = rectOf
ui.delegateIndex = delegateIndex
ui.async = async
ui.await = await
ui.sleep = sleep
ui.screenshot = screenshot
ui.all = all
ui.timeout = timeout
ui.race = race
ui.future = future
ui.snackbar = snackbar
ui.log = log
ui.print = print
ui.reportError = reportError
ui.time = time
ui.deltaTime = deltaTime
ui.fps = fps
ui.imguiVersion = imguiVersion
ui.renderer = renderer
ui.quit = quit
ui.reload = reload
ui.openUrl = openUrl
ui.textSize = textSize
ui.dpiScale = dpiScale
ui.contentScale = contentScale
ui.setCulling = setCulling
ui.culling = culling

return ui
