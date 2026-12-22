# Concepts

The ideas you need before reading the rest of the docs. Each section is short and links to the full reference.
[How it behaves](behavior.md) follows on from here: the rules behind the surprises (when a binding runs, why a
widget snaps back, why a size takes a frame, what a hot reload keeps).

## 1. A script returns a tree of tables

A UI script is plain Lua that **returns the root element**. An element is an ordinary Lua table. The constructor
(`Button { ... }`) only tags it with its type.

```lua
local s = state { count = 0 }

return ApplicationWindow {
    title = "Counter", width = 420, height = 260,
    Column {
        spacing = 16,
        Text { text = function() return "Clicked " .. s.count .. " times" end },
        Button { "Increment", onClicked = function() s.count = s.count + 1 end },
    },
}
```

In an element table:

- **Named fields are props**: `title`, `spacing`.
- **The array part holds the children.** A positional string is the element's default prop: `Button { "OK" }` sets
  `text`. A `nil` among them is skipped: `Column { Header {}, showHint and Hint {} or nil, Footer {} }` shows the
  footer whether or not there's a hint (the children run to the largest index, whatever `#t` says).
- **`on*` fields are signal handlers**: `onClicked`. They are called as `handler(self, ...)`. Any visual element takes
  `onClicked(self, x, y)` and an opt-in `pressed`/`hovered` state; a press goes to the innermost element under the
  pointer, so a `Button` in a clickable `Card` clicks only the button.
- **`id = "name"`** makes the element reachable by name from other code (`nameField.text`).

The script builds the tree **once**. It isn't re-run each frame. Changing the tree means changing state that
bindings or dynamic children read (sections 2 and 4).

Reference: [Lua API](lua-api.md), [Elements](elements.md).

## 2. Values are plain, bound, or two-way

A prop holds one of three kinds of value:

| Value | Example | Behavior |
|---|---|---|
| plain | `text = "Hi"` | Read as is. A widget that edits it (a `TextField`) writes the new value back into the table. |
| binding | `text = function() return s.name end` | Called on **every rendered frame**. The UI always shows current data, with no dependency tracking. A widget can't write to it. |
| two-way bind | `checked = bind(s, "wifi")` | Reads `s.wifi` and writes `s.wifi` back when the widget changes it. |

`state { ... }` makes an observable table. Writing a key calls its `watch()` callbacks, which are meant for side
effects. Bindings don't need `state`: they re-read every frame, so a plain table, a C++ object's property or
`time()` works too.

**What a binding costs.** A binding runs only for elements that render, and only visible elements render (see
section 5). Measured on a Release build, one binding adds about 0.25 µs per rendered frame. A dense page with 800
visible cells, each with four bindings, renders in about 1.6 ms. Plain bindings are cheap. Keep heavy work (sorting,
filtering a big list) out of them: do it in a handler or a `watch`, and store the result.

Reference: [State and bindings](lua-api.md#state-and-bindings), [Who owns a value](behavior.md#who-owns-a-value),
[Property resolution](architecture.md#property-resolution).

## 3. Frames are rendered on demand

imlui draws with Dear ImGui, which is immediate mode: each frame walks the whole visible tree and draws it again. But
a frame is rendered only when something asks for one:

- input or a window event, plus a short settle period (only a few frames for the pointer moving with no button
  held);
- a transition, an indeterminate progress indicator or an animated `Canvas`;
- a timer coming due (`setTimeout`, `setInterval`, a `Timer` element);
- a C++ object reporting a change (`notify`, `emit`, `post`);
- `requestFrame()`.

With nothing pending, the app sleeps and uses no CPU. A binding whose value changes on its own, such as a clock, must
call `requestFrame()` or use a timer, or the screen shows a stale value until the next input.

A prop doesn't have to jump to its new value: give the element a `transition` (`transition = { width = 200 }`) and
the prop animates to whatever its binding returns, asking for frames only while it moves. `enter` and `exit` do the
same for an appearance and a removal (`visible`, `If`, `Loader`, `Repeater` rows): `exit = { opacity = 0 }` fades an
element out in its slot before it goes. An element that sets none of these pays nothing for them.

Reference: [When a frame is drawn](behavior.md#when-a-frame-is-drawn), [Timers and frames](lua-api.md#timers-and-frames),
[Frame loop](architecture.md#frame-loop).

## 4. Children can be dynamic

The array part is a fixed list. For lists and conditions, use the containers the prelude provides:

| Container | Use |
|---|---|
| `Repeater { model, delegate }` | One element per item. Delegates are cached, and kept by `key` if you give one. |
| `ListView { model, delegate }` | A scrolling list that builds only the rows in view. Use it for long lists. |
| `If { condition, ..., otherwise = ... }` | Show children while a condition holds. |
| `Loader { item }` | Show one element that can be swapped. |
| `Responsive { compact, medium, ... }` | Pick a layout by window size class. |

`Repeater`, `If`, `Loader` and `Responsive` are **inline**: their children are laid out as if they were direct
children of the parent. A `Repeater` in a `Row` flows horizontally. `ListView` is not inline. It is its own
scroll area.

`component(fn)` makes a reusable element with its own locals and its own id scope. `require "Name"` loads
`Name.lua` from the entry script's folder, the way QML files work as components.

Reference: [Dynamic children](lua-api.md#dynamic-children), [Components and `require`](lua-api.md#components-and-require),
[Children and inline containers](architecture.md#children-and-inline-containers).

## 5. Only what is in view is rendered

Stacks (`Column`, `ScrollView`, `Card`, ...) and `Grid` skip children that are out of view, beyond a small margin,
once they know the child's size from earlier frames. A skipped child isn't synced, so its bindings don't run. A page
with thousands of elements costs about as much per frame as the part on screen. Building the tree is still
proportional to its size: a `Repeater` builds every delegate up front, while a `ListView` builds only the rows it
shows.

Reference: [Off-screen children are culled](behavior.md#off-screen-children-are-culled), [Culling](architecture.md#culling).

## 6. Every element type is a C++ class

Each element type, built in or from the app, is a C++ class derived from `Element`, registered under a name:

```cpp
engine.registerType<Gauge>("Gauge");   // Lua: Gauge { value = 0.5 }
```

The class declares its props, signals and methods once with `TypeBuilder`. Its doc strings feed the
[Elements](elements.md) page and the editor definitions. On each frame the element renders, the registry
**syncs** the props from the Lua table into the C++ instance, calls the setters that changed, and then calls
`render()`. The other way round, C++ calls `notify("value")` when it changes a prop itself, and `emit("onChanged")`
to fire a signal.

An element's identity is its C++ instance, not its table's address. ImGui state such as an open tree node, a scroll
position or a text edit belongs to that instance, and a new element never inherits a dead one's state.

Reference: [Registering C++ types](extending.md), [New elements start fresh](behavior.md#new-elements-start-fresh),
[Element identity](architecture.md#element-identity).

## 7. The look comes from a skin and a theme

Elements don't draw themselves directly. They call the active **skin** (`skin().button(...)`), which draws with ImGui
primitives using the current **theme**: a Material 3 color scheme generated from a seed color, the type scale and
fonts. `theme { design = "fluent" }` switches the skin. Material is the default, and other skins fall back to it for
the controls they don't override.

Reference: [Theming](theming.md), [Skins](architecture.md#skins).

## 8. Errors don't take the app down

Every call into Lua is protected. An error in a binding, handler or watcher is logged and shown in an error overlay
at the bottom of the window. Only that value or call fails, and the rest of the UI keeps working. Saving a script
while the app runs reloads it (hot reload), keeping the values of its `state {}` tables, and the overlay's **Reload**
button does the same.

Reference: [What a hot reload keeps](behavior.md#what-a-hot-reload-keeps), [Error overlay](architecture.md#rendering-a-frame),
[Hot reload](architecture.md#hot-reload).

## Where to go next

- Learn the rules behind the surprises: [How it behaves](behavior.md).
- Build your first app: [Getting started](getting-started.md).
- Look up an element: [Elements](elements.md).
- Add your own C++ element or singleton: [Registering C++ types](extending.md).
- Change imlui itself: [Architecture](architecture.md), then [Development](development.md).
