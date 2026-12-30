# Lua API

Everything here is defined in `src/resources/imlui.lua` (the DSL prelude) and its parts in `src/resources/imlui/_dsl/`
([The DSL's files](architecture.md#the-dsls-files)) or in the native `imlui.native` library it wraps. For completion and
type checks in an editor, an app writes Lua language-server definitions of all of it and of its registered types with
`--lua-defs <dir>` ([Editor support](extending.md#editor-support-lua-definitions)).

## The script environment

A UI script runs in `ui.env`, not in `_G`. It must **return the root element**, usually an `ApplicationWindow`.
The engine reports an error if the script returns anything other than a table. (Precisely: each script loaded as a
resource, the entry script and every component, gets its own thin environment over `ui.env`, whose `ui`, `Image`,
`theme`, `themeState` and `resource` know the script's name, so [relative names](#resources) resolve against its
folder. Globals, app-level ids and fields set on `ui` are shared by all scripts, as if they ran in `ui.env` itself.)

Scripts run on Lua 5.5. Its `global` declarations go through the script's environment like any free name, but once a
scope declares one (`global x`, `global function f() end`), every other free name in that scope must be declared too:
`Column`, `print` and app-level ids then fail to compile ("variable 'Column' not declared") unless the scope also says
`global *`. A `for` loop's control variable is read-only.

A free name `x` in a script is looked up in this order:

1. **Globals the scripts assigned**: `count = 0` at a script's top level (or in any function it runs) sets a global
   in `ui.env`, shared by all scripts, and it wins over everything below, `ui.*` names included.
2. **The app's names**: the [C++ singletons](extending.md#singletons) the app registered (for example `backend`) and
   any other global its C++ set, and an element type it registered under the name of a feature its program doesn't
   link. See [Names](#names).
3. **`ui.x`**: everything on this page, plus the built-in element constructors, the linked
   [features](features.md)' names, and an "isn't linked" error for the others. `ui` itself is also available.
4. **Lua's own globals** (`_G`): `math`, `string`, `table`, `os`, `io`, `require`, ....
5. **App-level element ids**: `TextField { id = "nameField" }` makes `nameField` refer to that element table, QML
   style (see [Element ids](#element-ids)).
6. **Any other Capitalized name** becomes an element constructor (`ui.element(name)`), so elements registered
   from C++ work without any Lua changes. For a [registered C++ type](extending.md) it's a typed constructor.
   The constructor stays below the ids: a name read before an element registers it as an id (a binding that runs
   before a `Loader` builds `Card { id = "Details" }`) is the id from then on, not stuck as a constructor.

```lua
TextField { id = "nameField", label = "Name", text = "" },
Text { text = function() return "Hello, " .. nameField.text end },
```

### Names

`ui` is imlui's namespace: what this page lists, the element constructors, the names of the
[features](features.md) the program links, and for those it doesn't, a stand-in that raises "the X feature isn't
linked: add it to the program's FEATURES". A script's free names are those same members (`Text` is `ui.Text`), with
one difference: **the app's own names come first**. A C++ singleton the app registers under a name imlui also uses
is what the bare name means in every script, and `ui.<name>` stays imlui's:

```lua
-- The app registered its own `audio` object (registerSingleton("audio", mixer)) and links FEATURES audio.
audio:switchOutput("Speakers")    -- the app's
ui.audio.volume = 0.5             -- the audio feature's
ui.playSound("click.wav")         -- ui.x is always imlui's
```

A dev build says so once per name, in the log:

```
audio (the app's) hides imlui's audio (the audio feature): scripts reach imlui's as ui.audio
```

The name of a feature the program doesn't link isn't reported: there the app's is the only one (`audio` in an app
without `FEATURES audio`). Element types are different: an element table is built by its type's name, so there is
one type per name. An app's `registerType` under a linked feature's element name (`Plot` with `FEATURES charts`)
throws; under a built-in's, it replaces the built-in for every script, as it always has. The build's check of the
scripts ([features](features.md#the-build-checks-the-scripts)) asks the program for the app's names that are also a
feature's, since it doesn't see C++.

`ui` as a script sees it holds no internals: the members whose names start with two underscores (`ui.__load`,
`ui.__tick`, ...) are the engine's and the testing kit's, which get the whole DSL table from `require("imlui")`.

### Element ids

Every constructor registers its `id` (`ui.registerId(props)`), the Lua-side `Repeater`, `ListView`, `If`,
`Loader` and `Responsive` included: `ListView { id = "list", ... }` is `list`. Where it goes depends on the
**scope** the element is built in:

| Built ... | Registers in | Free name? |
|---|---|---|
| outside every component instance and delegate: the entry script, the top level of a `require`d module (whoever requires it first) | the **app** scope, `ui.ids` | yes |
| while a [component](#componentfn---constructor) function runs (nested elements included) | that **instance's** `ids` table, the second argument of `fn(props, ids)` | no |
| while a [`Repeater` / `ListView` delegate](#repeater--model-delegate-) runs | that **delegate instance's** `ids`, the third argument of `delegate(item, index, ids)` | no |
| later, by a function of an element built in a component instance or delegate (see below) | that instance's or delegate's `ids` | no |
| later, by a timer, watcher or `onFrame` callback set up while an instance or delegate was being built | that instance's or delegate's `ids` | no |
| later, by any other code (functions of app-level elements, timers and watchers set at app level) | the app scope | yes |

**Functions run in their element's scope.** Every element built in a component instance or delegate remembers that
scope, and its functions run in it whenever imlui calls them:

- its bindings (`text = function(self) ... end`);
- its `on*` handlers (from C++ widgets and registered types alike, `on<Name>Changed` included);
- a `Canvas`'s `onPaint`;
- the functions the Lua-side containers call (`model`, `condition`, a `Loader`'s `item`, a `Responsive` class
  function).

So a button inside a component that builds a `Text { id = "row" }` when clicked registers it in that instance's
`ids`, and two instances don't clash.

**Callbacks run in the scope they were set up in.** `ui.setTimeout`, `ui.setInterval`, `ui.watch`, `ui.onFrame` and
`connect` capture the scope that is active when they're called, and run their callback in it, the app scope included.
So do a future's `next`/`catch`/`onProgress` handlers and an async function's coroutine. For example:

- an app-level watcher that a component's handler triggers (by writing the state) builds into `ui.ids`, not into the
  component's `ids`;
- so does an app-level listener of an element that a component's code makes emit (a method that emits right away).

**Scopes don't leak.** The scope is popped however the call ends (a to-be-closed variable), so a handler that raises
can't leave it behind. An async function keeps its scopes to itself: one that awaits while a component it builds is in
its scope doesn't leave that scope active for other code while it waits, gets it back when it resumes, and pops it
when it's cancelled. A plain coroutine (`coroutine.create`, `coroutine.wrap`) does the same: it runs in the scope it
was created in, wherever it is resumed, a scope it yields inside stays with it, and `coroutine.close` pops it from the
coroutine's stack.

**Not covered:** the getter and setter of a `bind(getter, setter)` (they run in whatever scope is active, app level
when imlui calls them), and functions of an app-level element, which run in whatever scope is active (app level
whenever the engine calls them).

So two instances of a component can both declare `id = "field"`: each reaches its own as `ids.field`, and neither
is a free name. A nested component instance has its own `ids`, which the outer one doesn't see. The app-level ids
stay free names everywhere, inside components too. Lookup of a free name is lazy, so a binding can refer to an id
that is declared later in the file. In the editor, the plugin written with the Lua definitions declares the app-level
ids as globals typed like their element ([Editor support](extending.md#editor-support-lua-definitions)), so `title`
isn't an undefined global and `title.text` is a `string`; the ids of a scope are reached through `ids`.

```lua
local LabeledField = component(function(props, ids)
    return Column {
        TextField { id = "field", label = props.label, text = "" },
        Text { text = function() return #ids.field.text .. " characters" end },
    }
end)
```

**Ids are weak.** `ui.ids` and every `ids` table don't keep their elements alive: the tree does (or a variable, a
table, a closure). When an element leaves the tree (a `Loader` showing another item, a delegate the model dropped)
and nothing else references it, it is collected and its id reads `nil`; a binding that still uses it reports the
usual error (`attempt to index a nil value (global 'field')`) in the error overlay. An element registered under an
id is kept until the next frame starts, so a script can build it in one statement and put it in the tree later:

```lua
Text { id = "title", text = "Hello" }  -- nothing but the id refers to it yet
return ApplicationWindow { title }     -- fine: the tree holds it from here on
```

**Duplicates.** An id that a scope already has for another element is reported in the error overlay, for example
`duplicate element id 'name' in the app scope; the first element keeps it`, or `... in component (app:/Form.lua:3)`
/ `... in Repeater delegate (app:/main.lua:12)`, naming where the component or delegate function is defined. The
first element keeps the id. Registering the same element again is not a duplicate, and a load (a hot reload too)
starts without ids.

**Id collisions.** Because free names are looked up in the globals scripts assigned, `ui` itself, `ui.*` and the Lua
globals first, an app-level id such as `"table"`, `"io"`, `"state"`, `"ui"` or the name of a global a script assigned
(`helper = function() ... end`) can't be referenced by name: the name finds the global or the `ui` member instead.
The element constructor reports such an id in the error overlay when the element is created, for example
`element id 'io' collides with Lua global 'io'; it can't be referenced by name — rename it` (or
`... collides with ui member 'ui.state' ...`, `... with the ui table 'ui' ...`, `... with script global 'helper' ...`;
a global assigned after the element was created isn't reported). The element is still created, and `ui.ids.io` still holds it; only
the free name doesn't. Rename the id. (`ui.checkId(id)` runs the same check and returns `false` for such an id.)
Ids in a component or delegate scope aren't free names, so they aren't checked.

**Where an element is.** `rectOf(target)` returns `{ x, y, width, height }`: where the element was laid out on the last
frame rendered, in dp from the window's top-left. `target` is an element, or the id of one in the app scope
(`rectOf("save")`; an element in a component or delegate scope is passed itself, `rectOf(ids.save)`). It returns `nil`
when the element wasn't rendered on that frame (culled out of view, on a hidden page, not in the tree), was only
measured on it (the frame a `Dialog` or another popup opens on, where nothing of it shows yet), isn't visual
(`Timer`, `Repeater`), or isn't an element. An open `Dialog`, an open `ModalNavigationDrawer` or `BottomSheet` and the snackbar aren't
laid out but record where they show: their rect is the popup window, the sheet's content region and the bar while
shown, `nil` when closed.
`rectOf(target, part)` is the rect of a named part instead: the snackbar's `"action"` and `"close"` buttons
(`rectOf(snackbar, "action")`), `nil` while it isn't shown. The rect is the layout's: `offsetX`, `scale` and the other
[visual props](elements.md#common-props) move what is drawn, not it. Called inside a frame (a timer, `onFrame`, a handler),
it is the frame before. It's meant for UI tests and tools, not for every frame; keeping it
available costs the app nothing measurable ([how](architecture.md#layout)). See [Development](development.md#scripted-ui-tests).

### `self.parent`

Every element has a read-only `parent`: the element that lays it out, or `nil` for the root (and for an element no
container took yet). Bindings and handlers reach it through `self`:

```lua
Card { variant = "outlined",
    Text { text = function(self) return "A " .. self.parent.variant .. " card" end } }
```

- The constructor of a container sets it for its children: positional children, and the element props it renders
  (`menu`, `menuBar`, `header`, `content`, `otherwise`, a `Responsive`'s classes). Children are built first, so `parent`
  is set once the container's constructor runs, not while the child's own does. Positional children are taken up to
  the largest positive integer index, as the renderer takes them (not `#t`, whose border in a table with holes is
  Lua's choice: `#{ a, nil, b }` is 1 in Lua 5.5), so a child after a `nil` (an unset variable) gets its parent too.
- **Inline containers are skipped**, as in QML: a child of a `Repeater`, `If`, `Loader` or `Responsive` gets the
  element that lays the container out (the `Column` around the `Repeater`), at any nesting depth. An inline
  container that is the root is its children's parent. `Repeater` delegates and a `Loader`'s or `Responsive`'s
  item get theirs when they're built or shown (at render time). A `ListView` (not inline) is its delegates' parent.
- An element that is a child in several places has the parent that took it last.
- It's a **weak** reference: it never keeps the parent alive.
- It's read-only. `parent = ...` in a constructor is reported and ignored. Assigning it later stores a field that the
  next sync of the element drops (debug builds report it), so it has no lasting effect.

`parent` isn't a field of the element: `rawget(el, "parent")` is `nil`, and it isn't a property the C++ side syncs
(how it's kept: [Element ids and parent links](architecture.md#element-ids-and-parent-links)).

Indices (`currentIndex`, `currentRow`, delegate `index`) are **1-based**.

## Elements

### `element(name) -> constructor`

Returns a constructor for element type `name`. Calling it with a table **turns that table into the element**
(it is not copied): the prelude sets `__type`, gives the table the metatable that all elements of the type share
(for its methods and [`parent`](#selfparent)), sets its children's `parent`, remembers the id scope it's built in and
registers `id`. The table's identity matters because it is the element's ImGui ID and
holds its per-element state. So a table is one element: given to the constructor of another type, it raises (to the same
type's, it is the same element).

```lua
Button { text = "OK", onClicked = function(self) print("clicked", self.text) end }
Button "OK"      -- a non-table argument becomes the first positional value: { "OK" }
```

For a type registered from C++ with `Engine::registerType<T>()`, the constructor also creates the C++ instance
(stored in the table as `__native`, an opaque userdata whose metatable `getmetatable` doesn't return; it lives as
long as the table, even if a script clears the field or copies another element's `__native` into it), and the type's shared metatable makes its methods callable:
`gauge:reset()`. Singleton globals hide their metatable the same way. (`Repeater`, `ListView`, `If`, `Loader` and `Responsive` get the metatable at once and their
instance at their first render.) See [Registering C++ types](extending.md).

**A prop the type doesn't take** does nothing, so a dev build (the build tree's imlui with `IMLUI_DEV_PATHS=ON`) logs a
warning for it, with the line of the constructor's call and the name it most likely meant, when one is close (the same
but for case, or a letter or two off):

```
app:/views/section.lua:85: Text has no prop 'paddingLeft'
app:/views/section.lua:91: Button has no prop 'onClick' (did you mean 'onClicked'?)
```

- **What a type takes:** its declared properties and the `on<Name>Changed` handler of each, its raw properties, signals
  and methods ([Registering C++ types](extending.md#declaring-members), the app's types too), the
  [common props](elements.md#common-props) (`width`, `height` and a `Box` child's `anchor` and `margin*` among them),
  and for a Lua-side container its own (`model`, `delegate` and `key`; `condition` and `otherwise`; `item`; the size
  classes). Positional children and the internal `__*` fields aren't looked at.
- **Only the constructor's table, when it is built.** Fields a script sets on the element later are its own, and so are
  a [component](#componentfn---constructor)'s props (`MyCard { caption = ... }` is the component's table, not an
  element's).
- **A warning, once** per line, type and prop: not an error (no error overlay, a UI test doesn't fail), and the element
  is built as before. A line with `(...tail calls...)` after it is the caller of a function that built the element in
  a tail call (`return Text { ... }`), which hides the line of the call itself.
- **In [UI tests](ui-tests.md) too**, whatever the build: each is logged once per run, in the first test that meets it.
- **A shipped build** (`IMLUI_DEV_PATHS=OFF`, an installed imlui) checks nothing, unless the host sets
  `EngineConfig::unknownPropWarnings`, as one that runs scripts people write (a playground) may. It is a switch of its
  own: the scripts don't get the `debug` library with it.

### `types() -> { name, ... }`

The registered element type names, sorted: every built-in (`Button`, `Column`, ..., `Repeater`, `If`, `Loader`, `Responsive`) and the app's own types.

Built-in constructors (the `BUILTIN` list): `ApplicationWindow`, `Window`, `Dialog`, `BottomSheet`, `Column`, `Row`, `Box`,
`Grid`, `ScrollView`, `Card`, `TabBar`, `Tab`, `Section`, `TopAppBar`, `NavigationItem`,
`NavigationBar`, `NavigationRail`, `NavigationSuite`, `ModalNavigationDrawer`, `MenuBar`, `Menu`, `MenuItem`, `Text`, `Icon`, `Image`, `Link`, `Divider`, `Spacer`, `Rectangle`, `Button`,
`IconButton`, `Checkbox`, `Switch`, `RadioButton`, `RadioGroup`, `Chip`, `SegmentedButton`, `ListItem`, `Slider`,
`SpinBox`, `TextField`, `TextArea`, `ComboBox`, `ProgressBar`, `CircularProgress`, `BusyIndicator`,
`Canvas`, `Timer`, `ImGuiDemo`; a linked feature's (`Plot`: `FEATURES charts`; `DatePicker`, `Calendar`, `TimePicker`:
`FEATURES calendar`; `ColorPicker`: `FEATURES colorpicker`; `Table` and `TreeNode`: `FEATURES table`; `DockSpace`:
`FEATURES docking`; `KeyHints`: `FEATURES keyhints`). `Repeater`, `ListView`, `If`, `Loader` and `Responsive` have
their own constructors ([below](#dynamic-children)). Props and signals are in [Elements](elements.md).

### Property values

| Form | Example | Meaning |
|---|---|---|
| plain | `text = "Hello"` | A constant. If a widget changes it (for example, typing), the new value is stored on the element. |
| binding | `text = function(self) return ... end` | Called on every read, every frame. Widget edits are ignored, because the function owns the value. |
| two-way | `value = bind(s, "volume")` | Reads `s.volume`. Widget edits write `s.volume`. |

Why a widget snaps back under a binding, and the pattern to use instead: [Who owns a value](behavior.md#who-owns-a-value).

A registered C++ type may declare a property that takes a function (a callback, `LuaFunction` in C++): there a
function is the value itself, not a binding, and isn't called on reads. The same holds for method arguments:
`backend:forEach(function(item) ... end)`. Tables passed to C++ (structs, maps, sequences) are read raw, without
their metatables, and enums are passed as their names (`quality = "high"`). See
[Value conversion](extending.md#value-conversion).

### Signals

Signals are `on*` handlers called as `handler(self, ...)`, for example `onClicked(self)`,
`onCheckedChanged(self, checked)`, `onReleased(self, value)`, `onTextChanged(self, text)`, `onAccepted(self, text)` and
`onValueChanged(self, value)`. Errors in handlers are caught and shown in the error overlay. A handler field holds
one function; to listen from several places, [`connect`](#connecttarget-signal-fn---disconnect).

Every visual element also takes the renderer's pointer props ([common props](elements.md#common-props)):
`hovered = false` and `onHoveredChanged(self, hovered)`, `pressed = false` and `onPressedChanged(self, pressed)`
(two-way, opt-in: `pressed = bind(s, "down")` gets the write), and, on a type without an `onClicked` of its own,
`onClicked(self, x, y)` for a click on its rect (x, y in dp from its top-left corner). A press goes to the innermost
element that takes it: a `Button` in a clickable `Card` clicks the button only
([Presses and clicks](elements.md#presses-and-clicks)). `onDropped(self, drop)` and `dragValue` are for
[drag and drop](elements.md#drag-and-drop), of files and text from other programs too. These are Lua handlers only:
`connect` doesn't take them.

```lua
Card { onClicked = function(self, x, y) s.selected = self end, pressed = bind(s, "cardDown"),
       Text { "A clickable card" } }
```

### `connect(target, signal, fn) -> disconnect`

Adds a listener to a signal of a C++ element (built-in or [registered](extending.md#signals)) or a
[singleton](extending.md#singletons): `fn` runs whenever `target` emits `signal`, with the arguments its handler gets
(`fn(self, ...)` on an element, `fn(...)` on a singleton). The signal is one the type declares or a property's
`on<Name>Changed`; anything else raises (`connect: sensor has no signal 'onPaek'`), as does a target that isn't a C++
element or singleton (a Lua-side container, a plain table). Returns a function that disconnects it; calling it again
does nothing.

```lua
local stop = connect(lab, "onTelemetryChanged", function(t) s.cpu = t.cpu end)
connect(saveButton, "onClicked", function(self) log.info("saved") end)
stop() -- that listener no longer runs
```

In the editor, the [Lua definitions](extending.md#editor-support-lua-definitions) type the listener like the handler:
`connect(slider, "onReleased", function(self, value) ... end)` gets `self: Slider` and `value: number`.

- **Order.** The handler field (`onClicked = ...`) first, then the listeners in connect order.
- **During a dispatch.** A listener may disconnect itself or others: a disconnected one that hasn't run yet doesn't.
  One connected during a dispatch runs from the next one on.
- **Errors.** A listener's error goes to the error overlay; the other listeners still run. An error object whose
  `__tostring` raises is reported as `(error object)`.
- **Lifetime.** A connection never keeps its target alive: an element held only by a connection (or by its own
  listener) is collected, and the connection with it. One made inside a [component](#componentfn---constructor)
  instance or delegate (while it is built, or by its elements' handlers) runs in its id scope, like a `watch`, and
  belongs to it: once the instance's elements are collected, the connection goes too. Collection isn't immediate;
  call `disconnect` to stop it at a known time. One made at app level stays until disconnected, and runs at app level
  wherever the target emits from.
- **Hot reload.** Connections belong to the Lua state: a reload starts without them, so the new script connects
  again.

## State and bindings

### `state(init) -> proxy` / `state(name, init) -> proxy`

Creates an observable table. Reads and writes look like a plain table. A write that changes a value (`old ~= new`)
calls the watchers for that key and then the `"*"` watchers. Only top-level keys are observed:
`table.insert(s.items, x)` doesn't notify. Bindings still show the change, because they run every frame.

- **Errors.** Each watcher is called protected, like a [listener](#connecttarget-signal-fn---disconnect): its error
  goes to the error overlay (with a traceback), the other watchers still run, and the write doesn't raise.
- **Writes from a watcher.** A watcher may write the state again. A write of **another** key notifies its watchers
  right away, and then the outer write's remaining watchers run as usual. A write of the **same** key (a watcher that
  clamps the value) supersedes the value being delivered: the nested write notifies every watcher (`"*"` included) of
  the new value, with the superseded one as `old`, and the outer write's remaining watchers aren't called with the
  value the key no longer has. So with `watch(s, "v", clamp)` first, `s.v = 15` leaves `s.v == 10`, and every later
  watcher sees `10` once.
- **`pairs(s)` and `#s`** work, as on the data table: `#s` is its border, the same as `#t` of a plain table (with
  holes, Lua picks one: `#{ a, nil, c }` is 1 in Lua 5.5), like a model's `#model`.
- **Memory.** A write keeps nothing per key once its watchers have run, so keys that come and go (`sel[row] = true`,
  then `nil`) don't grow the state, watched or not.

```lua
local s = state { count = 0, items = {} }
s.count = s.count + 1
```

#### State across a hot reload

A hot reload runs the script in a new Lua state, but its states keep their values: each `state` made while the new
script loads takes the values of its predecessor in the old one. The load is the script's top level and everything it
builds, up to the first frame.

- **Matching.** An unnamed state matches by its place: the n-th unnamed state a script makes while it loads takes the
  values of the n-th one that script made in the last load. The script is the chunk whose code calls `state` (the
  file: `app:/main.lua`, a component's file), so a state added in one file doesn't shift those of another. Adding,
  removing or reordering states in a file shifts the ones after it in that file; give those a **name**:
  `state("settings", { ... })` matches by name within its file, wherever it is made. A second state with the same name
  in the same file starts fresh (a component used several times: leave its state unnamed, it matches by order).
- **What carries over.** Plain data only: booleans, numbers, strings, and tables of those (nested, without a
  metatable or a cycle). A key whose value is anything else (a function, an element, a future, a table with a
  metatable) starts from its initial value, or is gone when the initial values don't have it.
- **The initial values decide the keys.** A key in the new `init` keeps the old value, whatever type the value has
  now: `selected = false` that became an appid is carried. Only when you change the type of the initial value in the
  script (`count = 0` became `count = "0"`) does the key start from the new initial value. A key that was in the old
  `init` and isn't in the new one is dropped. A key the state gained while it ran (`sel[row] = true` on a
  `state()`) carries over. A table value is taken whole: `pos = { x = 0, y = 0, z = 0 }` in the new `init` doesn't
  add `z` to the old `pos`.
- **A state that is a list: put the list in a key.** The rules above apply to a state's own keys, and a list's
  items are keys too: `local todos = state { "a", "b", "c" }` whose `"c"` was removed at runtime (`todos[3] = nil`)
  gets it back from `init` after a reload (a key cleared at runtime starts from its initial value), while items
  added at runtime carry over. A list held in a key, `state { items = { "a", "b", "c" } }`, is a value, and is
  taken whole as it was: removed items stay removed.
- **Not carried.** States made after the load (in a delegate built while rendering, a `Loader`'s component shown
  later, a handler) start fresh, and aren't remembered for the next reload either: the order they come in depends on
  what the user did. Watchers, connections and timers belong to the Lua state and are made again by the new script.
- **Starting fresh.** `reload { fresh = true }` reloads with every state at its initial values, once. So do
  **Ctrl+Shift+R** in a dev build (`EngineConfig::freshReloadHotkey`, which `defaultConfig()` sets only when the
  library's files are a dev variant) and the error overlay's **Reload fresh** button, next to its **Reload** (which
  carries the states over, as a changed file does). `EngineConfig::keepState = false` makes every reload do that (the UI test runner's watch mode does, so each test
  starts from the app's initial state). A reload that fails keeps the running script and its states as they are, and
  a fresh one that fails stays asked for: the next reload (the fix saved) is still fresh.

```lua
local counter = state { count = 0 }                      -- by order: the first unnamed state of this file
local prefs = state("prefs", { dark = true, size = 14 }) -- by name: survives adding states above it
```

**UI state across a hot reload.** What the user did to the UI itself (scrolled a view, opened a tree node, picked a
tab) isn't in a `state`, but a `ScrollView`, `ListView`, `TreeNode` or `TabBar` with an `id` keeps it anyway. The
`id` is what finds the new element's predecessor.

```lua
ScrollView { id = "log", ... }               -- keeps its scroll position
TreeNode { "Files", id = "files", ... }      -- stays open (or closed)
TabBar { id = "pages", ... }                 -- keeps its tab
ScrollView { id = "log", keepUiState = false, ... } -- starts at the top on every reload
```

- **What is kept.** A `ScrollView`'s scroll position, a `ListView`'s (its first item in view and how far past it the
  view's top is; at the end with `followBottom`, it starts at the end anyway), a `TreeNode`'s open state (written back
  to `expanded`) and a `TabBar`'s selected tab (written back to `currentIndex`), each written back as the user's
  change is, with its change signal. Nothing else: other built-in elements keep nothing (an app's C++ element that
  implements `saveUiState` keeps its state with `keepUiState = true`), and docked `Window`s keep their places through
  their `DockSpace`'s own `layout` and `persist`.
- **An `id` is needed.** Without one the element starts fresh: there's nothing to match it by. `keepUiState = false`
  opts an element out; the prop is read when the element is built.
- **Matching.** The new element takes the state of the old one with the same `id` in the same place: the same
  component or delegate scope, found by the component's or delegate's script, the component instance's own `id`, and
  a delegate's item key (or index) and its container's `id`. So each row of a list keeps its own. Two instances of a
  component that have no `id` of their own can't be told apart: the first one built keeps its state, the other
  doesn't (a warning in the log when it set `keepUiState = true`). Give such instances an `id`.
- **When it no longer fits, it's dropped.** An element of another type under the same id (a `ScrollView` that
  became a `ListView`), or a `TabBar` whose tabs' titles changed (added, removed, renamed, reordered), starts fresh.
- **Not carried.** A fresh reload (`reload { fresh = true }`, Ctrl+Shift+R, **Reload fresh**) and
  `EngineConfig::keepState = false` carry no UI state either. Elements built later than the first two frames after
  the reload (a page shown later, a row scrolled into view) start fresh. A reload that fails leaves the running UI
  as it is.
- **`EngineConfig::keepState = false`** turns it off for the whole app, with the `state {}` values. A shipped build
  never reloads, so it never applies there.

### `savedState(file, defaults) -> proxy`

A `state` whose values are kept between runs, in the file `file` of the app's [storage](#storage). Everything a
`state` does works on it: `bind`, `watch`, function props, `raw`, `pairs`.

```lua
ui.app { org = "MyCompany", app = "MyApp" }
local settings = savedState("settings.lua", { dark = false, size = 14, tabs = { "home" } })
...
Switch { checked = bind(settings, "dark") }
```

- **Loading.** The values in the file replace the defaults. Without a file, the defaults. A value whose type isn't
  its default's is the default, with a warning in the log; an integer and a float are both numbers (`14` and
  `14.5`). A key the file has and `defaults` doesn't is kept, in the state and in the file, so an older version of the
  app run after a newer one doesn't lose the newer one's settings. To drop a key, set it to `nil`.
- **The file** is a Lua table of literals, one key a line:

  ```lua
  {
      dark = false,
      size = 14,
      tabs = { "home" },
  }
  ```

  It is read without running any code: only tables, strings, numbers, booleans and `nil`, nested at most 32 deep,
  `--` comments allowed. A file an app wrote by hand in this form (`{ dark = true, size = 16 }`) loads as it is.
  Values that aren't plain data (a function, a table with a metatable or a cycle, `math.huge`) aren't saved; the log
  says so once per key.
- **A malformed file** (or one that holds no table) is copied to `<file>.broken` (`settings.lua.broken`), and the
  state starts from the defaults, with a warning. A file that exists but can't be read leaves the defaults, a warning,
  and no saves in this run, so the file isn't replaced.
- **Saving.** A change is saved 1 second after the last change (a slider that is dragged is saved once it stops), and
  at most 5 seconds after the first change not saved yet. A pending change is also saved when the app quits (after the
  [`onQuit`](#onquitfn---stop) callbacks), when it goes to the [background](#onbackgroundfn-onforegroundfn-onlowmemoryfn---stop)
  (after the `onBackground` callbacks) and before a hot reload. Nothing is written when the text it would write is
  the same as the file's: setting a value it has, or changing one and back, writes nothing. Writes are
  [atomic](#storage). A write that fails is logged, the app goes on, and the next change tries again. In a UI test,
  [`t:quit()`](ui-tests.md#what-an-app-saves-when-it-quits) saves as quitting does.
- **Only top-level writes start the delay**, as only they call watchers: `table.insert(settings.tabs, x)` is saved at
  quit, in the background, or with the next write of a key. Write a new table (`settings.tabs = newTabs`) to have it
  saved at once.
- **Waiting doesn't render.** The delay is a timer: an idle app renders one frame when it comes due, and none before.
- **The same file twice** in one Lua state gives the same state. The second call's `defaults` are ignored.
- **Hot reload.** It keeps its values as a [`state`](#state-across-a-hot-reload) does (matched by its file within the
  script that makes it). Before the reload, a change still waiting is saved, so a fresh reload reads it from the file.
- **Errors.** A `file` that [storage](#storage) refuses, no app named yet, or `defaults` that aren't a plain table
  (a `state` isn't) raise an error at the caller's line.

### `watch(state, key, fn) -> stop`

Calls `fn(new, old, key)` whenever `state[key]` changes. Use `"*"` for any key. Raises an error at the call when
`state` wasn't created by `state()`, `key` is `nil` (or NaN) or `fn` isn't a function. Returns a function that removes
the watcher; calling it again does nothing. A watcher may remove itself
while it runs.

`state` may also be a C++ [singleton](extending.md#singletons), such as [`window`](#the-window): then `key` names a
property, and `fn` runs when the singleton signals its change (`on<Key>Changed`), with the value it had before as
`old`. `"*"` and a name without such a signal raise. `watch(window, "zoom", fn)` is
`connect(window, "onZoomChanged", ...)` with the old value.

A watcher added inside a [component](#componentfn---constructor) instance or a `Repeater`/`ListView` delegate (while
it is built, or by its elements' handlers) runs in its id scope and **belongs to it**, like a
[connection](#connecttarget-signal-fn---disconnect): once the instance's elements are collected, the watcher goes too
(and it doesn't keep them alive). So a delegate that watches a state can be rebuilt any number of times (scrolling,
a changed model) without leaving watchers behind. Collection isn't immediate; call `stop` to end it at a known time.
One added at app level stays until stopped. Nothing is left for a key whose watchers are all gone, so watching keys
that come and go (`watch(selection, item.id, fn)` in a delegate) doesn't grow the state.

```lua
watch(s, "count", function(new, old) log.info("count %d -> %d", old, new) end)
local stop = watch(look, "*", applyTheme)
stop() -- applyTheme no longer runs
```

### `raw(state) -> table`

Returns the underlying (non-proxy) data table, for example for serialization or to pass to `theme()`. For any other
value it returns the value unchanged.

### `bind(t, key)` / `bind(getter, setter)`

Creates a two-way binding object. `t` can be any table: a `state`, or a plain table like `sel.tags` (or any value
that can be indexed). Reads and writes of `t[key]` run protected: an error in them, such as one raised by a table's
`__index` or `__newindex`, is reported in the error overlay and doesn't stop the frame. A `bind` without a source
(`bind(nil, key)`, or a `bind(getter, setter)` without a getter function) reads `nil`, for C++ properties and the
Lua-side containers' props (`model`, `condition`, `item`) alike.

```lua
Switch { checked = bind(s, "wifi") }
Chip   { checked = bind(sel.tags, tag) }               -- plain nested table
Slider { value = bind(function() return s.v * 100 end,  -- getter
                      function(v) s.v = v / 100 end) }  -- setter
```

## Components and `require`

### `component(fn) -> constructor`

Wraps `fn(props, ids)` so that `MyComp { ... }` calls it with the props table (or `{}` if there are none) and a
new `ids` table for that instance. Locals created inside `fn` are per instance, and so are ids: the elements
built while `fn` runs register their ids in `ids`, not as free names (see [Element ids](#element-ids)), so every
instance has its own `ids.field`. `MyComp { id = "x" }` registers the instance's root element as `x` in the scope
that creates the instance (`ui.ids` at app level). A component that raises leaves the scopes as they were: the
next element registers where it would have anyway.

### `require "Name"`

Inside a UI script, `require "Name"` first looks for the file `Name.lua` (then `Name/init.lua`; a folder named
`Name.lua` doesn't count) **in the entry script's folder**
(`app:/` for `app:/main.lua`) and runs it in the UI environment, the way QML files work as components. `a.b` is
`a/b.lua`. Module names are global (one `package.loaded` entry per name), so `require "pages.home"` means
`app:/pages/home.lua` from every script; relative resource names *inside* `pages/home.lua` (`ui.resource`, `Image`,
theme fonts) resolve against `app:/pages/`. Results are cached in `package.loaded` like any `require`. If the
module isn't there, it's looked up in `imlui:/` (in the global environment), and nowhere else: `require` never reads
files from disk or loads DLLs (`package.path` and `package.cpath` are `""`, `package.loadlib` is nil, and only
`package.preload` is searched besides the resources), so a plain Lua library goes into the app's resources too. A
module that isn't found is an error that lists each resource name looked at. Errors and tracebacks name the file as a
resource: `app:/StatCard.lua:3: ...`.

Scripts have Lua's standard libraries, with `require` limited as above. The `debug` library is whole only when the
host asks for it (`EngineConfig::fullDebugLibrary`): `defaultConfig()` does in an app built against imlui's own build
tree with `IMLUI_DEV_PATHS=ON` (a dev build), never against an installed imlui (whose files are compiled without it,
whatever `IMLUI_DEV_PATHS` says) or with `IMLUI_DEV_PATHS=OFF`. Otherwise, as shipped, scripts get `debug.traceback`
alone (as `debug` and as `require "debug"`), so use `debug.traceback` for diagnostics and nothing else from `debug` in
code that ships. A shipped build also loads **text chunks only**: `load`, `loadfile` and `dofile` refuse a precompiled
(binary, `string.dump`) chunk whatever `mode` they're given, since Lua doesn't verify bytecode and a crafted chunk
could get around the restriction (`require` loads text only in every build).

```lua
-- StatCard.lua
return component(function(props, ids)
    return Card { variant = props.variant or "filled", padding = 20,
        Text { id = "title", text = props.title, style = "titleSmall", color = "onSurfaceVariant" },
        Text { text = props.value, style = "headlineMedium",
               color = function() return ids.title.text == "" and "outline" or props.color or "primary" end },
    }
end)

-- main.lua (next to StatCard.lua)
local StatCard = require "StatCard"
StatCard { title = "Frame rate", value = function() return ("%.0f fps"):format(fps()) end }
```

## Resources

Scripts, fonts and data files are **resources**, named `prefix:/path`: `app:/main.lua` and the files next to it
belong to the app, `imlui:/imlui.lua` and `imlui:/fonts/...` to the library. In a dev build `app:/` is the script's
folder on disk. In a shipped app the files can be embedded in the executable or packed into a `.pak` archive next
to it; the names stay the same, and files on disk override packed ones. Names use forward slashes; `.` and `..`
work, but `..` can't leave the prefix, and OS paths (`C:/x`, `/etc/x`) are not resource names.

A relative name is resolved against the folder of the **script that makes the call**: in `app:/pages/home.lua`,
`"icons/x.svg"` is `app:/pages/icons/x.svg` and `"../data.json"` is `app:/data.json`. Full names work anywhere.

| Function | Result |
|---|---|
| `ui.resource.read(name)` | The file's contents as a string, or `nil` and a message when there is no such file. |
| `ui.resource.exists(name)` | `true` when `name` is a file or a folder. For a [system font](theming.md#fonts) (`"system:/fonts/msyh.ttc"`), which isn't one of the app's resources: `true` exactly when a theme that names it loads it in this run (the OS has the file and system fonts are on; they are off in UI tests). |
| `ui.resource.url(name)` | The full, normalized name (`"app:/data.json"`), e.g. to pass on to other code. |

An invalid name (or one that isn't a string) raises an error at the caller.

```lua
local items = parseJson(ui.resource.read("data/items.json"))
if ui.resource.exists("theme.lua") then ... end
```

The script is known when it is loaded, not looked up on the call stack, so tail calls work too:
`return ui.resource.read("x")` and a function defined in `app:/pages/home.lua` and called from elsewhere both resolve
against `app:/pages/`. Only code that doesn't run as a resource script (code using `require("imlui")` directly, or
code loaded from a string) finds the calling script from the caller's chunk name, falls back to the main script, and
raises an error for a relative name in `return ui.resource.read("x")`, where Lua drops the caller's frame: use a full
name, a local, or parentheses (`return (ui.resource.read("x"))`) there.

Every resource a script reads or loads is watched for hot reload when it comes from a folder on disk, and so is
every name it checks with `exists()` or a `require` looks for: creating the file reloads too.

[`Image`](elements.md#image) takes a resource name as its `source`, resolved the same way against the script that
creates the `Image`: `Image { source = "img/logo.png" }`. So do the font names of
[`theme { fonts = ... }`](theming.md#fonts). An image file that changes on disk is decoded again
without a script reload.

## Storage

`ui.storage` keeps the app's own files between runs: settings, a [dock layout](elements.md#saving-the-arrangement),
recent files. They live in one per-user folder the OS gives the app, which the entry script names first, before
any `require`:

```lua
-- main.lua
ui.app { org = "MyCompany", app = "MyApp" }
local settings = require "settings" -- may use ui.storage at its top level
...
return ApplicationWindow { ... }
```

| OS | Folder |
|---|---|
| Windows | `%APPDATA%\MyCompany\MyApp\` (`C:\Users\<user>\AppData\Roaming\...`) |
| macOS | `~/Library/Application Support/MyCompany/MyApp/` |
| Linux and others | `$XDG_DATA_HOME/MyCompany/MyApp/`, by default `~/.local/share/MyCompany/MyApp/` |
| Web | The browser keeps the files (IndexedDB), see [Web](getting-started.md#web-experimental) |

`org` is optional (the folder is then `MyApp` alone); both are plain folder names. The folder is SDL's
[`SDL_GetPrefPath`](https://wiki.libsdl.org/SDL3/SDL_GetPrefPath), created on first use. The host knows no paths:
the script names the app, imlui finds the folder.

| Function | Result |
|---|---|
| `ui.storage.read(name)` | The file's contents (a string, bytes as they are), `nil` when there is no such file, or `nil` and a message when it can't be read. |
| `ui.storage.write(name, bytes)` | Replaces the file's contents with `bytes` (a string): `true`, or `false` and a message. **Atomic**: the bytes go to a temporary file, which is flushed to the disk and renamed over the old one, so a crash or a power cut leaves the old contents or the new ones, never a part. On Windows a program that holds the file (a virus scanner, another instance of the app) is waited for, about 150 ms. |
| `ui.storage.remove(name)` | Deletes the file: `true` (also when there was none), or `false` and a message. |
| `ui.storage.exists(name)` | `true` when the file exists. |
| `ui.storage.list()` | The names of the stored files, sorted, or `nil` and a message. |
| `ui.storage.folder()` | The folder as an OS path, to show the user (where a file went), or `nil` and a message. |

For settings, [`savedState`](#savedstatefile-defaults---proxy) reads a file into a state and saves it when it
changes, and [`ApplicationWindow { persist = true }`](elements.md#applicationwindow) remembers the window. Files of
the app's own go through these functions:

```lua
local recent = ui.storage.read("recent.txt") or ""
...
ui.storage.write("recent.txt", recent .. path .. "\n")
```

**Names** are plain file names in that folder: `"settings.lua"`, `"recent.json"`, `"layout v2.lua"`. No folders and
nothing that leaves the folder or that a file system of one of the OSes refuses or reads differently, so a name that
works on one OS works on all: a name is refused when it is empty, `.` or `..`; has a `/`, `\`, `:` (a drive or an
alternate stream on Windows), `*`, `?`, `"`, `<`, `>`, `|` or a control character; starts or ends with a space, or
ends with a `.`; is a device name Windows reserves (`CON`, `PRN`, `AUX`, `NUL`, `COM0`-`COM9`, `LPT0`-`LPT9`, with
any extension); isn't valid UTF-8; is longer than 200 bytes; or ends with `.imlui-tmp` (the temporary files: one a crash leaves behind is
deleted by a later run, once it is an hour old). Names
are case-insensitive on Windows and (by default) macOS, case-sensitive on Linux: don't use two that differ only in
case.

**Errors.** A refused name, a non-string name or contents, or a call while no app is named raises an error at the
caller's line (`main.lua:12: ui.storage.write: the name "a/b" has a '/': it must be a plain file name, without folders`). What the disk does (a file that
can't be read, a full disk) is a result, `nil`/`false` and a message, never an error.

**`ui.app { org, app }`** names the app, and `ui.storage` works from the next line on: in the entry script's top
level, in every module it requires, in handlers, components, bindings, a `DockSpace`'s `persist`. Call it first in
the entry script. A bad `org` or `app` raises an error there. `ApplicationWindow { org = ..., app = ... }` is a
shorthand for it, which takes effect only when the window is made (after the script's top level and the window's
children's tables ran), enough for an app that uses storage only in handlers or `persist`. Naming the app twice in
one load (`ui.app` twice, or `ui.app` and the window) must give the same names, else it raises an error at the second
one (`ApplicationWindow { app = "B" } doesn't match the app already named { app = "A" } (by ui.app)`). Each load (a hot
reload too, and a failed one leaves the running script's) starts with no app named.

**imlui's own files** in the folder start with `imlui-`: `imlui-window.lua` (`ApplicationWindow { persist = true }`).
Don't give an app's files such names.

**Tests and CI.** The environment variable `IMLUI_STORAGE_DIR=<dir>` (`EngineConfig::storageDir`) puts the files in
`<dir>` instead, whatever `org` and `app` say (`app` is still required): a test runs with fresh, throwaway storage,
and never touches the user's.

The native side is `require "imlui.storage"` (`setApp`, `problem`, `read`, `write`, `remove`, `exists`, `list`,
`folder`, and `decode`, `maxDepth`: the reader of `savedState`'s files), which the prelude wraps; scripts use
`ui.storage`.

## Dynamic children

`Repeater`, `If`, `Loader` and [`Responsive`](#responsive--compact-medium-expanded-large-extralarge-) are **inline**: their children are laid out as if they were direct children of the
parent. A `Repeater` in a `Row` flows horizontally, and in a `Column` it stacks vertically. `visible = false` on
one of them hides all of its children.

These containers and `ListView` take a table of props: anything else raises an error at the call
(`Repeater: a table of props expected, got string`). So do a `Repeater`'s or `ListView`'s `model` that is no model (a
string, a boolean, a userdata that isn't a [C++ list model](#c-list-models): `Repeater: model must be a list, a count,
a function or a list model, got string`) and a `delegate` that isn't a function (a `Repeater` needs one, a `ListView`
without one shows its own children). A `model` function or `bind` that gives something else raises when it is read.

### `Repeater { model, delegate }`

| Prop | Type | Meaning |
|---|---|---|
| `model` | list, [C++ list model](#c-list-models), number, function or `bind` | Items. A number `n` means items `1..n` (a fraction rounds down); a count that is NaN, negative or infinite raises, like a model without a length (`Repeater: a model count must be a number >= 0 ...`; a `ListView` caps an infinite one at its `maxItems` and reports it). |
| `delegate` | `function(item, index, ids) -> element` | Builds the element for one item. `ids` is the delegate instance's own [id scope](#element-ids). |
| `key` | `function(item, index) -> key` | *Optional.* Identifies an item: delegates are kept by key instead of per index (below). A list model's own keys are used without one. |

Delegate instances are **cached per index**. They are rebuilt only when the item at that index changes
(`~=` comparison), so per-delegate state survives frames. Extra cached entries are dropped when the model shrinks.
A delegate that returns `nil` shows nothing for its item (the item's entry in the child list is `false`).
Each instance's ids go to its own `ids` (a new table per instance), so every row can declare `id = "name"`. The
delegates' [`parent`](#selfparent) is the element the `Repeater` is in.

All of a `Repeater`'s delegates exist once it has rendered: its first frame builds them all (a long list that should
build only what is in view is a [`ListView`](elements.md#listview)).

**Garbage collection while building.** While one call builds 64 delegates or more, the garbage collector is paused from the 64th on (`collectgarbage("isrunning")` is false in the delegate), since nearly all
it allocates stays alive, and it resumes when the call returns, or a delegate raises, or the heap has doubled (and
grown by 256 MiB) since the pause began. A collector the script stopped itself stays stopped. The engine's load of the
main script does the same from the 64th element the script builds at its top level, until the script returns.

**Keys.** A `model` function that builds new item tables on every call (`map`, a query result) would rebuild every
delegate on every call, and the delegates would lose their state (focus, a text being edited, a scroll position). Give
the items a `key` (any value but `nil` or NaN; those fall back to the item itself, and items that are NaN themselves
share one stand-in key): a delegate is then kept while an
item with its key is in the model, also when it moves to another index (a sort, an insertion above it), and dropped
when its key goes away. Items with the same key get one delegate each, in order. A kept delegate **keeps the `item`
and `index` it was built with**: the delegate function isn't called again, so make the key change with whatever the
delegate shows from the item (`key = function(t) return t.id .. ":" .. t.title end`), or have it read changing data
through a binding (a `state{}` looked up by the key) instead of from the item table. A key depends only on its item and
index: over a Lua table, `key` is asked again only for an index whose item isn't the one it had at the last call, so
change an item's key by replacing the item, not by editing its table in place (as with a
[`ListView`](elements.md#listview)). Where its item is now is
[`delegateIndex(ids)`](#delegateindexids---integer), which follows the model; read it in a binding or a handler, not
the `index` argument, when the row needs its place (a selection by index, an odd row's color). A keyed rebuild during which a
delegate raises changes nothing: the `Repeater` keeps showing the delegates it had (the ones built before the error are
let go), and the next frame tries the rebuild again.

**Enter and exit.** With `enter` or `exit` (the `Repeater`'s, given to each row that doesn't set its own, or a row's),
a row the model adds enters and a row it drops exits in its place. Without a `key`, rows are by index: a delegate
rebuilt at an index (its item changed) replaces the old one without an exit or the `Repeater`'s `enter`, and only the
rows past the model's new end exit. With a `key`, a row exits when its key goes. See
[Enter and exit](elements.md#enter-and-exit).

```lua
Repeater { model = people, delegate = function(person, i, ids)
    return Row {
        TextField { id = "name", text = person.name },
        Button { text = "Save", onClicked = function() person.name = ids.name.text end },
    }
end }
```

```lua
Row { spacing = 8,
    Repeater { model = { "lua", "cpp" }, delegate = function(tag, i)
        return Chip { text = tag, checked = bind(sel.tags, tag) }
    end },
}
```

### `delegateIndex(ids) -> integer`

Where the item of a delegate is in the model now, 1-based: `ids` is the delegate's id scope, its third argument. A
delegate kept by its [key](#repeater--model-delegate-) while rows are inserted or removed before it (in a `Repeater` or
a `ListView`) keeps the `index` it was built with, a plain number; `delegateIndex(ids)` follows the model. It is the
index the container last placed the delegate at: set when it is built, and each time the container places it (a
`Repeater` when its model changes, a `ListView` for the delegates it shows). `nil` for a table that isn't a delegate's
`ids`; another value raises.

```lua
ListView { model = function() return s.files end, key = function(f) return f.path end,
    delegate = function(file, _, ids)
        return ListItem { file.path, selected = function() return s.current == delegateIndex(ids) end } end }
```

### C++ list models

Rows that live in C++ come as a **list model** (`imlui::ListModel`, usually a `VectorModel<T>`: see
[List models](extending.md#list-models)): a property of a singleton (`backend.logs`), a method's result
(`backend:query("...")`, `view:rows()` on an element) or a singleton of its own (`logs`). Give it to a `Repeater` or `ListView` as its `model`,
directly or from a function:

```lua
ListView { height = 400, model = backend.logs,
    delegate = function(line) return ListItem { line.text, supportingText = line.level } end }
Text { text = function() return #backend.logs .. " lines" end }
```

In the editor, the delegate's `item` is `any` unless typed where it is written: `---@type Delegate<LogLine>` on the
line above `delegate = ...` makes `line` a `LogLine` (LuaLS doesn't infer it from the model; see
[Editor support](extending.md#editor-support-lua-definitions)).

Scripts read it like a list (`model[i] = v` raises an error; a model the C++ side made writable takes
`model:set(i, v)`):

| Lua | |
|---|---|
| `model[i]` | Row `i` (1-based) as its Lua value (a struct is a table), `nil` out of range. A row is converted when it is first read; an unchanged row is the same table again while something (a delegate) holds it, and a changed row a new one. |
| `#model`, `model:count()` | The number of rows, without converting any. |
| `ipairs(model)` | The rows in order. |
| `model:key(i)`, `model:hasKeys()` | Row `i`'s key (an integer or a string; `nil` without keys); whether the model has keys. |
| `model:revision()` | A number that changes with every change of the model (`-1` once the model was destroyed). |
| `model:set(i, v)` | Replaces row `i` (1-based, `1..#model`) with `v`, converted to the row type like a method argument (a struct from a table), when the C++ side allows writes (`VectorModel::setScriptWritable(true)`); else, for an index out of range, a value that doesn't convert or a destroyed model, it raises. It notifies like a C++ edit (`onRowsChanged`, the row's delegate rebuilt); a value equal to the row changes nothing. `model[i]` reads the converted row back, a new table. |

The same model is the same value every time (`rawequal(backend.logs, backend.logs)`). Changes come from C++, row by
row; each one renders a frame, so bindings that read the model (`#backend.logs`) follow. A model that was destroyed (its
element was collected, its owner deleted) reads as empty, and a model of a singleton is read fresh by the script that
a hot reload loads. What the containers do with one:

- Only the rows they show are converted: a `ListView` of a hundred thousand rows converts the dozen in view.
- While the model doesn't change, a frame reads none of its rows or keys.
- A delegate is rebuilt when its row changed, with or without keys.
- With **keys** (the model's, or a `key` function, which overrides them), delegates follow their rows: an insertion at
  the top builds one delegate, a removal, move or sort none. Without keys, delegates are kept **per index** as for a
  Lua list: an insertion at the top rebuilds the delegate of every index whose row moved (in a `ListView`, of the
  ones built).
- A `ListView`'s measured item heights follow their rows, keys or not: an insertion above the view leaves every row
  with its own height (see [ListView](elements.md#listview)).

**Signals.** Each change is a signal to [`connect`](#connecttarget-signal-fn---disconnect) to, called right after the
change with 1-based indices, like a singleton's listeners (no `self`):

| Signal | After |
|---|---|
| `onRowsInserted(first, count)` | rows `first .. first + count - 1` were inserted |
| `onRowsRemoved(first, count)` | the `count` rows from `first` were removed (`first` is where they were) |
| `onRowsChanged(first, count)` | rows `first .. first + count - 1` have new contents (a C++ edit or `model:set`) |
| `onRowsMoved(first, count, destination)` | the `count` rows at `first` moved, unchanged, to start at `destination` (an index after the move) |
| `onRowsRemapped()` | every row was replaced: a sort, a refreshed query (`replace`) |
| `onReset()` | anything changed |

```lua
connect(backend.logs, "onRowsInserted", function(first, count)
    s.unread = s.unread + count
end)
```

A listener may read and edit the model (an edit it makes is signalled in turn, after the notifications of the change
being signalled: every listener hears them in the order the changes happened; listeners that edit it again on every
change, without an end, are stopped after 1000 rounds with a script error). The connections hold the model's Lua
value, so `connect(backend:query("..."), ...)` keeps a model that Lua owns alive until it is disconnected; one made in
a component instance or delegate, only while that lives (a page rebuilt again and again leaves no model behind). For
"scroll to the end as rows come", a `ListView`'s `followBottom` needs no signal.

### `ListView`

A scrolling `Repeater`: a `ScrollView` whose children come from `model`/`delegate`. It isn't inline. Without
`delegate`, its array children are used. Its delegates get `ids` like a `Repeater`'s, and the `ListView` is
their `parent`. It takes all `ScrollView` props (`height`, `width`, `padding`, `color`,
`rounding`, `border`, `spacing`, `align`), `itemHeight` (dp) for items that are all the same height, and `cacheSize`
(256): how many built delegates it keeps, at most max(`cacheSize`, 4 x the items shown).

A `ListView` is **virtualized**: it builds and renders only the delegates of the items in view and a margin around
it, so a model of a hundred thousand items costs about what the dozen on screen do. A delegate is built when its
item first comes near the view (its ids, timers and other side effects start then), and kept while the cache holds
it; see [ListView](elements.md#listview) for the cache, the item heights and what navigation reaches.

```lua
ListView { height = 240, model = function() return todo.items end,
    delegate = function(item, index) return ListItem { text = item } end }
```

It takes `key` like a `Repeater`:

```lua
ListView { height = 240, model = function() return db.query("select id, title from notes") end,
    key = function(row) return row.id .. ":" .. row.title end,
    delegate = function(row) return ListItem { text = row.title } end }
```

Scrolling from a script (see [Scrolling a ListView from a script](elements.md#scrolling-a-listview-from-a-script)):

- `followBottom = true` keeps the view at the end while it is there, as items are appended (a Lua list or a C++
  model): a log or a chat. Scrolling up stops it, scrolling back to the end resumes it.
- `list:positionViewAtIndex(index, mode)` scrolls item `index` (1-based, clamped to the model) to `"beginning"`
  (default), `"center"`, `"end"` or `"contain"` (the least scroll that shows it), also an item whose delegate was
  never built: it scrolls by the known heights and corrects over the next frames as the items there are measured.
  `list:scrollToBottom()` reaches the end the same way. They work before the first render.
- `list.firstVisibleIndex` (read-only) is the first item in view, with `onFirstVisibleIndexChanged(self, index)`.
- By position, like any `ScrollView` (see [Scrolling a ScrollView from a script](elements.md#scrolling-a-scrollview-from-a-script)):
  the two-way `contentX` / `contentY` (dp; `bind(s, "y")` follows the scroll, setting it scrolls there),
  `view:scrollTo(x, y)` (`nil` keeps an axis), `view:scrollToTop()`; clamped to the range,
  they stop a fling, and the last of them and `positionViewAtIndex` wins.
- Without `delegate`, `followBottom` and `positionViewAtIndex` work on its own children (the visible ones, an inline
  container's spliced in, counted from 1); `firstVisibleIndex` stays 0.

```lua
ListView { id = "chat", height = 400, followBottom = true, model = backend.messages,
    delegate = function(m) return ListItem { m.text, supportingText = m.author } end }
Button { "Oldest", onClicked = function() chat:scrollToTop() end }
Button { "Unread", onClicked = function() chat:positionViewAtIndex(s.firstUnread, "center") end }
```

### `If { condition, ...children, otherwise = element }`

Shows its array children while `condition` (a value, function or `bind`) is truthy. Otherwise it shows the single
element `otherwise`, if one is given.

```lua
If { condition = function() return s.loggedIn end,
     Text { text = "Welcome back" },
     otherwise = Button { text = "Log in", onClicked = login } }
```

Its `enter`, `exit`, `transition` and `enterOnStart` apply to its children and `otherwise` (each that doesn't set its
own, while the `If` shows it): the children enter when the condition turns true and exit in their place when it turns
false (and `otherwise` the other way round). See [Enter and exit](elements.md#enter-and-exit).

### `Loader { item }`

Shows exactly one element: `item`, or the result of calling `item`. Useful for page switching. An `item` function
runs in the [id scope](#element-ids) the `Loader` was built in, so elements it builds lazily inside a component
register their ids in that instance's `ids`.

```lua
Loader { item = function() return pages[nav.page] end }
```

When the item changes, the old one is **dropped**: a `Timer` in it stops on the next frame unless something else
still references it (here `pages` does, so a timer on another page keeps ticking). A `Repeater` or `ListView`
drops the delegates it rebuilds or removes the same way. See the [`Timer` element](elements.md#timer).
A `Loader` that isn't shown (inside an `If` whose condition is false) doesn't call `item`, so it keeps the item it
showed last, alive, until it is shown again; to free a page while it's hidden, let `item` return `nil` for it.

With `enter` and `exit` (its own, applied to each item that doesn't set them while it shows the item, or the item's),
the old item exits in its slot, before the new one, which enters meanwhile; it is dropped once its exit ends. An item
replaced on the call right after the one that showed it is dropped without an exit, and the new one doesn't play the
`Loader`'s `enter`: an `item` function that builds a new element on every call doesn't animate, so give `exit` a
stable item. See [Enter and exit](elements.md#enter-and-exit).

## The window

`window` (also `ui.window`) is the app window: its size, zoom and state, and what can be done to it. Read and write
its properties like a table's fields, and call its methods with `:`.

| Property | Description |
|---|---|
| `width`, `height` | The window's size in dp, as the layout measures it: pixels / `dpiScale()`, so zooming in makes it smaller. The last rendered frame's size (0 while the script first loads, before the window opens; read it in a function prop or a handler). Writing resizes the native window. A value that isn't a finite positive number is ignored; one above 100000 is clamped to it. Writing one leaves the other as it is. |
| `zoom` | The user zoom, 1 = 100 % (see [Scaling and zoom](#scaling-and-zoom)). Clamped to 0.5..3; `nil` sets 1. |
| `maximized` | Whether the window is maximized (to the monitor's work area). While fullscreen: whether it was maximized before, which leaving fullscreen returns to. `true` maximizes it, `false` restores it to its normal size. |
| `fullscreen` | Whether the window fills its monitor (borderless, at the desktop's resolution: no mode change: an ordinary window over the whole monitor, the taskbar included, so going in and out only resizes it). The monitor is the one the window is on. `false` puts it back as it was (its place, its size, maximized or not). On Windows the window is exactly the monitor's size: with OpenGL a graphics driver may treat a window that covers the screen as exclusive fullscreen (a flash on Alt+Tab), with Direct3D 12, the default, that doesn't happen. In fullscreen a window without a title bar has no drag areas and no resize edges. |
| `focused` | Read-only. Whether the window has the keyboard focus (it is the active window). |
| `normalWidth`, `normalHeight` | Read-only. The size a restore returns to: the window's size on the last frame it was neither maximized, minimized nor fullscreen, in dp at 100 % zoom, the units of the root `ApplicationWindow`'s `width`/`height` (integers). To open at the same size next time, use [`ApplicationWindow { persist = true }`](elements.md#applicationwindow). |

| Method | Description |
|---|---|
| `window:minimize()` | Minimizes the window. |
| `window:restore()` | Restores it from maximized or minimized to its normal size. |
| `window:close()` | Closes it as the OS's close button does: the frame loop ends and the app quits. |
| `window:zoomBy(steps)` | Zooms `steps` presets in, or out when negative: 50, 67, 75, 80, 90, 100, 110, 125, 150, 175, 200, 250 and 300 %. |

Writing a read-only property raises `window.focused is read-only`; reading or writing a name the window doesn't have
raises too (`window has no property or method 'size'`). A method needs the `:`: `window.close()`, or `window.close`
passed as a handler, raises `method called without its object`. Write `onActivated = function() window:close() end`.

**When a write takes effect.** After the current frame, so a click handler doesn't resize the window under the frame
it runs in; a new zoom applies at the start of the next frame. Several writes in one handler are one change:
`window.width = 800; window.height = 600` is one resize, and `window.zoom = 2; window.width = 800` makes the window
800 dp wide at 200 %. `close()` doesn't wait.

**Reading after a write** gives what was written, until the frame ends and the window has it; then it gives what the
window has. So the window behaves like a variable in a handler: `window.maximized = not window.maximized` twice leaves
it as it was (nothing happens), and a [two-way bind](#bindt-key--bindgetter-setter) reads back the value it wrote, so a
slider doesn't jump back for a frame. A write the OS doesn't follow (a size larger than the screen) reads as the window
is once the frame is over.

**Changes.** Each property has its `on<Name>Changed(value)` signal: set `window.onZoomChanged = fn`, or add listeners
with [`connect(window, "onMaximizedChanged", fn)`](#connecttarget-signal-fn---disconnect) and
[`watch(window, "width", fn)`](#watchstate-key-fn---stop) (`fn(new, old, key)`). They run at the start of the frame
after the change, once per change, whoever made it: a write, the user dragging an edge or pressing Win+Up, another
window taking the focus. Not for a write the window doesn't follow. The window is checked only when a frame renders:
nothing runs while the app is idle. Bindings are re-evaluated on every rendered frame, and window events render
frames, so a function prop that reads `window` follows it anyway:

```lua
IconButton { icon = function() return window.maximized and "filter_none" or "crop_square" end,
             onClicked = function() window.maximized = not window.maximized end }
Shortcut { "F11", scope = "app", onActivated = function() window.fullscreen = not window.fullscreen end }
Slider { value = bind(window, "zoom"), min = 0.5, max = 2, stepSize = 0.1 }
connect(window, "onFocusedChanged", function(focused) s.paused = not focused end)
```

**Without a window** (the [test harness](ui-tests.md)) `width` and `height` are the display's, and writing them
resizes the display from the next frame on; the zoom applies at once. `maximized`, `fullscreen`, `minimize()`,
`restore()` and `close()` do nothing: the window reads as not maximized, not fullscreen and focused. In a
[terminal](terminal.md) the zoom stays 1.

`window` is one of imlui's names: an app that registers a singleton of its own called `window` gets its own for the
bare name, and `ui.window` stays imlui's ([Names](#names)). A local or a global a script assigns hides it the same way.

## Window size and adaptive layouts

The UI can adapt to the window with **window size classes**, picked by the window width in dp:

| Class | Width |
|---|---|
| `"compact"` | < 600dp (phones) |
| `"medium"` | 600–839dp (tablets in portrait, foldables) |
| `"expanded"` | 840–1199dp |
| `"large"` | 1200–1599dp |
| `"extraLarge"` | ≥ 1600dp |

| Function | Description |
|---|---|
| `sizeClass() -> name` | The size class of [`window.width`](#the-window). |
| `safeArea() -> { top, right, bottom, left }` | The [safe area](elements.md#the-safe-area)'s insets in dp, this frame's: how far a phone's status bar, navigation or gesture bar and display cutout reach into the window. All `0` on a desktop. The `ApplicationWindow` already keeps its content inside (unless `safeArea = false`), so an app reads it only to draw under the bars itself. |
| `keyboardInset() -> dp` | How high a phone's [on-screen keyboard](elements.md#the-on-screen-keyboard) reaches over the window's bottom edge, in dp, this frame: `0` while it is down, and on a desktop. The content already lays out above it (the bottom of the work rect is the keyboard's top), and the field being typed in is scrolled into view, so an app reads it only to place something of its own. `safeArea()` leaves the keyboard out. |
| `sizeClassFor(w) -> name` | The size class of any width in dp. |
| `pickSizeClass(t, class) -> value` | `t[class]`, else the value for the nearest smaller class that `t` has, else the smallest one it has. `false` counts as a value. `Responsive` uses it. |
| `SIZE_CLASSES` | `{ "compact", "medium", "expanded", "large", "extraLarge" }`. |

Bindings are re-evaluated on every rendered frame, and resizing the window renders frames, so function props that
read `sizeClass()` or `window.width` adapt by themselves:

```lua
local function compact() return sizeClass() == "compact" end
ScrollView { padding = function() return compact() and 16 or 24 end, ... }
Grid { columns = function() return compact() and 1 or 2 end, ... }
TopAppBar { navigationIcon = function() return compact() and "menu" or "" end, ... }
```

### Window controls

An app that draws its own title bar ([`ApplicationWindow { titleBar = false }`](elements.md#applicationwindow), a
[`TitleBar`](elements.md#titlebar), or elements with [`windowDrag = true`](elements.md#common-props)) has its caption
buttons do what the [`window`](#the-window) object does: `window:minimize()`, `window.maximized = not
window.maximized` (maximize, or restore while maximized) and `window:close()`. A caption draws its glyphs dimmed while
`window.focused` is false. They follow the window also when the user maximizes with a double click on a drag area,
Win+Up or the task bar. No key goes fullscreen by default: bind one with a [`Shortcut`](elements.md#shortcut), as in
the example above.

### `Responsive { compact, medium, expanded, large, extraLarge }`

An inline container (like `Loader`) that shows the element given for the current size class. A class that isn't
given falls back to the nearest smaller class that is, or else to the smallest one given. `false` shows nothing.
Build each element once, as below: switching classes then keeps their state, scroll positions included (a
`ScrollView` restores its offset when it's rendered in another place). A class may also be a function `fn(self)` returning the element,
called whenever the `Responsive` renders, in the [id scope](#element-ids) the `Responsive` was built in. A `bind` isn't
a class: it is reported (`Responsive: a size class takes an element, false or a function, not a bind`) and shows
nothing; read the state in a function instead.

```lua
Row { align = "start", spacing = 0,
    Responsive {
        compact = false,                                     -- no side navigation on phones
        medium = NavigationRail { header = menuButton, destinations },
        expanded = ScrollView { width = 296, destinations }, -- also used for large and extraLarge
    },
    content,
}
```

For the common case, navigation that is a bottom bar on phones and a rail (or a permanent drawer) on wider windows
around one page, [`NavigationSuite`](elements.md#navigationsuite) does it in one element, safe area included:
`Responsive` is for the layouts it doesn't cover.

## Platform

The OS the app runs on. A build targets one OS, so it never changes while the app runs. Read it **while you build
the UI**, with a plain `if` or `byPlatform`, not in a binding or an `If`: those re-check every frame for a value that
can't change, and build the elements of every platform.

| Name | Description |
|---|---|
| `platform` | `"windows"`, `"macos"`, `"linux"`, `"android"`, `"ios"`, `"web"` (a browser), or `"unknown"`. A plain field: the UI test runner's `--platform macos` sets it before the app loads ([UI tests](ui-tests.md)), and a test may set it before building a UI of its own. |
| `inTerminal` | `true` when the app runs in a [terminal](terminal.md), `false` in a window: an app made for both can lay itself out for the one it is in. It starts as what the renderer shows the app in, which `keyLabel()` and the key hints follow too, also in a UI test run with `--backend tui`. A plain field: a script that sets it changes only what reads it. |
| `PLATFORMS` | Each platform's group: `desktop` (windows, macos, linux) or `mobile` (android, ios). `web` is in `mobile` in a phone's or a tablet's browser, else in neither (its group is `web`). |
| `isPlatform(...) -> bool` | Whether `platform` is one of the names given, or in one of the groups (`"desktop"`, `"mobile"`). |
| `byPlatform(t) -> value` | `t[platform]`, else `t[group]` (`desktop`, `mobile`), else `t.default`, else `nil`. `false` counts as a value. The value is returned as it is: a function stays a function, so it can be a binding. |

`isPlatform` and `byPlatform` raise for a name they don't know (`widows`), at the caller's line. Use it for
**behaviour and conventions**: shortcut keys, where the menu goes, dialogs. Not for looks: what should look different
belongs in the [theme](theming.md).

```lua
local saveKey = byPlatform { macos = "Cmd+S", default = "Ctrl+S" }

Column {
    byPlatform { windows = MenuBar { ... }, linux = MenuBar { ... } }, -- nil on macOS: no child
    Shortcut { saveKey, hint = "Save", onActivated = save },
    Button { text = "Save", tooltip = keyLabel(saveKey), onClicked = save },
    padding = byPlatform { mobile = 16, default = 8 },
}
```

A `nil` or `false` among the children is skipped. Lua builds every argument before the call, so the elements for the
other platforms in a `byPlatform` table are built too (and dropped). For a large subtree, use `isPlatform` so the
other side isn't built:

```lua
isPlatform("windows", "linux") and BigMenuBar { ... } or nil
```

## Command line

The program's arguments, for the script: a page to open, a file to show, a mode for a tool. imlui takes its own out
first (the script's path, `--lua-defs`, `--screenshot`, `--screenshot-after`, `--backend`: [Command line](getting-started.md#command-line));
**everything after `--`** is the script's, imlui's option names included.

| Name | Description |
|---|---|
| `args` | The arguments, a list of strings in UTF-8 (Windows' UTF-16 command line converted), in order. Empty when the app was started without any, on Android, iOS and in a browser (no URL query). A plain field, like `platform`: a test sets it. |
| `option(name, default?) -> value` | Option `name` (without the dashes) in `args`: `"value"` for `--name=value`, or for `--name value` when the next argument doesn't start with `-`; `true` for `--name` alone; `default` (`nil`) when it isn't there. The first one given wins. Raises for a missing or empty `name`. |
| `absolutePath(path) -> string` | `path` made absolute, from the folder the program was started in, with `.` and `..` resolved and the system's separators; an absolute path only gets the latter two. The file needn't exist. Raises for something that isn't a string and, on Windows, for text that isn't UTF-8 (elsewhere file names are bytes). |

```lua
-- my_app --page lists --dark notes.txt     (a dev run: my_app.exe main.lua --page lists ...)
local page = option("page", "home")          -- "lists"
if option("dark") then theme { dark = true } end
local file = args[#args]                     -- "notes.txt"
if file then file = absolutePath(file) end   -- "C:\\Users\\me\\notes.txt"
```

A file named on the command line is mostly relative to the folder the user is in, while
[`readFile`](#file-dialogs-and-the-users-files) and [`Video`](elements.md#video) take absolute paths:
`absolutePath` makes one of the other. The folder is the one at the start, whatever changes the process's later (a file
dialog may). A URL is no path: look for `://` first when an argument may be one. On Android and in a browser there are
no arguments and the folder is `/`.

## Screenshots

`screenshot(path) -> future` saves the window's **next presented frame** as a PNG at `path` (UTF-8), what the GPU
drew, in physical pixels (a window of 480 x 360 dp at 150 % is 720 x 540), without the OS's title bar and frame. The
future is done with `path` once the file is written (replaced atomically), and fails with why not: no renderer that
can read its frames back, a folder that doesn't exist. It asks for a frame, so it works while the UI is idle; a call
while the script first loads waits for the window to open; a second call before a frame was shown replaces the
first, whose future then never settles. Inside a component instance it waits only while the instance lives (it polls
with `onFrame`). Both renderers read their frames back (SDL_GPU with a copy of the frame, OpenGL with `glReadPixels`);
it is tested on the desktop (Direct3D 12, Vulkan, OpenGL). On a phone or in a browser the path must be one the app
may write, and the file stays there (a browser's is in its in-memory file system).

```lua
Button { text = "Save a screenshot", onClicked = function()
    screenshot("shot.png"):next(function(path) snackbar("Saved " .. path) end,
                                function(err) snackbar("No screenshot: " .. err) end)
end }
```

To capture a page from a tool or a build step, use the command line instead: `my_app --screenshot page.png` saves the
window once the UI has settled and exits ([Command line](getting-started.md#command-line)). The
[UI tests](ui-tests.md#screenshots)' `snapshot()` renders off-screen with a CPU rasterizer, the same on every
machine; `screenshot()` is the real window, as the GPU drew it.

## Permissions

What the app may use that the user grants: the camera, the microphone and the like. The app declares them when it is
built, in its `src/CMakeLists.txt` (`imlui_add_app(<target> ... PERMISSIONS camera photos)`: on Android they go into
the manifest), and checks and asks for them while it runs, with the same Lua on a desktop and on a phone.

| Function | Description |
|---|---|
| `permission(name) -> status` | Where the permission is: `"granted"`; `"prompt"` (not granted, `requestPermission` shows the system's dialog); `"denied"` (refused, the app may ask again); `"blocked"` (refused for good, or by a system setting: only the settings grant it); `"limited"` (partly: approximate location only, or only the photos the user picked). Cached per name, so a binding may read it every frame; the cache goes when the app comes back to the foreground (the user may have changed it in the settings) and when a dialog closes. |
| `requestPermission(name) -> future` | Asks the user with the system's dialog and returns a [future](#async) of the new status. One dialog at a time: requests queue, and wait while the app is in the background. A permission granted or blocked already settles at once, without a dialog. On a desktop it settles at once with `permission(name)`. A dialog Android loses (its result never comes) doesn't hold the queue: the request settles with the status as it is when the app comes back to the foreground, or when the next request comes. |
| `openAppSettings(name?) -> bool` | Opens the system settings where the user grants what is blocked: on Android the app's page; on Windows the privacy page for `name` (camera, microphone, location, contacts; notifications' page; the privacy overview for the others and without a name). `false` where there is none (macOS, Linux, for now). |

The names: `camera`, `microphone`, `location`, `photos`, `contacts`, `bluetooth`, `internet`, a linked
[feature](#optional-features)'s own (`notifications`, with `FEATURES notifications`), or a full Android name
(`"android.permission.READ_CALENDAR"`) for any other, which is granted on a desktop. An unknown name raises an error at
the caller's line that lists the known ones; a feature's name in a program without the feature raises one that names
the feature (`permission 'notifications' is the notifications feature's, which isn't linked in this program: add it to
the program's FEATURES (...)`), and in the build `PERMISSIONS notifications` without `FEATURES notifications` is a
configure error. So does a name the app didn't declare
(`permission 'camera' isn't declared: add it to imlui_add_app's PERMISSIONS`), when the app was built with
`imlui_add_app` (which registers the list); on Android the manifest decides too.

What each name is on each OS:

| Name | Android | Windows | macOS, Linux |
|---|---|---|---|
| `camera`, `microphone`, `contacts` | `CAMERA`, `RECORD_AUDIO`, `READ_CONTACTS` | camera and microphone: `"blocked"` when the privacy settings deny it (for the machine, the user or desktop apps), else `"granted"`; contacts: `"granted"` | `"granted"` |
| `location` | `ACCESS_FINE_LOCATION` and `ACCESS_COARSE_LOCATION`: `"limited"` with only the coarse one | as the camera | `"granted"` |
| `notifications` | `POST_NOTIFICATIONS` from Android 13; before, `"granted"` | `"blocked"` when the app's notifications (or all) are off in the settings, else `"granted"`; known once the first [`notify`](#notifications) set the platform up | `"granted"` |
| `photos` | Android 14 and later: `READ_MEDIA_IMAGES`, or `"limited"` with only `READ_MEDIA_VISUAL_USER_SELECTED` (the user picked some); 13: `READ_MEDIA_IMAGES`; before: `READ_EXTERNAL_STORAGE` | `"granted"` | `"granted"` |
| `bluetooth` | `BLUETOOTH_CONNECT` and `BLUETOOTH_SCAN` from Android 12; before, `"granted"` | `"granted"` | `"granted"` |
| `internet` | `"granted"` (granted at install) | `"granted"` | `"granted"` |

A name that stands for several Android permissions is `"granted"` when all are, else (but for the `"limited"` cases)
`"blocked"` when one is, else `"denied"` when one is, else `"prompt"`. Status changes (a dialog closing, the
foreground, an injection) render a frame, so bindings follow:

```lua
local camera = async(function()
    if await(requestPermission("camera")) == "granted" then openCamera() end
end)

Column {
    Button { text = "Take a photo", onClicked = function() camera() end,
             visible = function() return permission("camera") ~= "blocked" end },
    Button { text = "Allow the camera in the settings", onClicked = function() openAppSettings("camera") end,
             visible = function() return permission("camera") == "blocked" end },
}
```

A [`Camera`](elements.md#camera) (`FEATURES camera`) asks for `camera` by itself when it is first shown, so an app needs
`requestPermission("camera")` only to ask again after a refusal. So does a [`Microphone`](elements.md#microphone)
(`FEATURES microphone`) for `microphone`.

UI tests set a status with [`native.injectPermission`](#native), and record `openAppSettings()` instead of opening
the settings with [`native.injectOpenAppSettings`](#native) (the UI test runner does it for every test).

## Cameras

The computer's or phone's cameras, for a choice of one ([`Camera { id }`](elements.md#camera)). Part of the
[`camera` feature](features.md#camera). Listing them turns none on and needs no permission on a desktop. A browser
tells of them only once its user allowed a camera, which a [`Camera`](elements.md#camera) asks for: until then the list
is one "Camera 1" with the id `"default"`, or empty where there is none, and then it changes.

| Function | Description |
|---|---|
| `cameras() -> list, known` | The cameras, each `{ id, name, facing, formats }`. The first call starts to look for them and returns an empty list and `false`; once they are there, `known` is `true` and a frame is rendered, so a binding that reads it follows, also when one is plugged in or out. The same table until they change. |
| `onCamerasChanged(fn) -> stop` | Calls `fn()` once the cameras are known and each time they change. It belongs to the [scope](#element-ids) it is set up in, as `onFrame`; `stop()` ends it. |

`id` names a camera for `Camera`'s `device`; it stays the same while the camera is in the same place, across runs too, so
an app may store it. `name` is the system's; Android has none, so there it is `"Back camera"`, `"Front camera 2"` and the
like, in English. `facing` is `"front"` (at the user), `"back"` (away) or `"unknown"` (a desktop's webcam). `formats`
is what it can give, `{ { width, height, frameRate }, ... }`, by size and rate; empty in a browser, which doesn't tell.

```lua
onCamerasChanged(function()
    for _, camera in ipairs(cameras()) do
        local best = camera.formats[#camera.formats]
        print(camera.name, camera.facing, best and best.width .. " x " .. best.height)
    end
end)
```

## Microphones

The computer's or phone's microphones, for a choice of one ([`Microphone { id }`](elements.md#microphone)). Part of the
[`microphone` feature](features.md#microphone). Listing them turns none on and needs no permission. A browser tells of them only
once its user allowed a microphone, which a [`Microphone`](elements.md#microphone) asks for: until then the list is one
"Microphone 1" with the id `"default"`, or empty where there is none, and then it changes.

| Function | Description |
|---|---|
| `microphones() -> list, known` | The microphones, each `{ id, name, default }`. The first call starts to look for them and returns an empty list and `false`; once they are there, `known` is `true` and a frame is rendered, so a binding that reads it follows, also when one is plugged in or out. The same table until they change. |
| `onMicrophonesChanged(fn) -> stop` | Calls `fn()` once the microphones are known and each time they change. It belongs to the [scope](#element-ids) it is set up in, as `onFrame`; `stop()` ends it. |

`id` names a microphone for `Microphone`'s `device`, a string; it stays the same across runs, so an app may store it.
`name` is the system's. `default` is `true` for the system's default one; Android doesn't tell which that is, so there it is
the one it takes by its usual order (a wired headset, then USB, then the phone's own). A sound output that is offered as a
source too (a "monitor" on Linux) isn't listed.

```lua
onMicrophonesChanged(function()
    for _, m in ipairs(microphones()) do print(m.name, m.default) end
end)
```

## Optional features

Some parts of imlui are **features** that a program links only when its build names them (`FEATURES notifications` in
`imlui_add_app`; [Optional features](features.md) lists them with what each gives). Today:
`notifications` ([Notifications](#notifications)), `charts` ([`Plot`](elements.md#plot)), `audio` ([Audio](#audio)),
`filedialogs` ([File dialogs](#file-dialogs-and-the-users-files)), `markdown` (a `Text`'s [`format =
"markdown"`](elements.md#markdown)), `calendar` ([`DatePicker`](elements.md#datepicker),
[`Calendar`](elements.md#calendar), [`TimePicker`](elements.md#timepicker)), `colorpicker`
([`ColorPicker`](elements.md#colorpicker)), `table` (`Table`, `TreeNode`), `docking` (`DockSpace`, and
`ApplicationWindow { docking = true }`), `video` ([`Video`](elements.md#video), with `audio`), `camera`
([`Camera`](elements.md#camera), [`cameras()`](#cameras), with `video`), `microphone`
([`Microphone`](elements.md#microphone), [`microphones()`](#microphones), with `audio`) `recording` (a `Camera`'s
[`record()`](elements.md#camera), with `camera`) and `gallery` ([`saveToGallery`](#saving-to-the-gallery)).

| Function | Description |
|---|---|
| `features() -> { name, ... }` | The features this program links, in the order the build resolved them (a feature's dependencies first): `{}` for a core-only program. A fresh table each call. |

A feature's functions exist in every program of the build (imlui's features and the app's own: the build declares
their names), so a script reads the same everywhere; in a program that doesn't link the feature each one raises an
error at the caller's line that names the feature and what to add:

```lua
notify { title = "Hi" }
-- main.lua:1: notify: the notifications feature isn't linked in this program: add it to the program's FEATURES
-- (imlui_add_app(<target> ... FEATURES notifications))
```

So a script that runs with or without a feature checks the list, not the function:

```lua
local hasNotifications = false
for _, name in ipairs(features()) do hasNotifications = hasNotifications or name == "notifications" end
```

A feature's editor definitions are its own file: `--lua-defs <dir>` writes `feature_<name>.lua` for each linked
feature (and removes one of a feature no longer linked), and `unlinked_features.lua` declares the names of those the
program doesn't link, deprecated, each with the `FEATURES` line that adds it ([Editor
support](extending.md#editor-support-lua-definitions)).

## Notifications

The OS's notifications: one shows with the app's name and icon, the user taps it, the app hears it. Only what every
platform does alike: no scheduled notifications, no buttons (actions), no images or progress, no launching a closed app
by a tap.

**A feature:** the program needs `FEATURES notifications` (`imlui_add_app`, `imlui_set_features`); without it these
functions raise "the notifications feature isn't linked" ([Optional features](#optional-features)).

```lua
local id = notify { title = "Export finished", text = "report.pdf is ready", payload = "export:42", id = "export" }
cancelNotification(id)
local stop = onNotification(function(payload) ... end)
```

| Function | Description |
|---|---|
| `notify { title, text?, payload?, id? } -> id` | Shows a notification: `title` (required, not empty) and `text`, plain text. `id`: showing another with the same id replaces it (an export's "Exporting..." then "Export finished"); without one imlui makes a new id, `"imlui:<run>-1"`, `"imlui:<run>-2"`, ..., where `<run>` is a token random per run of the app (8 hex digits), so a new run's ids don't replace the notifications an earlier run left in the notification center. `payload`: a string `onNotification`'s handlers get when the user taps it. Returns the id, or `nil` when it can't show: the `notifications` [permission](#permissions) isn't granted (Android 13 and later: ask with `requestPermission("notifications")` first), the user turned the app's notifications off, the platform has none (macOS and iOS for now, a Linux desktop without a notification server), or the OS refused it. A bad argument (an unknown field too), the permission not declared in `imlui_add_app`'s `PERMISSIONS`, or an app without a name (`ui.app { app = ... }`, `ApplicationWindow { app }`: the [storage](#storage)'s name, which is the notifications' too) raises an error at the caller's line. |
| `cancelNotification(id)` | Removes the notification `id`, if it is still shown, and forgets its payload. |
| `onNotification(fn) -> stop` | Calls `fn(payload)` when the user taps a notification this run showed: `notify`'s `payload`, `nil` without one. On the main thread, at the start of the next frame (a tap renders one). All the handlers run, in the order they were added; one that raises an error is reported and the others still run. Scoped like [`onFrame`](#timers-and-frames): at app level until `stop()` or the next reload, inside a component instance or delegate dropped with it. |

**A payload reaches only the run that showed it.** imlui keeps the payloads in memory, by id, for this run of the app
(the 256 newest; a tapped or cancelled notification's goes). A notification left in the notification center when the app
quits is still there, but a tap on it then reaches no handler: on Android it just opens the app, on Windows it does
nothing. Launching an app with a notification's payload is left for later ([Roadmap](roadmap.md#next)). The
notification's id goes to the OS, so a new run's `notify` with the same id (an id of the app's own) still replaces it
where the OS can. Android bundles an app's notifications once it shows two or more (four before Android 16): a tap on
one of them in the expanded bundle is reported, but a tap on the collapsed bundle opens the app with no tap reported
and clears them all ([Getting started](getting-started.md#notifications)).

The app's identity: `org` and `app` (as for `ui.storage`) make the OS's id for it (`"org.app"`, characters other than
letters, digits, `-` and `_` made `_`), `app` is the name shown, the window's `icon` (a PNG) the icon on Windows and
Linux (Android's is a build setting, below), and the storage folder holds the files a platform needs. imlui sets the
platform up on the first `notify`, and again when one of these changes.

Per platform: **Windows** shows toasts under an AppUserModelID registered for the app (see
[Toasts on Windows](architecture.md#toasts-on-windows)); **Android** posts them in a channel named after the app, with
the small icon `imlui_add_app`'s `NOTIFICATION_ICON` gives, and asks for the `notifications` permission from Android 13
(see [Notifications](getting-started.md#notifications) in Getting started). On
**Linux** imlui talks to the desktop's notification server (`org.freedesktop.Notifications` on the session D-Bus,
through `libdbus-1.so.3` loaded at run time: no build dependency): the app's name and icon go with each notification,
`text` is escaped for a server that reads markup in it (the capability `body-markup`), so `<b>` shows as `<b>`, the tap
is the notification's default action (most servers: a click on it), and a desktop without a session bus or a
notification server has none (`notify` returns `nil`). imlui talks to the bus on a thread of its own, so `notify` never
waits for the server (one that refuses a notification later is logged), and when the connection drops (the bus or
the server restarts) `notify` returns `nil` until imlui has connected again, which it tries after 1 s, then up to
every minute.

UI tests replace the platform with [`native.injectNotifications(true)`](#native) (nothing shows on the desktop), read
what is shown with `native.shownNotifications()` and tap with `native.injectNotificationTap(id)`.

## Audio

Plays sound files: WAV, Ogg Vorbis, MP3 and FLAC. Needs the `audio` feature (`FEATURES audio` in `imlui_add_app`,
see [Optional features](#optional-features)). An app that plays only some formats names them, `AUDIO_FORMATS wav ogg`
(of `wav`, `ogg`, `mp3`, `flac`; all four by default), and links only their decoders (FLAC's is about 108 KB, Vorbis'
59, MP3's 52, WAV's 39); a file of another format then raises "FLAC isn't linked in this program: add flac to its
AUDIO_FORMATS". Sounds are resources named like `ui.resource`'s: relative to the
calling script (`"sounds/click.ogg"`) or full (`"app:/sounds/click.ogg"`); the format is told by the file's first
bytes. A sound is loaded at its first use and kept for the Lua state (a reload forgets it, and stops what plays).

A file outside the resources (one the user picked) is named by its full path: `playSound("C:/music/track.ogg")`,
`"/home/me/track.ogg"`. It is loaded each time it is played and let go when nothing plays it, so a user's whole
collection doesn't stay in memory; `preloadSound` keeps one. URLs aren't played ([`Video`](elements.md#video) does).

```lua
local click = function() playSound("sounds/click.wav", { volume = 0.6 }) end

local music = playSound("music/theme.ogg", { loop = true, fadeIn = 2 })
Button { "Quiet", onClicked = function() music:fade(0.2, 1) end }
Button { "Stop", onClicked = function() music:stop(0.5) end }

-- A sound as an element: its props follow it (and refresh themselves while it plays), so bindings just work.
local player = AudioPlayer { "music/track.ogg" }
Slider { value = bind(player, "position"), max = bind(player, "duration") }  -- a seek bar
AudioPlayer { "podcast/episode.mp3", controls = true }                    -- or its own transport

audio.volume = 0.8                      -- everything
for _, o in ipairs(audio.outputs()) do print(o.id, o.name) end
audio.output = "Headphones"             -- an output, its id or name; nil: the system's default
onAudioDevicesChanged(function() refreshOutputs() end)
```

| Function | Description |
|---|---|
| `playSound(name, options?) -> Sound \| nil` | Plays the sound file `name`, a resource or a full path. nil when there is no output device (logged once, not an error). Raises at the caller's line for a bad argument, a missing file or one that isn't a sound. `options`: `volume` (0 and up, 1 by default), `pan` (-1 left to 1 right), `loop`, `paused` (starts paused), `fadeIn` (seconds from silence), `stream` (decode as it plays instead of once at load; by default sounds longer than 20 seconds stream), `onEnded(sound)`. |
| `preloadSound(name, { stream }?)` | Loads it now and keeps it, so its first `playSound` doesn't wait for the decoding. |
| `AudioPlayer { source, ... }` | An element that plays one sound: `playing` and `position` (two-way: setting `position` seeks), `duration`, `volume`, `muted`, `playbackRate` (the pitch kept), `loop`, `autoplay`, `stream`, `controls` (a transport from the skin's controls), `status`, `onEnded`, `onError`. It refreshes its position while it plays, and stops when its container drops it (a variable holding it too), when it is collected or when the script reloads. See [AudioPlayer](elements.md#audioplayer). |
| `onAudioDevicesChanged(fn) -> stop` | Calls `fn()` when output devices are plugged in or removed, or the system's default output changes; when the chosen output went, the default took over. Scoped like `onFrame`. See the notes for what each platform tells. |
| `audio.outputs() -> { { id, name, default }, ... }` | The output devices there are now; `default` marks the system's default. An `id` stays the same for a device while the program runs. |
| `audio.output` | The output chosen (`{ id, name, default }`), nil for the system's default. Set it to one of `outputs()`, an id, a name, or nil; an unknown one raises. What plays moves along. |
| `audio.volume` | The master gain, 0 and up (1 by default), of a [`Video`](elements.md#video)'s sound too. |

A **`Sound`** (what `playSound` returns) is one playing of a sound. Its fields are read live: `playing` (until it
ends or is stopped; paused counts as playing), `paused`, `position` and `duration` (seconds; `duration` nil when the
file doesn't tell), `volume` (its gain now, partway during a fade); `volume`, `pan` and `loop` can be set, and
`onEnded`. Methods: `stop(seconds?)` (at once, or after a fade-out), `pause()`, `resume()`, `fade(volume, seconds)`,
`seek(seconds)`. Once it ended, `playing` is false, `position` its duration, and the methods do nothing. `onEnded`
runs on the main thread at the next frame (the loop wakes for it); it runs for a stop too, and for a sound played and
forgotten.

Notes:

- Mixing is in stereo at 48 kHz, in 32-bit floats; miniaudio converts to the device's format. A short sound is decoded once
  and shared by its playings; a streamed one keeps its file in memory, encoded, and each playing decodes it as it goes
  (on the audio thread).
- In a browser, sound waits for the user's first click or tap (the page may not play before: the autoplay rule; a
  key press doesn't count). Sounds started before then wait, and start then. A [`Video`](elements.md#video) doesn't wait:
  its `playing` turns `false` again.
- On Android, sound pauses while the app is in the background.
- Device changes: on Windows, macOS and Linux, while an `onAudioDevicesChanged` handler is live, the device list is
  read every two seconds, so plugging in or removing a device calls it; so does the default output changing while a
  sound plays. On Android the list is read too, but there and in a browser there is one output, the system's: a handler is called when what plays
  moves to another device (Android), and never in a browser.
- Tests: [UI tests](ui-tests.md#how-it-runs) are silent and move the sound with the app's clock
  (`native.audioFollowClock()`, which the runner calls). `native.audioOffline(true)` opens no device either;
  `native.audioRenderOffline(frames)` mixes that many frames (48 kHz) on the spot and returns the left and right peaks;
  `native.audioOffline(false)` is the real device again; `native.audioNullBackend(true)` plays on miniaudio's null
  backend (real time, silent).

## Clipboard

Text on the system's clipboard. A [`TextField`](elements.md#textfield--textarea) copies and pastes by itself (Ctrl+C, Ctrl+X, Ctrl+V);
these are for a button or a shortcut of the app's own.

| Function | Description |
|---|---|
| `clipboardText() -> string` | The text on it (UTF-8, lines ending in `"\n"`), `""` when it holds none. Read it when the user pastes, not in a binding: Android tells the user when an app reads it. |
| `setClipboardText(text) -> bool` | Puts `text` on it, in place of what it holds. `false` when the system refuses. |
| `hasClipboardText() -> bool` | Whether there is text, without reading it. A binding may ask: a change by another program renders a frame. |

```lua
Button { text = "Copy link", onClicked = function() setClipboardText(link); snackbar("Copied") end }
Button { text = "Paste", enabled = function() return hasClipboardText() end,
         onClicked = function() note.text = clipboardText() end }
```

Text only: no images, files or other formats. Android and Wayland let only the focused app read it. UI tests have a
clipboard of their own, empty at the start of each test ([`native.injectClipboard`](#native)): the user's isn't touched.

## File dialogs and the user's files

An [optional feature](getting-started.md#optional-features): a program has these functions when its build names
`FEATURES filedialogs`; elsewhere each raises "the filedialogs feature isn't linked".

The system's own dialogs to open and save files, over the app's window and modal to it; [in a
terminal](terminal.md#file-dialogs), imlui's own. Each returns a
[future](#async) of what the user chose, and `nil` when they cancelled:

```lua
local images = { name = "Images", extensions = { "png", "jpg" } }

local importPicture = async(function()
    local path = await(pickFile { title = "Import a picture", filters = { images, { name = "All files", extensions = { "*" } } } })
    if path == nil then return end -- cancelled
    local bytes, err = readFile(path)
    if bytes == nil then snackbar(err) else addPicture(path, bytes) end
end)

local export = async(function()
    local path = await(pickSaveFile { name = "notes.txt", filters = { { name = "Text", extensions = { "txt" } } } })
    if path then
        local ok, err = writeFile(path, notes.text)
        snackbar(ok and "Saved" or err)
    end
end)

Button { text = "Import...", onClicked = function() importPicture() end }
```

| Function | Description |
|---|---|
| `pickFile(options?) -> future` | Asks for a file to open. The value is its path, or `nil`. |
| `pickFiles(options?) -> future` | The same for several files: a list of paths, or `nil`. |
| `pickSaveFile(options?) -> future` | Asks where to save: the path, or `nil`. The file isn't made. The dialog asks before an existing file is replaced. |
| `pickFolder(options?) -> future` | Asks for a folder. |
| `readFile(path) -> string \| nil, message` | A file's contents, whole (any bytes). |
| `writeFile(path, bytes) -> true \| false, message` | Replaces a file's contents, or makes the file. Written to a temporary file next to it that then takes its place, so a crash or a full disk leaves the old contents; in place where the folder takes no new files. |

The options, all optional:

| Option | Description |
|---|---|
| `filters` | The file types offered, a list of `{ name = "Images", extensions = { "png", "jpg" } }`; `"*"` is every file. Not for `pickFolder`. They help the user, they don't promise anything: a user can still pick or type another name. |
| `folder` | The folder it opens in. Without one, or when it isn't there, the system decides (mostly the last one used). |
| `name` | `pickSaveFile` only: the name suggested. Give it its extension: no system but macOS is sure to add one to what the user types. |
| `title` | The dialog's title. |

**A cancel is not an error**: the future is done, with `nil`. It fails, with a message, only when the system can't show
the dialog. A wrong or unknown option raises an error at the caller's line.

**One dialog at a time.** A call while one is open settles at once with `nil` and shows nothing (a second press on the
button). `f:cancel()`, a hot reload and the app's end drop the answer, but no system lets a program close the dialog: it
stays until the user closes it (at the app's end, with the process), and counts as open until then. The terminal's
closes with them.

**Paths** are absolute and UTF-8, with the system's separators. `readFile` and `writeFile` take any absolute path, such
as a dropped file's, and refuse a relative one. They are for the user's files: the app's own are its
[resources](#resources) and its [storage](#storage). Use them rather than Lua's `io`, which on Windows opens no file whose name
isn't in the old code page and on Android can't open what the picker gives. Both work at once, on the UI's thread: for very
large files, write a C++ method that returns a [future](extending.md).

| | Dialog | Notes |
|---|---|---|
| Windows | The Explorer dialog | |
| macOS | A sheet on the window | All filters apply together, there is no list to choose from. *Untested.* |
| Linux | The desktop portal's, else `zenity` | Fails when neither is there. *Untested.* |
| Android | The system's file picker | The paths are `content://` URIs: `readFile` and `writeFile` take them, and an `Image`'s or a `Video`'s `source` ([below](#a-file-of-the-users-as-a-source)), and the URI says nothing about the name. The app may use it for this run only. `folder`, `title` and `name` are ignored, and `pickFolder` fails. *Untested.* |
| Web | The browser's file picker; none to save | See below. `pickFolder` fails. |
| iOS | None: the futures fail | |
| A terminal, on any system | [imlui's own](terminal.md#file-dialogs) | `folder` when it isn't there: the last pick's, the working directory, or the home folder. |

**In a browser** the same script opens and saves files, but a page gets copies of the user's files, never their place on
the disk:

- `pickFile` and `pickFiles` give the path of a copy in memory, such as `/files/3/notes.txt`, with the file's own name
  last. Of `filters`, the browser offers all extensions together; `"*"` in any of them means every file. `folder` and
  `title` are ignored. A browser shows its picker only right after a click or a key: called later, from a timer or after a
  long `await`, the future fails.
- `pickSaveFile` shows nothing and is done at once: its path ends in `name` (without one, in `untitled` and the first
  extension of `filters`). It is never `nil`.
- `writeFile` **downloads** the file, under the last part of its path, **each time**, also for a path from `pickFile`: the
  page can't change the file the user picked. So save when the user asks to, not at every change. `true` means
  the browser has the file; the user may still refuse the download. `readFile` gives what was written.
- A path is good until the page closes, but copies need memory: past 256 MB, the next dialog or drop frees the
  oldest ones (`readFile` then fails; `writeFile` still works). Read a file when it is picked or dropped.
- `readFile` returns `nil` and a message for a file of 1 GB or more. One of several hundred MB may not fit in the app's
  memory (2 GB), and then `readFile` may also raise `not enough memory`.

UI tests never show a dialog: see [`native.injectFileDialogs`](#native), which the UI test runner turns on for every
test.

### A file of the user's as a source

**One rule for every `source`**: an [`Image`](elements.md#image)'s, a [`Video`](elements.md#video)'s, its `poster` and
`subtitles`, and (paths alone) an [`AudioPlayer`](elements.md#audioplayer)'s and `playSound`'s. It is a file of the user's, not a
[resource](#resources), when it is

- **a full path**: it starts with `/`, with `\\`, or with a drive (`C:/` or `C:\`). No resource name does.
- **a `content://` address**, with two slashes, which Android gives for a picked file and for what is saved to the gallery.
  (`content:/a.png`, with one, is the resource `a.png` of an app that has a prefix `content`.) On other systems it can't
  be opened.

Everything else is a resource's name. So what a dialog, a dropped file or [`saveToGallery`](#saving-to-the-gallery) gives goes into
`source` as it is.

| | What can be opened |
|---|---|
| Windows, Linux | Any full path the user may read |
| Android | A `content://` address, and a full path in the app's own folder (`ui.storage.folder()`). A **picked** file's address is good for this run only. An item **the app itself saved** to the gallery stays readable, also after a restart, until the app is uninstalled or the user deletes it. |
| Web | The path of a copy in the page's memory, as `pickFile` gives it, while it is there (above). There is no other file, and no `blob:` address. |

## Saving to the gallery

An [optional feature](features.md#gallery): a program has `saveToGallery` when its build names `FEATURES gallery`;
elsewhere it raises "the gallery feature isn't linked".

It puts a picture or a video **where the user's others are**, with the same Lua everywhere:

```lua
local keepPhoto = async(function()
    local photo <close> = await(camera:capture()) -- its memory is freed at the end
    local item = await(saveToGallery(photo)) -- Pictures/My App/IMG_20261229_154210.jpg
    snackbar("Saved " .. item.name)
end)

local keepVideo = async(function()
    local clip = await(camera:record(ui.storage.folder() .. "/clip.mp4", { microphone = "default" }))
    local item = await(saveToGallery(clip, { name = "Holiday", move = true })) -- Videos/My App/Holiday.mp4
    player.source = item.path
end)
```

`saveToGallery(source, options?) -> future`. `source` is

- a [`Picture`](elements.md#a-picture-taken), of a `Camera`, a `Video` or whatever gives one (it may be released once this was called, not before),
- what [`camera:record()`](elements.md#camera) gave,
- or the full path of a finished file, which needn't have to do with a camera: `.jpg`, `.jpeg`, `.png`, `.gif`, `.webp`,
  `.bmp`, `.heic`, `.heif`, `.avif`, `.mp4`, `.m4v`, `.mov`, `.webm`, `.mkv`, `.3gp`. The ending says whether it is a
  picture or a video; the file is saved as it is.

| Option | Default | |
|---|---|---|
| `name` | the date and the time | The file's name, with or without its ending: `"Holiday"`. Without one it is `IMG_20261229_154210.jpg`, or `VID_...` for a video. |
| `album` | the app's name | The folder in the user's pictures or videos, one name. The app's name is `app` of [`ui.app`](#storage) or `ApplicationWindow`; an app without one has none. `false`: none. |
| `format` | `"jpeg"` | What a `Picture` becomes: `"jpeg"` or `"png"`. Not for a file. |
| `move` | `false` | `true`: the file is removed from its place once it is in the gallery. On the desktop, on the same drive, it is only renamed. Not for a `Picture`. |

**Nothing is written over.** A name that is taken gets a number: `Holiday (2).mp4`; `name` in the result says which.

The future's value is a `GalleryItem`: `name` to show the user, `album` (`""` for none), and `path`, where it is:

| Platform | Where | `path` |
|---|---|---|
| Windows | The user's Pictures or Videos folder, wherever they moved it (OneDrive does) | The file's full path |
| Linux | `XDG_PICTURES_DIR` or `XDG_VIDEOS_DIR` of `user-dirs.dirs`, else `~/Pictures`, `~/Videos` | The file's full path |
| Android | The phone's shared `Pictures` or `Movies` (MediaStore), which its gallery shows; no permission is asked for | A `content://` address |
| A browser | **There is no gallery: it is a download**, which the browser may ask its user about, or number | The download's name: it can't be opened again |

- **To show it again**: an [`Image`](elements.md#image) or a [`Video`](elements.md#video) takes `path` as its `source`, on Android too,
  and after the app started again: keep it in the [storage](#storage). Not in a browser: show the `Picture`'s own `source`
  there. `readFile(path)` gives the bytes, with `FEATURES filedialogs`.
- **It happens on another thread**, a long video piece by piece. The future's `progress` is the share of a file that is
  copied, and `cancel()` stops it and leaves nothing. Nobody sees half a file: it gets its name when it is whole.
- **The future fails** when there is no such file, it is empty, the folder can't be made or takes no file, or the disk is
  full. A wrong option raises at the caller's line.
- **A video is there twice on a phone** while it is copied, and after it unless `move = true`: `record()` writes to the app's own
  folder, which the gallery doesn't show.
- **In a browser a recording is a download already**: the future is done at once, with its name, and nothing is
  downloaded twice; `name` and `album` mean nothing then.
- **The date** in a gallery is the one inside the file, where it says one: a `Camera`'s photo and a recording say when
  they were made ([what a photo's file says](features.md#camera)), and Android sorts by it. Without one (a `Video`'s
  picture, a file of another kind) it is the file's own; for a `Picture`, and on Android for any, that is the moment it is
  saved. This function writes nothing into the file.

UI tests save nothing there: what a test saves goes to a temporary folder ([`native.injectGallery`](#native)), where it can
be shown and read until the test is over. With `move = true` the file is gone from its place, as in the app.

## Theme

See [Theming](theming.md) for the table fields and the color roles.

| Function | Description |
|---|---|
| `theme(t) -> scheme` | Applies theme table `t` **at the start of the next frame**. Returns the scheme `t` produces, as `{ role = "#RRGGBB" }`. Also stores `t` in `ui.__theme` (and the script in `ui.__themeScript`), from which it is made again when the OS's colors change and `t` follows them (`dark = "system"`, `dynamicColor = true`, `highContrast` and `reducedMotion` unless they are `true` or `false`). Fonts in `t.fonts` are loaded at once and errors reported (see [Fonts](theming.md#fonts)). `t.icons` maps the app's icon names to the icons they draw (`icons = { close = "dismiss" }`, see [Icons](theming.md#icons)). |
| `scheme() -> scheme` | The scheme of the theme **currently in effect**. Right after `theme{}` it still returns the old scheme until the next frame. Cheap enough for a binding: the table is built once per theme and each call returns a fresh copy of it (changing your copy changes nothing else). For one color a role's name is cheaper still: `color = "primary"`. |
| `schemeFor(t) -> scheme` | The scheme `t` would produce, without applying it. |
| `registerDesign(name, t)` | Registers design `name` (a letter, then letters, digits, `_` or `-`) built on `t.base`, a registered design: a snapshot of it with `t`'s seed, colors (both modes, and each mode's in `modes = { light = ..., dark = ... }`), default mode (`dark`: `true`, `false` or `"system"`), tokens, shape, spacing, type ramp, fonts, icons and style over it, drawn by its base's skin. `theme { design = name }` picks it. A field's problem is reported and skipped; a bad name, a `t` that isn't a table, an unknown base, a base built on `name` (a design can't be its own ancestor) or a C++ design's name is an error at the caller and registers nothing. Registering the design of the theme in effect again makes the theme again. Relative font names resolve against the calling script's folder. The script's designs go with it on a reload. See [Designs from Lua](theming.md#designs-from-lua). |
| `designs() -> { { name, label, base, skin, dark, source }, ... }` | Every name `theme { design = ... }` accepts, sorted by name: the skins (`base` nil) and the designs registered from Lua, each with its label, the skin that draws it, its default mode `dark` (`true`, `false` or `"system"`, the mode of a theme with no `dark`; nil when it has none) and, for a Lua design, `source`, the script that registered it (`"app:/main.lua"`; nil for a C++ design, or when the registering script isn't known: a tail call `return registerDesign(...)`, a chunk from `load()` or C++). |
| `tokensOf(design) -> { { name, kind, skin, min, max, choices, doc, default, value }, ... }` | The tokens design `design` (nil: the theme's) takes in a theme's or a design's `tokens`: the shared ones (`skin` nil), then its skin's own (`skin = "fluent"`: the alias colors; `"material"`: the state-layer opacities and the ripple). `kind` is `"number"` (with `min` and `max`), `"boolean"`, `"enum"` (with `choices`) or `"color"`; `default = { light = ..., dark = ... }` is what the design gives each mode, colors as `"#RRGGBBAA"`; `value` is the one in effect, only for the theme's own design. An unknown design is an error. See [Tokens](theming.md#tokens). |
| `systemColors() -> table` | What the OS says about the app's look: `{ dark = bool \| nil, palettes = { accent1 = { [0] = "#RRGGBB", [10] = ..., [1000] = ... }, accent2, accent3, neutral1, neutral2 } \| nil, highContrast = bool \| nil, contrast = { window, text, highlight, highlightText, link, disabledText } \| nil, reducedMotion = bool \| nil }` (`palettes`: Android 12 and later's dynamic color; `contrast`: a Windows contrast theme's colors). A theme follows them by itself (`dark = "system"`, `dynamicColor = true`, `highContrast`, `reducedMotion`); see [System colors and dynamic color](theming.md#system-colors-and-dynamic-color). |
| `themeState(init) -> state` / `themeState(name, init)` | A `state` that applies itself as the theme now and on every change. Bind controls straight to it. Made in a component instance, it still applies once the instance is gone. A hot reload carries its values over like a `state`'s ([State across a hot reload](#state-across-a-hot-reload)), and the new script applies them. |

```lua
local look = themeState { seed = "#6750A4", dark = true, fontScale = 1.0 }
Switch { text = "Dark mode", checked = bind(look, "dark") }
ColorPicker { label = "Seed", color = bind(look, "seed") }
```

### `color.*`

These take [color specs](theming.md#color-specs) (role, `role/alpha`, hex, `{r,g,b,a}`) and return a hex string:
`"#RRGGBB"`, or `"#RRGGBBAA"` when the color isn't opaque. An invalid color raises an error.

| Function | Description |
|---|---|
| `color.mix(a, b, t)` | Linear sRGB interpolation from `a` to `b` (`t` in 0..1, clamped to it; NaN reads as 0). |
| `color.tone(c, t)` | The tone `t` (lightness: 0 = black, 100 = white) of `c`'s hue and chroma. |
| `color.alpha(c, a)` | `c` with alpha `a`. |
| `color.resolve(c)` | Resolves a spec against the current scheme, for example `color.resolve("primary")`. |

The amount (`t`, `a`) is a number: a missing one, or any other value, raises an error (`alpha expects a number`).

### `dateLocale(t) -> locale`

How the app writes dates and times, in the [`DatePicker`](elements.md#datepicker), [`Calendar`](elements.md#calendar)
and [`TimePicker`](elements.md#timepicker) (`FEATURES calendar`); an element's `locale` takes the same fields for itself.
`dateLocale` itself is the core's: a program without the calendar feature sets it too (what it reads is the same). What `t` leaves out
is what the user set in the OS (the first day of the week, a numeric date's order, the 12 or 24-hour clock), else the app's
[translations](#translations) (the names and words), else English. A call replaces the one before (`dateLocale {}` takes everything back), and shows on the next frame, in an open
popup too. Without `t` it changes nothing and returns the locale in effect, every field set.

```lua
dateLocale {
    firstDayOfWeek = "monday", dateFormat = "dd.MM.yyyy", hour24 = true,
    months = { "Januar", "Februar", "März", "April", "Mai", "Juni", "Juli", "August", "September", "Oktober",
               "November", "Dezember" },
    weekdays = { "Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag" },
    cancel = "Abbrechen", clear = "Löschen", goToToday = "Heute",
}
```

| Field | Default | Notes |
|---|---|---|
| `firstDayOfWeek` | the OS's, else `"sunday"` | `"sunday"` to `"saturday"`. |
| `dateFormat` | the OS's order, else `"MM/dd/yyyy"` | A field's date: `d`, `dd` (the day), `M`, `MM` (the month's number), `MMM`, `MMMM` (its short and full name), `yy`, `yyyy` (the year), `EEE`, `EEEE` (the weekday's short and full name). Text in `'single quotes'` and any other character stay as they are. |
| `monthFormat` | `"MMMM yyyy"` | A month's heading, the same way (Fluent). |
| `hour24` | the OS's, else `false` | The 24-hour clock. |
| `timeSeparator` | `":"` | |
| `am`, `pm` | `"AM"`, `"PM"` | |
| `months`, `monthsShort` | English | 12 names. Short ones left out are the first three characters of `months`, more where two begin the same (`juin`, `juil`). |
| `weekdays`, `weekdaysShort`, `weekdaysNarrow` | English | 7 names, from Sunday (as `os.date("*t").wday` counts). Short ones left out are the first three characters of `weekdays`, narrow ones (a calendar's columns) the first. |
| `ok`, `cancel`, `clear`, `goToToday`, `enterTime`, `hour`, `minute`, `second` | `"OK"`, `"Cancel"`, `"Clear"`, `"Go to today"`, `"Enter time"`, `"Hour"`, `"Minute"`, `"Second"` | The words the popups show. |

A list with another count of names, or a field that isn't one, is reported. The OS's date order comes from SDL, its
first day of the week from Windows's setting and elsewhere from the country of the preferred language. A UI test starts
without the OS's, so it sees English everywhere ([UI tests](ui-tests.md#how-it-runs)).

## Translations

An app's texts are written in English in its scripts, inside `tr()`. A language is a file next to the entry script that
maps them to its own:

```lua
-- main.lua
Button { text = tr "Save" }
Text { text = tr("Hello, {name}", { name = user.name }) }
Text { text = function() return tr("{n} files", { n = #s.files }) end }
```

```lua
-- translations/uk.lua
return {
    ["Save"] = "Зберегти",
    ["Hello, {name}"] = "Привіт, {name}",
    ["{n} files"] = { one = "{n} файл", few = "{n} файли", many = "{n} файлів" },
}
```

The English text is the key, so a text without a translation shows in English. The files are the app's resources: the
manifest must include them (`"**/*.lua"` does).

| Function | Notes |
|---|---|
| `tr(text, values?) -> string` | `text` in the app's language. `values` fills in its `{names}`; a name it doesn't have stays as it is. `n` also picks the plural. |
| `language() -> tag` | The language in use: its file's name (`"uk"`), `"en"` without one. |
| `languages() -> { tag, ... }` | The ones the app has, sorted: its files' and `"en"`. |
| `setLanguage(tag)` | Chooses one; `nil`: the system's again. |

- **Which language.** The first of the user's languages in the OS the app has a file for, with the country
  (`translations/pt-BR.lua`) or without (`pt.lua` serves `pt-PT`); English when there is none, or when it comes first.
  When the user changes it in the OS, the app follows.
- **`setLanguage`** runs the script again in the new language, as a [hot reload](behavior.md#what-a-hot-reload-keeps)
  does: `state {}` values, and the scroll of views with an `id`, are kept. The choice isn't saved. Keep it in
  [`ui.storage`](#storage) and start with it; a choice made while the app runs isn't undone by that call:

  ```lua
  ui.app { org = "MyCompany", app = "MyApp" }
  setLanguage(ui.storage.read("language")) -- nil the first time: the system's

  Button { text = "Українська", onClicked = function()
      ui.storage.write("language", "uk")
      setLanguage "uk"
  end }
  ```

- **Plurals.** A translation that depends on `n` is a table of forms: `zero`, `one`, `two`, `few`, `many`, `other`, by the
  rules of Unicode CLDR for the language (Ukrainian: `one` 1, 21; `few` 2-4, 22; `many` 0, 5-20; `other` 1.5). A form left
  out falls back to `other`, then `many`. English has its own in `translations/en.lua`:
  `["{n} files"] = { one = "{n} file", other = "{n} files" }`.
- **Choices.** The options of a `ComboBox`, `SegmentedButton` or `RadioGroup` get an explicit `value`, so a state or
  a saved setting doesn't depend on the language: `options = { { tr "Small", value = "small" } }`
  ([choosing by value](elements.md#choosing-by-value)).
- **A word with two meanings** ("Open", a button and a status): give one a key of its own, `tr "Open (status)"`, and say
  in `en.lua` too what it shows: `["Open (status)"] = "Open"`.
- **imlui's own texts** are translated by the same file, with the app's: `Copy`, `Select all` (a selectable `Text`'s
  menu), `Minimize`, `Maximize`, `Restore Down`, `Close` (a `TitleBar`'s buttons), `Hex` (the color picker), and the date
  and time pickers': `OK`, `Cancel`, `Clear`, `AM`, `PM`, `Go to today`, `Enter time`, `Hour`, `Minute`, `Second`,
  the months (`January`...) and weekdays (`Sunday`...), and their short names (`Jan`..., `Sun`...; left out, the first
  letters of the full ones). Names count once all twelve, or all seven, are there. [`dateLocale`](#datelocalet---locale)
  goes over them. The [terminal's file dialogs](terminal.md#file-dialogs) have more, listed as `filePickerTexts` in
  `src/imlui/language/own_texts.cppm`: `Open`, `Save`, `Choose`, `Name`, `An empty folder`, `Replace the file?`...
- **What is missing.** `imlui_rc`, the build's resource tool (in the build's `bin` folder), lists the texts each file
  lacks, with the line that shows them, ready to paste, and the ones no script uses any more. It fails when one is
  missing, for CI:

  ```
  > imlui_rc --translations src/resources/resources.lua
  translations/uk.lua: 1 of 40 texts not translated:
      ["Delete"] = "", -- views/list.lua:12
  ```

  A translation that is `""` counts as missing. It reads the texts from the scripts, so `tr(title)` can't be checked:
  write the text inside `tr()`.
- **Fonts.** A letter the font lacks shows as `?`. The fonts of both designs have Latin, Greek, Cyrillic and
  Vietnamese. For another script (Chinese, Japanese, Korean) the app brings a font, as a
  [`fallback`](theming.md#fonts). Right-to-left and joined scripts (Arabic, Hebrew, Hindi) need the
  [`textshaping` feature](features.md#textshaping) and a font in `fallback` that has them; with it a `Text`, a label
  or a button draws them right, rich text and a `TextField` not yet, and a layout isn't mirrored for right to left.
- **A wrong file** is reported like a script error, and its texts show in English.

A UI test runs in English whatever the machine's language is; `--language uk` runs the tests in another
([UI tests](ui-tests.md)).

## Timers and frames

Frames are **rendered on demand** (see [When a frame is drawn](behavior.md#when-a-frame-is-drawn)): after input, while an animation
or indeterminate indicator is moving, when a timer comes due, and when a script asks for one. When nothing changes,
the app sleeps. Timers run at the start of a frame, and the engine wakes up for the next one, so an interval keeps
its rate even with no input. An interval's periods start where the last one ended, not at the frame that ran it,
so it doesn't drift; a frame more than a period late runs it once and skips the missed ones. Timers due in the same
frame run in the order they came due (then the order they were set). Callbacks may add or clear timers. A callback
that raises an error is reported (with a traceback) in the error overlay; the other timers and callbacks of that
frame still run.

Timers and `onFrame` callbacks set up inside a component instance or delegate run in its id scope and belong to it,
like [watchers](#watchstate-key-fn---stop): once its elements are collected, they stop (an interval no longer fires,
a frame callback no longer runs). Set up at app level, they run until cleared or stopped. The timers behind `sleep`
and `timeout` are the exception: they belong to their futures (see [Async](#async)).

| Function | Description |
|---|---|
| `setTimeout(fn, ms) -> id` | Calls `fn()` once after `ms` milliseconds (`nil` or `0`: on the next frame). `ms` must be a finite number `>= 0`: a negative, infinite or NaN delay raises an error (it would never fire). |
| `setInterval(fn, ms) -> id` | Calls `fn()` every `ms` milliseconds. `ms` must be a positive, finite number: `nil`, `0`, a negative or a non-finite interval raises an error (it would fire every frame and keep the app rendering). |
| `clearTimer(id)` | Cancels a timeout or interval. `nil` (a handle that was never set) is ignored. |
| `onFrame(fn) -> stop` | Calls `fn(time)` at the start of every **rendered** frame, after the timers. Call the returned `stop()` to remove it (also from inside `fn`). |
| `requestFrame(ms?)` | Asks for a frame now, or after `ms` milliseconds (a finite number; `math.huge` or NaN raise an error). Call it from `onFrame` (or a binding) while something you draw keeps changing on its own. |

`setTimeout`, `setInterval` and `onFrame` raise an error at the call when `fn` isn't a function
(`setTimeout: a function expected, got nil`), as `watch`, `connect` and `async` do.

Anything that changes because of a click, a key or a timer needs nothing extra. Only state that changes by
itself over time, such as a binding that reads `time()`, needs `requestFrame()`, a timer, or a `Canvas` with
`animated = true`.

```lua
local id = setInterval(function() s.seconds = s.seconds + 1 end, 1000)
setTimeout(function() clearTimer(id) end, 10000)
```

For a timer declared as an element, see the [`Timer` element](elements.md#timer).

### `shortcuts([element]) -> list`

The [`Shortcut`](elements.md#shortcut) elements of the last frame rendered, in tree order, for a hint bar or a help
screen (a ready-made hint line is the [`KeyHints`](elements.md#keyhints) element, `FEATURES keyhints`):

- **`shortcuts()`**: those that would fire now: enabled, in the top layer of keys or with `scope = "app"`, and not on
  a key that something else keeps at the moment ([a focused control](elements.md#shortcut), a text field being typed in,
  an open menu its Escape). Hint-only ones (without `onActivated`) are listed too, marked.
- **`shortcuts(element)`**: the enabled ones of the layer `element` renders in (a hint bar in a dialog lists the
  dialog's), while that layer is on top also without the kept keys.
  The layer is known once the element rendered after the first call: until then (one frame, which is asked
  for) the list is empty.

Each entry is a table:

| Field | What |
|---|---|
| `keys` | the chords as written, a list, without those kept by something else; the first is the one to show |
| `hint`, `keyLabel`, `description` | the props, `nil` when unset (or `""`, or `hint = false`) |
| `priority` | the prop (a number) |
| `scope` | `"layer"` or `"app"` |
| `hintOnly` | `true` for one without `onActivated` |
| `element` | the `Shortcut` element |
| `run` | a function that calls its `onActivated` (a hint bar's button that does what the key does); `nil` for a hint-only one |

The list is read from the last frame, so a call during a frame sees the frame before. When it changes (a dialog
opened, a `hint` binding changed), imlui renders one more frame, so what shows it is current.

```lua
for _, s in ipairs(shortcuts()) do
    if s.hint then print(s.keyLabel or s.keys[1], s.hint) end
end
```

### `keyLabel(keys) -> string`, `keyParts(keys) -> list`

A key chord as the user presses it, where the app runs: for a hint line, a help screen, a button's tooltip. `keys` is
written as for a [`Shortcut`](elements.md#shortcut), so an app can name a key once and both bind and show it:

```lua
local HELP = "Shift+Slash"
Shortcut { HELP, onActivated = showHelp }
Text { keyLabel(HELP) .. " help" }          -- "? help"
keyParts("Ctrl+Shift+S")                     -- { "Ctrl", "Shift", "S" }: one keycap each
```

- **`keyLabel`** gives one string, the keys joined by `+` (on a Mac without a separator); **`keyParts`** the same keys
  apart, modifiers first, for a look that draws each as a keycap. A chord they can't read raises an error at the call,
  (`keyLabel: 'Ctrl+Nope': unknown key 'Nope'`).
- **Where the app runs** picks the style: in a terminal (the `tui` backend, and a UI test run with `--backend tui`:
  the same as `inTerminal` and the key hints say) the keys are what is typed there; in a window keycaps; in a window on macOS the modifier symbols `⌃⌥⇧⌘` (Ctrl, Alt, Shift, Cmd), in that order, before the
  key.
- **Shift with a symbol key** (a digit or punctuation) is the character it types, with no Shift: `"Shift+Slash"` is
  `?`. In a window it is the user's keyboard layout's (on a German one `"Shift+7"` is `/`); in a terminal, whose input
  reads characters as on a US keyboard, and without a layout to ask (the test harness), the US layout's.
- **Modifiers** come in the order Ctrl, Shift, Alt, Super; Super is `Win` on Windows and `Super` elsewhere, `⌘` on a
  Mac.

| `keys` | Terminal | Window (Windows, Linux) | Mac |
|---|---|---|---|
| `Shift+Slash` | `?` | the layout's shifted character (`?` on a US one) | `?` |
| `R`, `Shift+R` | `r`, `R` | `R`, `Shift+R` | `R`, `⇧R` |
| `Ctrl+S`, `Ctrl+Shift+S` | `Ctrl+S`, `Ctrl+Shift+S` | `Ctrl+S`, `Ctrl+Shift+S` | `⌃S`, `⌃⇧S` |
| `Cmd+S` (`Super+S`) | `Win+S` on Windows, `Super+S` elsewhere | same | `⌘S` |
| `Escape`, `PageUp`, `PageDown`, `Delete`, `Insert` | `Esc`, `PgUp`, `PgDn`, `Del`, `Ins` | same | same |
| `UpArrow`, `DownArrow`, `LeftArrow`, `RightArrow` | `↑`, `↓`, `←`, `→` | same | same |
| `Enter`, `Tab`, `Backspace` | `Enter`, `Tab`, `Backspace` | same | `↩`, `⇥`, `⌫` |
| `Space`, `F5`, `Home` | `Space`, `F5`, `Home` | same | same |
| `Slash`, `Ctrl+Equal` | `/`, `Ctrl+=` | the layout's character (`/`, `Ctrl+=` on a US one) | as in a window |
| `Keypad7`, `KeypadAdd` | `Num 7`, `Num +` | same | same |
| `Ctrl+WheelUp`, `Ctrl+WheelDown` | `Ctrl+Wheel↑`, `Ctrl+Wheel↓` | same | `⌃Wheel↑`, `⌃Wheel↓` |

A letter in a terminal is the character typed, lowercase without Shift, as a capital is another key there; with Ctrl,
Alt or Super it is a keycap again (`Ctrl+S`).

### `onQuit(fn) -> stop`

Calls `fn()` once when the app is about to quit: the window's close button, `window:close()`, Alt+F4, the OS ending
the session. It runs after the last frame, with the window and the Lua state still there, so it can read the window
and save what it wants kept:

```lua
local doc = state { text = "" }
onQuit(function()
    ui.storage.write("draft.txt", doc.text)
end)
```

A [`savedState`](#savedstatefile-defaults---proxy) saves itself after these callbacks, with what they changed, and
[`ApplicationWindow { persist = true }`](elements.md#applicationwindow) saves the window's size, maximized, fullscreen
and zoom: neither needs an `onQuit`. A UI test checks what an app saves here with
[`t:quit()`](ui-tests.md#what-an-app-saves-when-it-quits).

The callbacks run in the order they were added; one that raises an error is reported and the others still run. Not
on a hot reload (the app goes on), and not when the process is killed or crashes. On a phone, save in
[`onBackground`](#onbackgroundfn-onforegroundfn-onlowmemoryfn---stop) too: Android kills a backgrounded app without a
quit. Scoped like `onFrame`: at app level
until `stop()` or the next reload, inside a component instance or delegate dropped with it.

### `onBack(fn) -> stop`

Calls `fn()` when **Back** is pressed and nothing in the UI took it. Back is Android's Back button or back gesture, or
a keyboard's Browser Back key on a desktop (the key `AppBack`). One press does one thing, the first of these that
applies (innermost first):

1. a text field being typed in stops (its text is kept);
2. else the top menu, `ComboBox` list or other popup closes;
3. else the top-most open [`Dialog`](elements.md#dialog),
   [`ModalNavigationDrawer`](elements.md#modalnavigationdrawer) or [`BottomSheet`](elements.md#bottomsheet) closes, as
   on Escape;
4. the `onBack` handlers run, the newest first, until one returns `true`;
5. none did: the platform's default. On **Android** the app goes to the background, as Android's own apps do from
   their first screen: [`window:minimize()`](#the-window), the app kept in memory, and back as it was when the
   user returns. On a **desktop** nothing happens (Back never quits).

`fn` returns `true` when it handled Back, for example by going back a page; anything else (`false`, `nil`) passes it
on to the handler set before it, and then to the default:

```lua
local s = state { page = 1 }
onBack(function()
    if s.page == 1 then return false end -- the first page: Android leaves the app
    s.page = 1
    return true
end)
```

Set inside a component instance or delegate, a handler runs in its id scope and is dropped with it, so a page can
handle Back while it is shown; at app level it lasts until `stop()` or the next reload. A handler that raises an error
is reported and passes Back on. Escape is not Back: it closes dialogs, drawers and menus as it always did and never
calls `onBack`. A [`Shortcut { "AppBack" }`](elements.md#shortcut) that would fire takes the press before all of this. On
Android the soft keyboard takes the Back that hides it: the app sees no press then. In a test, inject the key:
`native.injectKey("AppBack", true); native.injectKey("AppBack", false)`, or `t:press("AppBack")` in a
[UI test](ui-tests.md).

### `onBackground(fn)`, `onForeground(fn)`, `onLowMemory(fn) -> stop`

A phone's OS runs an app through a lifecycle a desktop doesn't have. These call `fn()` at its events:

| Function | When |
|---|---|
| `onBackground(fn)` | The app left the screen (the home button, another app in front, the screen turned off). **Android may kill a backgrounded app without any quit event**, so `onQuit` may never run: save what must survive here. It runs at once, before the OS gets to block or kill the app; `ui.storage` writes are synchronous, so what it writes is on the disk when it returns. Then imlui saves what it held back itself (the [`savedState`](#savedstatefile-defaults---proxy)s, a `DockSpace`'s [arrangement](elements.md#saving-the-arrangement), the window of `ApplicationWindow { persist = true }`). From then on no frame is rendered, whatever asks for one: timers, `onFrame` and animations wait. |
| `onForeground(fn)` | The app is back on the screen; a frame follows (the whole UI laid out again: the screen may have rotated meanwhile). Timers that came due meanwhile fire on it. |
| `onLowMemory(fn)` | The OS is short of memory (it may kill the app next). Drop what the app can rebuild: caches of its own, data it can load again. imlui then trims its own caches (the [layout cache](architecture.md#layout), images not on screen, ...), compacts the font atlas and runs a full Lua collection, and logs what that freed. |

```lua
local doc = state { text = "", page = 1 }
onBackground(function()
    ui.storage.write("draft.lua", ("{ text = %q, page = %d }"):format(doc.text, doc.page))
end)
onLowMemory(function() thumbnails = {} end) -- rebuilt as they are needed
```

They run in the order they were added; one that raises an error is reported and the others still run. Scoped like
`onFrame`: at app level until `stop()` or the next reload, inside a component instance or delegate dropped with it.
On a desktop none of them is called (the OS has no such events; a minimized window isn't in the background). When
the OS ends the app (Android destroys its activity), the `onQuit` callbacks run at once, as a last chance, and the
loop quits. `native.injectLifecycle(event, ms?)` simulates the events, for [UI tests](ui-tests.md) and tools.

### Transitions

The common `transition` prop animates an element's props to whatever their values or bindings resolve to, frame by
frame, with no timer or `requestFrame()` of your own: the frames are requested while something moves, and the app
idles once it settles.

```lua
local s = state { open = false }
Card {
    height     = function() return s.open and 320 or 120 end,
    opacity    = function() return s.open and 1 or 0 end,
    transition = { height = { duration = 250, easing = "inOutCubic" }, opacity = 150, offsetY = { spring = true } },
}
```

Each entry is a duration in ms (the `"standard"` easing), `{ duration = ms, easing = name }`, a spring
(`{ spring = true }`, or `{ stiffness = 170, damping = 1 }`), or `false`; `default = ...` covers every animatable
prop the table doesn't name. The easings (`Easing` in the editor definitions): `"linear"`, `"inQuad"`, `"outQuad"`,
`"inOutQuad"`, `"inCubic"`, `"outCubic"`, `"inOutCubic"`, `"outBack"`, `"standard"`. A tween is at most 60 s; a
new value while it moves bends its curve and keeps its progress; for a value that changes all the time a spring suits
better. `spring = false` makes an entry a tween whatever else it says. Animatable: the visual props, `width`/`height`
between fixed sizes, and a type's float, double and color props (a theme switch makes colors jump), except those an in-between value means nothing for (a
`Slider`'s `min`/`max`/`stepSize`, an index, an interval: `default` skips them, an entry for one is reported). A
widget's own write-back (a `bind()` it writes) isn't eased, and the script's state always holds the target, not the
eased value. Details and limits: [Transitions](elements.md#transitions).

`enter` and `exit` animate an appearance and a removal: the values a visual element's visual props start from when
it appears (`visible` turns true, its first frame, added by an `If`, `Loader` or `Repeater`), and the values they move
to before it goes (`visible` turns false, taken out by one of them). An exiting element keeps its slot, takes no
input, and is removed once its props settle (at most 2 s); shown again meanwhile, it turns around. `enterOnStart =
false` skips the enter on the tree's first frame (the app's start, a hot reload), which plays it by default.

```lua
Card { visible = function() return s.open end,
       enter = { opacity = 0, offsetY = 12 }, exit = { opacity = 0, scale = 0.95 },
       transition = { opacity = 150, offsetY = { spring = true }, scale = 120 } }
```

Details and limits: [Enter and exit](elements.md#enter-and-exit).

## Async

A **future** is a value that arrives later: a C++ method's result ([`imlui::Future<T>`](extending.md#futures)),
`sleep(ms)`, an async function's result, `future()`. An **async function** runs in a coroutine and waits for futures
with `await` without blocking the UI: the coroutine yields, frames keep rendering, and it resumes on the main thread
when the future settles.

```lua
local s = state { status = "idle" }

local refresh = async(function()
    s.status = "loading"
    local ok, err = pcall(function()
        local report = await(backend:fetch("https://example.com/report")) -- a C++ Future<Report>
        s.title = report.title
        await(sleep(500))
    end)
    s.status = ok and "done" or ("failed: " .. tostring(err))
end)

Button { text = "Refresh", onClicked = refresh } -- the handler returns a future; nobody needs to keep it
Text { text = function() return s.status end }
```

| Function | Description |
|---|---|
| `async(fn) -> function` | Calling the result runs `fn(...)` in a new coroutine and returns a future of `fn`'s results (as soon as `fn` first awaits, or returns). An error `fn` raises fails the future. The coroutine runs in the [scope](#element-ids) the function was called in, like a timer. |
| `await(f) -> values...` | Only inside an async function (raises otherwise, also in a plain coroutine inside one). Waits until future `f` settles and returns its values, or raises its error: a Lua error, catchable with `pcall(await, f)`, `"cancelled"` for a cancelled future. A value that isn't a future is returned as it is. |
| `sleep(ms) -> future` | Done after `ms` milliseconds, a timer like `setTimeout` (same check on `ms`). Cancelling it clears the timer. The timer belongs to the future, not to the [scope](#element-ids) it was made in (see the lifetime note below). |
| `all({f1, f2, ...}) -> future` | The list runs to `list.n` when it has one (`table.pack(...)`), else to its largest index: a `nil` among the inputs is a value, not the end (`#{ a, nil, c }` would be 1). Done with the list of their values (the first value of each, in order, `n` = the count) once all are; failed or cancelled like the first input that fails or is cancelled. Values that aren't futures are taken as they are. When an input fails or is cancelled, the other inputs are **released** (each one nothing else consumes is cancelled), as they are when `all`'s future is cancelled. |
| `timeout(f, ms) -> future` | Settles like future `f` (all its values, its error, its cancellation; its progress is forwarded), unless `f` is still pending after `ms` milliseconds (a timer like `sleep`'s, same check on `ms`): then it fails with `"timed out after <ms> ms"` and **releases** `f` (cancelled unless something else consumes it). Cancelling it clears the timer and releases `f`. |
| `race({f1, f2, ...}) -> future` | Settles like the first of them to settle, **whichever way** (done with all its values, failed or cancelled). An input settled already, or a value that isn't a future (`nil` included: the list runs to `list.n`, else to its largest index, as `all`'s), wins at once (the first in order). The others are then released, as they are when the race is cancelled. An empty list gives a cancelled future. |
| `future() -> f` | A pending future the script settles: `f:resolve(values...)`, `f:reject(err)` (each returns whether it settled it; only futures made by `future()` take them); `f:report(p)` reports its progress. |

A future `f`:

| Field / method | Description |
|---|---|
| `f.state` | `"pending"`, `"done"`, `"failed"` or `"cancelled"`. Bindings read it like any field; settling a future requests a frame, so they update. |
| `f.value` | The first value, once done. |
| `f.error` | The error, once failed; `"cancelled"` once cancelled. |
| `f.progress` | The last progress reported while pending (a number, by convention 0..1), or `nil` before the first. Reporting requests a frame, so bindings update. A C++ job's reports are coalesced: at most one per loop iteration, the latest. |
| `f:next(onValue, onError) -> future` | When `f` is done, `onValue(values...)`; when it failed, `onError(err)`. The new future settles with what the handler returns (a future it returns is followed) or fails with what it raises. A missing handler passes the outcome on. When `f` is cancelled, the new future is cancelled (no handler runs). When the new future is cancelled first, its handlers don't run either, also once `f` settles (something else kept `f`). A handler that cancels the new future itself and returns a future releases that one (cancelled when nothing else consumes it). Handlers run in the scope `next` was called in. |
| `f:catch(onError) -> future` | `f:next(nil, onError)`. It doesn't see cancellation: that isn't an error. |
| `f:cancel() -> boolean` | Settles a pending `f` as cancelled (a future from C++: its C++ side first, so its C++ `onSettled` handlers have run and a `pending` property backed by it reads `false` when the Lua awaiters and handlers run), which cancels the futures `next`/`catch` made from it, and stops what it waits on: the C++ work behind it (its stop token), a `sleep`'s timer, an async function (it never resumes; its to-be-closed variables are closed). What it waits on as a consumer (`next`'s source or the future its handler returned, what an async function awaits, `all`'s inputs) is **released**: cancelled when nothing else consumes it. `false` when `f` already settled. A future from C++ that another Lua state holds too (pushed into the new state of a hot reload) is cancelled there as well. |
| `f:onProgress(fn) -> f` | Calls `fn(progress)` at each progress reported from now until `f` settles (`f.progress` is the current one). Returns `f`, to chain: `backend:fetch(url):onProgress(show):next(use)`. `fn` runs in the scope `onProgress` was called in. Progress isn't forwarded through `next`. |
| `f:report(p) -> boolean` | Only for a future made by `future()`: reports progress `p` (a number; one that isn't a number, `0/0`, doesn't reach a C++ future that adopted `f`). `false` once settled. |

```lua
backend:fetch(url)
    :next(function(report) return report.title end)
    :catch(function(err) return "unavailable: " .. tostring(err) end)
    :next(function(title) s.title = title end)

local report = timeout(backend:fetch(url), 5000) -- fails "timed out after 5000 ms"; the fetch is cancelled
local first = race({ backend:fetch(a), backend:fetch(b) }) -- the slower one is cancelled
local loading = all({ backend:fetch(a), backend:fetch(b) })
Text { text = function() return loading.state == "pending" and "Loading..." or "" end }
```

- **When code runs.** Handlers and resumed coroutines run synchronously when a future settles, on the main thread:
  a C++ future settles in a function posted to the main loop (outside a frame), `sleep` in its timer (at the start of
  a frame, in `ui.__tick`), a `future()` inside `resolve`/`reject`. `await` on a future that already settled returns
  at once, without yielding. Settling requests a frame, so what the resumed code changed is shown.
- **Unhandled rejections.** A future that fails while nothing takes its outcome (no `await`, `next`, `catch` or
  `all`, and no C++ `onSettled`) is reported in the error overlay at the start of the next frame, unless a handler was
  attached by then: `unhandled future rejection: <error>` (with the traceback of a Lua error). So an async function
  used as a handler (`onClicked = async(...)`) reports its errors like a plain handler. Cancelled futures are never
  reported.
- **Lifetime.** A task belongs to its future, not to the [scope](#element-ids) it runs in: an async function that a
  component instance or delegate starts keeps running after the instance's elements are collected, and finishes as
  usual (its to-be-closed variables are closed then). The timers of `sleep` and `timeout` belong to their futures
  too, unlike a `setTimeout` made in the instance, so an `await(sleep(ms))` there resumes. To stop the task with the
  instance, cancel its future (`f:cancel()`: it never resumes, and its to-be-closed variables are closed).
- **Cancellation.** Cancelling flows down a chain and, where nothing else waits, up: a cancelled future cancels what
  `next`/`catch` made from it, makes `all` over it cancelled, and raises `"cancelled"` in an `await` on it (catchable
  with `pcall`). Cancelling a future that consumes others releases them: a source with one consumer (a `next`, an
  `await`, an `all`, a `timeout`, a `race`, a C++ method that took it) is cancelled with it; with two, once both let
  go. Dropping a consumer isn't letting go: a `next` nobody keeps and a future a C++ method dropped still count. A
  `timeout` that fires and a `race` that is decided release their inputs the same way. A C++ method that took the future
  and cancels it (a C++ `withTimeout` or `race` does) cancels it outright. Cancelled futures are never reported.
- **Long-pending futures.** What a consumer that settled (a `timeout` that fired or was cancelled, a cancelled `next`,
  a decided `race`) left on a future still pending is dropped: a `setInterval` that calls `timeout(ready, 50)` for hours
  on a future that stays pending keeps about the handlers of the consumers still waiting, not one per call. The same
  holds for a future passed to C++ methods over and over: the C++ futures the methods dropped are let go.
- **Futures as C++ arguments.** A method declared with an `imlui::Future<T>` parameter takes any future (`lab:after(f)`);
  it settles from this one (its first value converted to `T`; one that doesn't convert fails the C++ side with
  the field path). Passing a future counts as handling its rejection. A `Future<void>` parameter takes every future
  and ignores its values. See [Extending](extending.md#lua-futures-as-arguments).
- **Futures from C++.** A C++ future's value is converted to Lua when it settles. A value whose conversion raises or
  throws (a custom `LuaConvert<T>::push`, out of memory) fails the Lua future with that error instead
  (`Future value: <what>` for a C++ exception), while the C++ side stays done.
- **Hot reload.** Futures and coroutines belong to the Lua state and die with it. A C++ future that settles after a
  reload settles only on the C++ side; a C++ future that was waiting on a Lua future is cancelled.
- `await` yields, so it works where a coroutine can yield: through `pcall`, `xpcall` and metamethods, not inside a
  C function such as a `table.sort` comparator (that raises `attempt to yield across a C-call boundary`, and the future
  isn't consumed; one that settled already needs no yield, so `await` returns its values there too). An async
  function's body must not call `coroutine.yield` itself (its future fails).

## Scaling and zoom

Sizes in scripts are in **dp**. One dp is `dpiScale()` pixels, where

`dpiScale() = contentScale() × window.zoom`

- `contentScale()` is the monitor's content scale (1.5 at 150 % Windows scaling). It follows the window when it
  moves to a monitor with a different DPI, and the theme is re-applied at the new scale.
- [`window.zoom`](#the-window) is a user zoom factor (1 = 100 %), for example from a settings slider. Writing it
  takes effect at the start of the next frame; it reads the value written until then. Clamped to 0.5..3.0.
  `window:zoomBy(steps)` zooms `steps` presets in, or out when negative: 50, 67, 75, 80, 90, 100, 110, 125, 150, 175,
  200, 250 and 300 %.

The root `ApplicationWindow`'s `width`/`height` are dp at 100 % zoom: they're multiplied by the content scale (not
by the zoom) when the native window size is set. A size that isn't a finite positive number is ignored, and one above
100000 dp is clamped to it. `window.width`/`height` are the layout's dp instead, at the zoom the window has: at 200 %,
an `ApplicationWindow { width = 800 }` reads `window.width == 400`, and `window.normalWidth == 800`.

| Function | Description |
|---|---|
| `dpiScale() -> number` | The effective dp → pixel factor. |
| `contentScale() -> number` | The monitor content scale. |

No key zooms an app by itself. An app that wants the usual ones binds them with
[`Shortcut`](elements.md#shortcut)s at the top of its tree, `scope = "app"` so they work under a dialog too:

```lua
ApplicationWindow {
    Shortcut { keys = { "Ctrl+Equal", "Ctrl+KeypadAdd", "Ctrl+WheelUp" }, scope = "app", -- Equal: the key with + on it
               onActivated = function() window:zoomBy(1) end },
    Shortcut { keys = { "Ctrl+Minus", "Ctrl+KeypadSubtract", "Ctrl+WheelDown" }, scope = "app",
               onActivated = function() window:zoomBy(-1) end },
    Shortcut { "Ctrl+0", scope = "app", onActivated = function() window.zoom = 1 end },
    -- the app's content
}
```

[In a terminal](terminal.md#keys-and-the-mouse) the zoom stays 1 (writing it and `window:zoomBy()` do nothing): the terminal
zooms by itself.

A slider works too:

```lua
Slider { value = bind(window, "zoom"), min = 0.5, max = 2, stepSize = 0.1 }
```

Applying the zoom on release instead avoids a jump: zooming moves the slider under the mouse while
you drag it.

## Pen and touch

The mouse, a pen and a finger all drive ImGui's mouse, so every widget works with each of them: a pen taps buttons and
drags sliders, and so does a finger. What differs:

- **A finger drags scrollable content.** A finger pressed on a [`ScrollView`](elements.md#scrollview) or a
  [`ListView`](elements.md#listview) and moved past 8dp scrolls it, and the content follows the finger. The item it
  pressed lets go (a button doesn't click, a text field stops selecting), and a [`Slider`](elements.md#slider) inside
  doesn't move until the drag turns out not to be a scroll (a horizontal drag in a vertical list), so a vertical drag
  doesn't nudge it sideways; a tap on it sets the value when the finger lifts. A fast release flings: the content
  keeps scrolling and slows down, until it stops, reaches an end, or a new press or the wheel stops it. Nested views:
  the innermost one that scrolls along the drag's main direction takes it, and at its end hands the rest of the drag
  (and of the fling) to the view around it. Past the last end the view stretches (Material) or shifts (Fluent) a
  little and springs back (its `overscroll` prop). The mouse and the pen never drag-scroll: they select and drag like
  a mouse.
- **A [`Canvas`](elements.md#canvas) gets every pointer.** `onPointerPressed`, `onPointerMoved` and
  `onPointerReleased(self, e)` follow a mouse button, the pen's tip (every pen sample, with pressure, tilt, rotation,
  slider and barrel pressure) or each finger; `onPointerHovered` and `onPointerLeft(self, e)` the mouse, or the pen
  in range above the tablet (with its distance), moving over it without pressing; and `onGesture(self, g)` two
  fingers' pinch, rotation and pan. A canvas with any of the pointer or gesture handlers keeps the fingers that land on
  it: the `ScrollView` around it doesn't scroll or zoom with them.
- **Pinch-to-zoom elsewhere: a zoomable [`ScrollView`](elements.md#scrollview).** `ScrollView { zoomable = true,
  zoom = bind(s, "zoom") }` (a `ListView` too) turns two fingers' pinch into its two-way `zoom`, panning with their
  center and keeping the content under them in place (only fingers that landed on the view count); its content reads
  `zoom` for its sizes, so layout and clicks stay exact (nothing is scaled as pixels). A trackpad's system pinch over
  it zooms about the mouse, unless the innermost element under the mouse takes it: a `Canvas` with `onGesture` gets
  it instead, as with fingers. Ctrl + mouse wheel over it zooms it about the mouse as well (1.2 per notch; the
  innermost zoomable view under the mouse takes it, and the app's `Shortcut { "Ctrl+WheelUp" }` doesn't fire). Without
  `zoomable`, a two-finger drag on a scroll view scrolls it with the first finger, and pinch and rotation are reported
  only to a `Canvas` (`onGesture`).

```lua
local strokes = {}
Canvas { height = 400,
    onPointerPressed = function(_, e) strokes[#strokes + 1] = { e.x, e.y, w = { e.pressure } } end,
    onPointerMoved = function(_, e)
        local s = strokes[#strokes]
        s[#s + 1], s[#s + 2] = e.x, e.y
        s.w[#s.w + 1] = e.pressure        -- 1 for the mouse and most fingers, 0..1 for a pen
    end,
    onPaint = function(_, p)
        for _, s in ipairs(strokes) do p:polyline(s, "primary", 1 + 4 * s.w[#s.w]) end
    end }
```

Outside a canvas, `native.pen()` and `native.touches()` read the pen and the fingers as this frame's events left
them ([below](#native)).

**Nothing stays hovered after a tap.** When the finger that drives ImGui's mouse lifts, the mouse goes away (it has no
position) on the next frame: the release itself is handled where the finger was, so the tap clicks, a drag flings and
a long press ends as before, and then nothing keeps its hover look or its tooltip, as on any touch UI. A mouse and a
pen stay where they are.

## Snackbar

### `snackbar(text, opts?)`

Shows a brief message at the bottom of the window. There is one app-wide snackbar, and a new call replaces the
current message. It's rendered as an overlay above everything else, inside the [safe area](elements.md#the-safe-area)
(above a phone's gesture or navigation bar) and above a bottom [`NavigationBar`](elements.md#navigationbar), never over
it.

| Option | Default | Meaning |
|---|---|---|
| `action` | `""` | Action button label (none if empty). |
| `onAction` | `nil` | Called when the action is clicked. The snackbar then closes. |
| `duration` | `4000` | Visible time in ms (plus a short fade). |
| `closable` | `false` | Shows a close icon. |
| `body` | `""` | More text below the message: under design `"fluent"` the toast's body under its Semibold title; Material shows it as further lines of the message. |
| `intent` | `"info"` | `"info"`, `"success"`, `"warning"` or `"error"`: the toast's icon and its color under design `"fluent"`, the bar's color (`primary`, `success`, `warning`, `error`) under `"terminal"`. Material's snackbar has no intents and ignores it. |

```lua
snackbar("Message archived", { action = "Undo", onAction = function() restore() end })
snackbar("Upload failed", { body = "The server didn't answer.", intent = "error", action = "Retry", onAction = retry })
```

## Logging

Logging goes through imlui's logger on the C++ side (`imlui.log`, [Development](development.md#logging)), with the source tag `[lua]`.

| Function | Description |
|---|---|
| `log.trace/debug/info/warn/error(fmt, ...)` | `string.format(fmt, ...)` when arguments are given, otherwise `tostring(fmt)`. At a level that's off (the host's `log::setLevel`; debug and up by default) the message isn't built: no `string.format`, no `__tostring`. `print(...)` logs at info the same way. |
| `log.enabled(level) -> bool` | Whether `log[level]` logs (`"trace"`, `"debug"`, `"info"`, `"warn"`, `"error"`): check it before gathering an expensive message. |
| `print(...)` | In UI scripts, logs its tab-joined arguments at info level. |

```lua
log.info("loaded %d items", #items)
log.warn("slow frame")
```

Script errors are logged at error level automatically.

## Misc

| Function | Description |
|---|---|
| `time() -> seconds` | Seconds on the app clock (monotonic, counted from its first use; current between frames too). The timers, `Timer` and the snackbar run on it. |
| `deltaTime() -> seconds` | Duration of the last frame. |
| `fps() -> number` | Current frame rate (ImGui's moving average). |
| `isDark() -> bool` | Whether the current theme is dark. |
| `isHighContrast() -> bool` | Whether the current theme is a [high-contrast](theming.md#high-contrast) one: the app's own colors should be roles then. |
| `isReducedMotion() -> bool` | Whether the UI moves [without animations](theming.md#reduced-motion): what the app draws by the clock should hold still then. |
| `features() -> { name, ... }` | See [Optional features](#optional-features). |
| `iconPacks() -> { name, ... }` | The icon packs the app links, in the order a plain icon name tries them after the design's own pack: `{ "material", "fluent" }` in an app built with `SKINS material fluent`, `{ "fluent" }` in one built with `SKINS fluent`, plus any pack the host added. See [Icons](theming.md#icons). |
| `hasIcon(name) -> boolean` | Whether icon `name` draws: a plain name (`"home"`, looked up in the theme's `icons` map as an app's names are, then in the design's pack, then in the others, each by its own names) or a qualified one (`"fluent:dismiss"`, that pack's own glyph only). An icon that doesn't resolve still takes its room and draws a small placeholder box, so check with `hasIcon` before showing an optional one. |
| `imguiVersion() -> string` | Dear ImGui version, for example `"1.93.1"`. |
| `renderer() -> table?` | The [renderer](architecture.md#renderers) the window runs on, as it started (`renderer = "auto"` picks one per platform, and one that doesn't start falls back to the other): for an "about" screen, diagnostics, or to adapt. `{ api, backend, version, device, requested, fallback }`: `api` is `"opengl"` (OpenGL, or OpenGL ES on Android) or `"gpu"` (SDL_GPU); `backend` what it draws with: `"opengl"`, `"opengles"`, or the SDL_GPU driver, `"direct3d12"`, `"vulkan"`, `"metal"` (the `renderer` prop's value for it; SDL's name for a driver added later); `version` the driver's version as the API reports it (`GL_VERSION`; SDL_GPU's driver version where SDL can tell) and `device` the GPU's name, each absent when unknown; `requested` the `renderer` asked for (the prop, or `IMLUI_RENDERER`), `"auto"` included; `fallback` whether that one didn't start and this is the other. `nil` before the window opens, so while the script first loads (the window opens after it, with the renderer it asks for: read it in a binding, a handler or `onFrame`), and without a window ([UI tests](ui-tests.md), the test harness). It doesn't change while the app runs. |
| `quit()` | Ends the frame loop and exits. |
| `reload(opts?)` | Reloads the script before the next frame (like saving a file). The states keep their values ([State across a hot reload](#state-across-a-hot-reload)); `reload { fresh = true }` starts them from their initial values. A reload that fails keeps the old UI and undoes what the failed script set while loading: the theme, the date locale, the title, the zoom, the window size and culling stay as they were. |
| `setCulling(on)` | Turns [culling](architecture.md#culling) on or off for every container (on by default, and again after a reload). Off, every child renders every frame, also those scrolled out of view: for debugging and comparison. A single container takes `cull = false`. |
| `culling() -> bool` | Whether culling is on. |
| `openUrl(url) -> boolean` | Opens `url` with the system: a web page in the browser, another scheme (`mailto:`) or a file in the app for it, as a `Link` does. Returns whether the system took it; anything but a string (or `""`) raises an error. It opens whatever it gets, so check a URL that isn't yours first: `if url:match("^https?://") then openUrl(url) end`. |
| `textSize(text, style?, font?) -> w, h` | Size of `text` (a string or number; anything else raises an error) in dp, for a [text style](theming.md#typography) (default `"bodyLarge"`; any other value raises an error naming the styles), in a [named font](theming.md#fonts) when `font` is given. Uses the fonts in effect: right after `theme{}` the old ones until the next frame. A line is as high as the style's size, also in text with line breaks (a `Text` spaces them by the [line height](theming.md#typography)). |

An "about" line, with what `renderer()` gave on a Windows desktop with `renderer = "auto"`, then `"vulkan"`:

```lua
Text { text = function()
    local r = renderer()
    if not r then return "" end
    return ("%s %s (%s, %s)"):format(r.api, r.backend, r.device or "?", r.version or "?")
end }
-- { api = "opengl", backend = "opengl", device = "NVIDIA GeForce RTX 5070 Ti/PCIe/SSE2",
--   version = "3.3.0 NVIDIA 617.42", requested = "auto", fallback = false }
-- { api = "gpu", backend = "vulkan", device = "NVIDIA GeForce RTX 5070 Ti", version = "617.42.0.0",
--   requested = "vulkan", fallback = false }
```

> **Note.** The native title is the root `ApplicationWindow`'s `title` prop (re-read every frame, so it can be a
> binding), else the host's configured title (`"imlui"` by default). A root that isn't an `ApplicationWindow` shows the
> configured title.

## `native`

`native` (also `require "imlui.native"`) is the C++ library behind the functions above. The prelude wraps most of
it. The ones not wrapped are marked **native only**.

| Function | Description |
|---|---|
| `native.setTheme(t, script?) -> scheme` | Backs `theme()`. `script` is the full resource name of the script that declared the theme (`"app:/main.lua"`): relative font names resolve against its folder. |
| `native.schemeFor(t) -> scheme` | Backs `schemeFor()`. |
| `native.scheme() -> scheme` | Backs `scheme()`. |
| `native.isDark() -> bool` | Backs `isDark()`. |
| `native.isHighContrast() -> bool`, `native.isReducedMotion() -> bool` | Back `isHighContrast()` and `isReducedMotion()`. |
| `native.refreshDefaultTheme()` | **Native only.** Makes the theme of a script that sets none again, for the OS's contrast now (`ui.__systemColors`). |
| `native.features() -> { name, ... }` | Backs `features()`. |
| `native.registerDesign(name, t, script?, source?) -> true \| false, error` | Backs `registerDesign()`: registers the design, or returns false and the error of a call that registers nothing (`registerDesign()` raises it). `script`: the full resource name relative font names resolve against; `source`: the registering script, what `designs()` reports (nil: not known). A `name` that isn't a string raises. |
| `native.designs() -> { ... }` | Backs `designs()`. |
| `native.tokensOf(design) -> { ... }` | Backs `tokensOf()`. |
| `native.designFollowsSystem(name?) -> bool` | Whether design `name` (nil: the default one) gives a theme with no `dark` the OS's mode (`registerDesign(name, { dark = "system", ... })`): `ui.__systemColors` makes such a theme again when the OS's mode changes. |
| `native.iconPacks() -> { name, ... }` | Backs `iconPacks()`. |
| `native.hasIcon(name) -> boolean` | Backs `hasIcon(name)`. |
| `native.systemColors() -> table` | Backs `systemColors()`. |
| `native.systemLanguages() -> { tag, ... }` | The languages the user prefers, best first (`"uk-UA"`). |
| `native.injectSystemLanguages(tags)` | **Native only.** Sets them as the OS would, for UI tests and tools; `nil` is the platform's again. |
| `native.languageChoice() -> tag, running`, `native.setLanguageChoice(tag, running)` | **Native only.** What `setLanguage` keeps over a reload, and whether it was called while the app runs. |
| `native.ownTexts() -> { text, ... }`, `native.setOwnTranslations(t)` | **Native only.** The texts imlui itself shows, in English, and their translations from the app's file. |
| `native.dateLocale(t?) -> locale` | Backs [`dateLocale`](#datelocalet---locale). |
| `native.injectDatePreferences(t)` | **Native only.** Sets what the OS prefers for dates and times, `{ firstDayOfWeek =, dateFormat =, hour24 = }` (a field left out: it doesn't say), for UI tests and tools; `nil` is the platform's again. |
| `native.injectSystemColors(t) -> changed` | **Native only.** Sets the system colors as the OS would, `t` in `systemColors()`'s shape (every palette with its 13 stops as `#hex`), for UI tests and tools; when they changed, the theme follows them as on a real change (`ui.__systemColors`) and a frame is asked for. In an app the platform's values come back when the OS reports a change or the app returns to the foreground. A malformed table raises an error. |
| `native.color(c) -> hex` | Backs `color.resolve`. |
| `native.tone(c, t) -> hex` | Backs `color.tone`. |
| `native.mix(a, b, t) -> hex` | Backs `color.mix`. |
| `native.alpha(c, a) -> hex` | Backs `color.alpha`. |
| `native.time() -> seconds` | Backs `time()`. |
| `native.deltaTime() -> seconds` | Backs `deltaTime()`. |
| `native.fps() -> number` | Backs `fps()`. |
| `native.dpiScale() -> number` | Backs `dpiScale()`. |
| `native.contentScale() -> number` | Backs `contentScale()`. |
| `native.setCulling(on)` | Backs `setCulling()`. |
| `native.culling() -> bool` | Backs `culling()`. |
| `native.safeArea() -> { top, right, bottom, left }` | Backs `safeArea()`. |
| `native.injectSafeArea(top, right, bottom, left)` | **Native only.** Sets the safe area's insets in dp from the next frame on, in place of the platform's, to lay an app out as a phone would (UI tests, a preview on a desktop); `native.injectSafeArea(nil)` gives the platform's back. A new Lua state (each UI test, a reload) starts without. |
| `native.keyboardInset() -> dp` | Backs `keyboardInset()`. |
| `native.injectKeyboard(dp)` | **Native only.** Brings up an on-screen keyboard `dp` high from the next frame on, in place of the platform's, to lay an app out as a phone does while typing (UI tests, a preview on a desktop): the work rect ends above it and the field being typed in scrolls into view; `native.injectKeyboard(nil)` gives the platform's back (none on a desktop). A new Lua state starts without. |
| `native.sizeClass() -> name` | Backs `sizeClass()`. |
| `native.sizeClassFor(w) -> name` | Backs `sizeClassFor()`. |
| `native.args` | Backs `args`: the program's arguments for scripts (a field, not a function). |
| `native.absolutePath(path) -> string \| nil` | Backs `absolutePath()`: `nil` for a path that isn't UTF-8 (Windows). |
| `native.screenshot(path) -> id` | Backs `screenshot()`: asks for the next presented frame as a PNG at `path`. Raises without a window (the test harness). |
| `native.screenshotResult(id) -> ok?, error?` | `nil` while request `id` is pending, then `true`, or `false` and why; forgotten once read. |
| `native.platform() -> name` | The OS the build targets, known at compile time. `ui.platform` is read from it once, when the library loads. |
| `native.permission(name) -> status \| nil, message` | Backs `permission()`: `nil` and the message for a name it doesn't know or the app didn't declare, which `permission()` raises at its caller's line. |
| `native.requestPermission(name) -> future \| nil, message` | Backs `requestPermission()`, likewise. |
| `native.openAppSettings(name?) -> bool \| nil, message` | Backs `openAppSettings()`, likewise. |
| `native.injectPermission(name, status, answer?)` | **Native only.** Makes `permission(name)` return `status` in place of the OS's (UI tests, a preview of a phone's states on a desktop). A request then settles at once with `answer` (default: `status`), which becomes the status, as if the user had answered the dialog; one on `"granted"` or `"blocked"` leaves it as it is, as on a device. `native.injectPermission(name, nil)` gives the OS's back. A new Lua state starts without. |
| `native.injectOpenAppSettings(on)` | **Native only.** With `true`, `openAppSettings(name?)` records `name` and returns `true` instead of opening the OS's settings (UI tests: nothing leaves the test); the record starts empty (each call with `true` empties it). `false` opens the real page again. A name it doesn't know still raises. A new Lua state starts without; the [UI test runner](ui-tests.md) turns it on for every test. |
| `native.openedAppSettings() -> {string \| false}` | **Native only.** What `openAppSettings` recorded while `injectOpenAppSettings(true)`, oldest first: the name, or `false` for a call without one. It keeps the last 64. |
| `native.notify(options) -> id \| nil [, message]` | Only with `FEATURES notifications`, like the five below. Backs `notify()`: `nil` alone when it can't show, `nil` and the message for a bad argument, an undeclared permission or an app without a name, which `notify()` raises at its caller's line. |
| `native.cancelNotification(id) [-> nil, message]` | Backs `cancelNotification()`, likewise. |
| `native.notificationTaps() -> list?` | **Internal.** The payloads of the notifications tapped since the last call (`false` for none), `nil` when there was no tap: `ui.__tick` runs the `onNotification` handlers with them. |
| `native.injectNotifications(on)` | **Native only.** Replaces the platform's notifications with an in-memory one (UI tests, tools): always available, shows nothing on the desktop; `native.injectNotifications(false)` gives the platform's back, and what the in-memory one showed is forgotten. A new Lua state starts without. |
| `native.injectNotificationTap(id) -> bool` | **Native only.** The user taps the notification `id`, as the platform reports it: its handlers run at the next frame. `false` when this run doesn't show a notification with that id. |
| `native.shownNotifications() -> list` | **Native only.** The notifications this run shows (shown, not cancelled, tapped or forgotten), oldest first: `{ { id, title, text, payload? }, ... }`. |
| `native.clipboardText()`, `native.hasClipboardText()` | Same as `clipboardText()` and `hasClipboardText()`. |
| `native.setClipboardText(text) -> bool \| nil, message` | Backs `setClipboardText()`: `nil` and the message for a bad argument, which the prelude raises at the caller's line. |
| `native.injectClipboard(on)` | **Native only.** With `true`, an in-memory clipboard, empty, in place of the system's, for scripts and for text fields (UI tests; the runner does it for every test). `false` or a new Lua state: the system's again. Without a window there is only the in-memory one. |
| `native.pickFile`, `native.pickFiles`, `native.pickSaveFile`, `native.pickFolder` | Back `pickFile()` and the others: the future, or `nil` and the message of a bad option, which the prelude raises at the caller's line. |
| `native.readFile(path)`, `native.writeFile(path, bytes)` | Back `readFile()` and `writeFile()`: the result, or `nil`, a message, and `true` when an argument was bad. |
| `native.injectGallery(folder)`, `native.savedToGallery()` | **Native only.** [`saveToGallery`](#saving-to-the-gallery) leaves the user's gallery alone and puts the files in `folder` (a full path), under its `Pictures` and `Videos`: `savedToGallery()` lists them, `{ path, name, album, size }` each, the first one first, and `move` moves a file there (UI tests, for every test, with a folder that is removed after it). `false` or a new Lua state: the user's gallery again. On Android and in a browser, whose galleries are no folders, saving fails with one. In a program with the `gallery` feature. |
| `native.injectFileDialogs(on)` | **Native only.** With `true`, the file dialogs are shown nowhere: one that the app asks for stays open until `answerFileDialog` (UI tests). `false` or a new Lua state: the system's again; an injected one still open is cancelled. |
| `native.openFileDialog() -> table?` | **Native only.** The injected dialog that is open: `{ kind = "file" \| "files" \| "save" \| "folder", filters, folder?, name?, title? }`, else `nil`. |
| `native.answerFileDialog(answer, error?) -> bool` | **Native only.** Closes the injected dialog: with a path, a list of paths, `nil` (the user cancelled), or `nil` and an error message (the system couldn't show it). `false` when none is open. |
| `native.keyLabel(keys) -> string`, `native.keyParts(keys) -> list` | Back `keyLabel()` and `keyParts()`: the label in the style of where the app runs (`imlui.input.key_label`), or an error naming what it can't read, which the prelude raises at the caller's line. |
| `native.inTerminal() -> bool` | Whether the host's renderer shows the app in a terminal's characters: what `inTerminal` starts as, and what `keyLabel()` follows. |
| `native.shortcuts(element?) -> list` | Backs `shortcuts()`: the Shortcut elements of the last frame, without the `run` functions. |
| `native.runShortcut(element) -> bool` | Backs `shortcuts()`' `run`: calls the Shortcut element's `onActivated`; `false` when it is gone. |
| `native.requestFrame(seconds?)` | Backs `requestFrame()`. Note: **seconds**, where `requestFrame` takes ms. |
| `native.textSize(text, style?, font?) -> w, h` | Backs `textSize()`. |
| `native.openUrl(url) -> boolean` | Backs `openUrl()`. |
| `native.quit()` | Backs `quit()`. |
| `native.reload()` | Backs `reload()`. |
| `native.imguiVersion() -> string` | Backs `imguiVersion()`. |
| `native.renderer() -> table?` | Backs `renderer()` (the host's `NativeHooks::renderer`). |
| `native.log(level, message)` | Backs `log.*`. `level` is `"trace"`, `"debug"`, `"info"`, `"warn"` or `"error"` (anything else logs at info). At a level that's off, `message` isn't converted (its `__tostring` doesn't run). |
| `native.logEnabled(level) -> bool` | Backs `log.enabled()`: whether `native.log(level, ...)` logs. |
| `native.elementRect(element, part?) -> x, y, width, height` | Backs `rectOf()`: the element's rect on the last frame rendered, in dp, or `nil`; with `part` (a string: `"action"`), the rect the element recorded for that part. |
| `native.injectMouse(x, y, down?, wheel?)` | **Native only.** Feeds ImGui a mouse event for scripted UI tests: position in window coordinates, an optional left-button state, and an optional vertical wheel delta. See [Development](development.md#scripted-ui-tests). |
| `native.injectKey(key, down, ctrl?, shift?, alt?)` | **Native only.** Feeds ImGui a key event for scripted UI tests, with the modifier states (sent first, so the key sees them). `key` is an ImGui key name, case-insensitive: `"Escape"`, `"Enter"`, `"Tab"`, `"Space"`, `"A"`..`"Z"`, `"0"`..`"9"`, `"F1"`..`"F12"`, `"Equal"`, `"Minus"`, `"LeftArrow"`, `"Keypad1"`, ..., or an alias (`"Esc"`, `"Return"`, `"Left"`/`"Right"`/`"Up"`/`"Down"`, `"Ctrl"`, `"Shift"`, `"Alt"`, `"="`, `"-"`). An unknown name raises an error. Starts the same settle period as real input. A press and a release sent together are seen in consecutive frames. |
| `native.injectLifecycle(event, ms?)` | **Native only.** Simulates the OS's lifecycle event `event`, `"background"`, `"foreground"`, `"lowMemory"` or `"terminating"`, after `ms` milliseconds (a C++ timer: it fires in the background too), else once the current call is over (between frames). In an app it goes through SDL as a phone's would (its event watch: no frame in the background, a frame when back); in the [UI tests](ui-tests.md)' harness the hooks and saves run before the next frame, and the frames go on as the test renders them. An unknown name or a negative delay raises an error. |
| `native.injectDeviceLoss(failures?)` | **Native only.** Simulates that the graphics device is lost (a driver update, a GPU reset), once the current call is over: the renderer starts again, after `failures` (default 0) tries that fail. With 7 or more it gives up, logs an error and the app quits. For tests and tools. Raises an error without a window (the [UI tests](ui-tests.md)' headless harness). |
| `native.injectText(text)` | **Native only.** Feeds ImGui typed characters (a UTF-8 string) for scripted UI tests, as a backend's text input event: the focused text field inserts them on the next frame. Keys that edit or move (`"Backspace"`, `"Enter"`, arrows) go through `injectKey`. A non-string raises an error. Starts the settle period. |
| `native.injectTouch(id, phase, x, y, pressure?)` | **Native only.** Feeds a finger event for scripted UI tests, as SDL sends one: `id` an integer finger, `phase` `"down"`, `"move"`, `"up"` or `"cancel"`, a position in window coordinates, `pressure` 0..1 (default 1). The first finger down while no other is also moves ImGui's mouse as a touch screen, like SDL's touch mouse, so widgets and touch scrolling see it; when it lifts (`"up"`, `"cancel"`) the mouse goes away after the release, as for a real finger, so nothing stays hovered. A bad argument raises an error. Starts the settle period. See [Development](development.md#scripted-ui-tests). |
| `native.injectDrop(phase, x, y, content?)` | **Native only.** Something another program drags over the window, for scripted UI tests (`t:drop`): `phase` `"over"`, `"drop"` or `"leave"` (no position), a position in window coordinates, and with `"drop"` what it is: `{ files = { paths } }` or `{ text = "..." }`. See [Drag and drop](elements.md#drag-and-drop). |
| `native.injectPen(x, y, opts?)` | **Native only.** Feeds one pen update for scripted UI tests, as SDL sends it, with the pen's mouse (the tip is the left button). `opts`: `down`, `pressure` (default 1 while down, 0 up), `tiltX`, `tiltY`, `rotation`, `distance`, `slider`, `tangentialPressure`, `eraser`, `barrel`; a field left out keeps its last value. `{ proximity = false }` takes the pen away (lifting it first). Starts the settle period. |
| `native.pen() -> table?` | **Native only.** The pen as this frame's events left it: `{ x, y, down, pressure, tiltX, tiltY, rotation, distance, slider, tangentialPressure, eraser, barrel }` with `x`, `y` in dp from the window's top-left, pressure 0..1, tilts -90..90 degrees; `nil` when no pen is near the tablet. |
| `native.touches() -> list` | **Native only.** The fingers on the screen after this frame's events, in the order they went down: `{ { id, x, y, pressure }, ... }`, in dp from the window's top-left. |
| `native.setScopeHooks(scopes, callIn, stack?)` | **Internal.** Called once by the DSL: hands C++ the element scope table, the function that runs an element's function in its id scope, and a table whose `[1]` is the scope stack in use (C++ pushes an element's scope on it around the call), so C++ calls of handlers and bindings run in their instance's scope ([Architecture](architecture.md#element-ids-and-parent-links)). Not for scripts. |
| `ui.__resolve(el, v) -> value` | **Internal.** A prop value `v` of element `el` as the element shows it: a function called with `el` (in its [id scope](#element-ids)), a `bind` read, anything else as it is; how the Lua-side containers read their props, and the UI tests' `t:prop` and `text` queries. |
| `native.lastIndex(t) -> integer` | **Internal.** Where the DSL's walks over an element's positional children end, as the renderer's: `t`'s largest positive integer key, so a `nil` among the children is skipped whatever `#t` says (`0` for a non-table; see [Children and inline containers](architecture.md#children-and-inline-containers)). |
| `native.reportError(message)` | **Native only.** Shows `message` in the error overlay (and logs it once). `ui.reportError(message)` wraps it. |
| `native.memoryStats() -> table` | **Native only**, for tooling (overlays, soak tests, leak checks). What the app holds now: `{ process = { privateBytes, privateWorkingSet, heapBytes }, imgui = { windows, tables, tableIds, tabBars, storageEntries, openPopups, textures, fonts, bakedFonts, fontAtlasBytes }, elements, scriptObjects, lua = { heapBytes, registryRefs }, images = { bytes, entries, textures }, caches = { [name] = { entries, bytes?, bound, limit? } }, frame }`. `process` fields are absent where the OS can't tell; `caches` has every store of the cache registry (`bound`: `"ownedByElement"`, `"ownedByScript"`, `"lru"`, `"age"`, `"cap"`, `"budget"`, `"swept"`, `"perState"` or `"drained"`; `limit` for the bounded ones: entries, bytes for a budget); `lua.registryRefs` counts the live registry references (freed ones not). Each call walks ImGui's windows, the Lua registry and the Lua stores: call it a few times a second, not per element. See [Development](development.md#memory-stats-the-overlay-and-leak-warnings). |
