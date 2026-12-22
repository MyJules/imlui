# How it behaves

The rules behind most surprises in an imlui script, in one page: when a binding runs, when a frame is drawn, who owns
a value, why a size can take a frame to settle, what an off-screen child doesn't do, when an element starts fresh,
and what a hot reload keeps. Read [Concepts](concepts.md) first. Each section links to the full details.

## When a binding runs

A function prop is a **binding**. It runs when its element renders, once per rendered frame:

```lua
Text { text = function() return "Clicked " .. s.count .. " times" end }
```

- **Once a frame**, however many passes a layout makes over the element. A handler that runs in between (it may have
  changed what the binding reads) makes the next pass run it again, so a change shows in the same frame.
- **Not when the element doesn't render**: no frame is drawn (the app is idle), the element is hidden
  (`visible = false`, another tab, an `If` that is off, a collapsed `Section`), or it is
  [culled](#off-screen-children-are-culled).
- **`visible` is the exception.** A stack reads every child's `visible`, in view or not, so a `visible` binding runs
  for every child, every frame.
- **`nil` resets the prop** to its default.
- **`tooltip`** is read only while the element is hovered or focused.

No dependency tracking is involved: a binding reads whatever it likes (a `state`, a plain table, a C++ property,
`time()`), and the UI shows the current value whenever a frame is drawn.

**Keep bindings cheap and read-only.** A binding costs about 0.25 µs a frame. Sorting or filtering a big list in one
redoes the work on every frame; do it in a handler or a `watch` and store the result. A binding should only compute
its value. A write it makes doesn't ask for a frame, so elements that already rendered show it a frame late, or not
until the next input. A binding that writes a field of an element is reported in debug builds.

Details: [Property resolution](architecture.md#property-resolution).

## When a frame is drawn

Rendering is **on demand**. With nothing pending, the app sleeps and uses no CPU. A frame is drawn when:

- input or a window event arrives, followed by a short settle period (0.3 s) so what it started settles; the pointer
  moving with no button held asks for only a few frames, and what changes on hover (state layers, transitions,
  `hovered`, tooltips) asks for its own;
- something animates: a `transition`, an `enter` or `exit`, an indeterminate progress indicator, `Canvas { animated = true }`;
- a timer comes due: `setTimeout`, `setInterval`, a `Timer` element;
- C++ reports a change: `notify`, `emit`, `post`, a future that settles;
- a script asks: `ui.requestFrame()` (now) or `ui.requestFrame(ms)` (later);
- a [layout is settling](#sizes-can-take-a-frame-to-settle).

While the app is **in the background** (a phone: another app in front, the screen off), no frame is drawn at all,
whatever asks for one: timers, `onFrame` callbacks and animations wait, and a frame follows when the app is back.
Save what must survive in [`onBackground`](lua-api.md#onbackgroundfn-onforegroundfn-onlowmemoryfn---stop): the OS
may kill a backgrounded app without a quit. A desktop never sends the app to the background.

While the window is **minimized** (and no other window of the app is open beside it), nothing is laid out, drawn or
presented: timers (`setTimeout`, `setInterval`, a `Timer` element) still fire when they come due, and `onFrame`
callbacks run on those ticks (at most ten a second), but bindings, a `Canvas`'s `onPaint` and animations wait. A full
frame follows the restore; an animation that was moving is then at its end. What a timer asks of the window
meanwhile is done at once (`window:restore()` brings it back).

Anything that changes in a handler, a watcher or a timer callback shows at once, because those run in a frame or
request one. **A value that changes by itself doesn't**: a binding that reads `time()` or `os.date()`, a C++ property
changed without `notify`, a file. Such a binding shows a stale value until something else draws a frame.

The fix is to make the change an event. Update a state from a timer:

```lua
local clock = state { now = os.date("%H:%M:%S") }
setInterval(function() clock.now = os.date("%H:%M:%S") end, 1000)

Text { text = function() return clock.now end }
```

For something that moves every frame, draw with `Canvas { animated = true }`, or call `ui.requestFrame()` from an
`onFrame` callback while it moves. `onFrame` itself runs only on frames that are drawn, so it can't keep frames coming
alone. On the C++ side, call `notify("prop")` after changing a property.

Details: [Timers and frames](lua-api.md#timers-and-frames), [On-demand rendering](architecture.md#on-demand-rendering).

## Who owns a value

A prop holds one of three kinds of value. They differ in what happens when the widget changes it (a typed text, a
clicked switch):

| Value | Example | When the widget changes it |
|---|---|---|
| plain | `checked = false` | The new value is stored in the element table. Your state isn't touched. |
| binding | `checked = function() return s.wifi end` | Ignored. The function owns the value, so the widget **snaps back** on the next frame. |
| two-way | `checked = bind(s, "wifi")` | `s.wifi` is written. |

The surprise is the middle row. This switch doesn't toggle:

```lua
Switch { text = "Wi-Fi", checked = function() return s.wifi end }  -- snaps back
```

Use `bind(s, "wifi")`, or keep the binding and write the state in the handler:

```lua
Switch { text = "Wi-Fi", checked = bind(s, "wifi") }
Switch { text = "Wi-Fi", checked = function() return s.wifi end,
         onCheckedChanged = function(self, on) s.wifi = on end }
```

- The value is written back **before** the signal fires, so a handler already sees the new value.
- `bind(getter, setter)` works the same with functions: `bind(function() return s.v * 100 end, function(v) s.v = v / 100 end)`.
- The opt-in `hovered` and `pressed` props follow the same rules: a `bind()` gets the write, a function keeps its own value.
- With a `transition`, the state holds the **target**, never the eased value in between.
- **C++ changes** go through `notify("prop")`, which writes back the same way (a `bind` writes its source, a binding
  keeps its value) and fires `on<Prop>Changed`. A C++ change made without `notify` is overwritten by the Lua value
  the next time the property is synced. See [Telling Lua about changes](extending.md#telling-lua-about-changes).

Details: [Property values](lua-api.md#property-values), [Values that come back from C++](elements.md#values-that-come-back-from-c).

## Sizes can take a frame to settle

ImGui places each item as it is drawn, so a container must know a child's size before drawing it. Most built-in
elements know theirs up front (`Text`, `Button`, `TextField`, `Image`, ...), and so do `Column`, `Row`, `Card` and
`Section` when all their children do. Those are in place on every frame, the first included.

The others are placed by the size they had **on the last frame**: a `ScrollView`, `Grid`, `Table`, `TabBar`,
`TreeNode`, `NavigationRail`, a custom element without an intrinsic size, and any container holding one. So:

- **When such a size changes, the layout is a frame behind**, and imlui draws another frame right away to settle it.
  You don't need `requestFrame()` for it. A size that keeps changing stops asking after 8 frames, so a layout that
  can't settle doesn't render forever.
- **On its first frame**, a child whose width the layout needs and doesn't know yet is drawn **unseen** (measured,
  not shown) and appears in place on the next frame. In a `Row` that only centers heights, it shows at the top for
  one frame instead.
- **A `Card` without a `height` grows a frame after its content**, and asks for that frame. On its first frame, and
  when it comes back after being hidden, it is drawn at the right height at once if its content knows its size. With
  content that doesn't (a `Grid` or `Table` in the card, say), it takes its space on the first frame but is only
  **drawn on the next**: give it a `height` if it is rebuilt often and must not blink.
- **A hidden page keeps its sizes** (another tab, an `If` branch, a collapsed `Section`, for at least a minute), so it
  is in place on the frame it comes back.
- **`rectOf(el)` is last frame's rect.** Called in a handler or timer, it describes the frame before.

To avoid the lag, give such an element a fixed `width` or `height`, or, for your own C++ element, implement
[`intrinsicSize`](extending.md#intrinsic-sizes).

Details: [Layout](architecture.md#layout), [Stacking containers](elements.md#stacking-containers).

## Off-screen children are culled

Stacks (`Column`, `ScrollView`, `Card`, `Section`, `Tab`, windows, ...) and `Grid` skip the children that are out of
view, beyond a small margin, once they know the child's size from earlier frames. The space is still reserved, so
positions and the scroll range are the same as with every child drawn. A culled child:

- isn't synced or drawn, so **its bindings don't run** (`visible` aside);
- doesn't update `hovered`, and its `rectOf` is `nil`;
- pauses its `transition`s, which go on when it comes back;
- shows a change that would resize it (a longer text) only when it scrolls back into view, and the content below it
  shifts then.

Some children are never culled:

- **Non-visual elements** (`Dialog`, `Window`, `Snackbar`, `Timer`, ...) render where they are, so a `Dialog` declared
  deep in a long page still opens. A `Timer` ticks whether it renders or not.
- **A child holding something active** (a `TextField` being edited, a `Slider` being dragged, the keyboard focus, an
  open popup) keeps rendering, so an edit survives scrolling out of view.
- **A child whose size isn't known yet** renders, so its size can be measured.

What a culled subtree would *start* to hold isn't seen until it is back in view: a `Dialog` behind an `If` that turns
on while the subtree is culled opens only then.

Culling saves the drawing, not the visit: a `Column` of 10,000 children still reads each child's `visible` every frame,
and a `Repeater` builds all its delegates up front. For long lists use a [`ListView`](elements.md#listview), which
builds and visits only the rows near the view. To compare, turn culling off with `ui.setCulling(false)`, or
`cull = false` on one container.

Details: [Culling](architecture.md#culling).

## New elements start fresh

An element is its table and the C++ instance made for it. ImGui's state for it (an open tree node, a scroll
position, a text being edited), its cached size and the values its widgets wrote into plain props belong to that
element.
A **new** element never inherits them, even when it looks the same as an old one. So state is lost whenever an element
is built again:

- **A `Loader` whose `item` function builds a new element on every call** starts the page fresh each time it changes
  pages. Build the pages once and keep them in a table:

  ```lua
  local pages = { home = HomePage {}, settings = SettingsPage {} }
  Loader { item = function() return pages[nav.page] end }
  ```

- **A `Repeater` or `ListView` rebuilds a delegate** when the item at its index changes (`~=`). A `model` function
  that returns new item tables on every call rebuilds every row, every time. Give it a `key`: a delegate is then kept
  while an item with its key is in the model, wherever it moves.
- **A kept delegate keeps the `item` and `index` it was built with.** Its function isn't called again. Make the key
  change with what the delegate shows, or read changing data through a binding.
- **A `ListView` builds a delegate when its row first comes near the view**, so the delegate's ids, timers and other
  side effects start then, not when the list is created.

**Ids** follow the same lifetime. An app-level `id` is a free name (`nameField.text`); one declared in a component or
delegate goes into that instance's `ids` table instead. Ids are weak: once an element leaves the tree and nothing else
holds it, it is collected and its id reads `nil`. A duplicate id in a scope is reported, and the first element keeps
it.

Details: [Element identity](architecture.md#element-identity), [Element ids](lua-api.md#element-ids),
[`Repeater`](lua-api.md#repeater--model-delegate-).

## What a hot reload keeps

Saving a script while the app runs, `reload()` and the error overlay's **Reload** button run the script again in a
new Lua state. **Reload fresh** on the overlay, Ctrl+Shift+R in a dev build and `reload { fresh = true }` do the
same, but keep no `state {}` values and no UI state.

**Kept:**

- **The values of `state {}` tables** made while the script loads, matched by their order in each file, or by name
  (`state("prefs", { ... })`). Only plain data carries over: booleans, numbers, strings and tables of those. A key
  whose initial value changed type starts fresh. See [State across a hot reload](lua-api.md#state-across-a-hot-reload).
- **The UI state of a `ScrollView`, `ListView`, `TreeNode` or `TabBar` with an `id`**: its scroll position, open
  state or tab (a `TabBar`'s while its tab titles stay the same). Matched by the id and the component or delegate
  it's in; `keepUiState = false` opts an element out. See [State across a hot reload](lua-api.md#state-across-a-hot-reload).
- **C++ singletons and their data.** They are linked to the new state. Their background work keeps running unless
  the singleton stops it in `scriptReloading()`.
- **The window size**, unless the script changed `width` or `height`.
- **Everything, when the new script fails to load.** The old UI and its states keep running, and the error shows in
  the overlay.

**Not kept:**

- **Every element is new**, so nothing from the [section above](#new-elements-start-fresh) survives, except what
  the elements with an `id` keep: scroll positions, open tree nodes, text being edited, cached sizes, and what widgets wrote into plain props (a `TabBar`'s
  `currentIndex = 1` is 1 again). An `enter` plays again (unless `enterOnStart = false`).
- **States made after the load**: in a delegate built while rendering, a page a `Loader` shows later, a handler.
- **Timers, watchers, `onFrame` callbacks, connections and handlers on singletons.** The new script sets them up
  again.
- **The theme** goes back to the default before the script runs, so the script's `theme {}` decides.
- **Ids.** Each load starts without any.

To keep a view's scroll, open state or tab across a reload, give it an `id`. To keep anything else, put the value in
a `state {}` and bind the prop to it: `TextField { text = bind(form, "name"), ... }`.

Details: [Hot reload](getting-started.md#hot-reload), [Hot reload internals](architecture.md#hot-reload),
[Hot reload for C++ types](extending.md#hot-reload).
