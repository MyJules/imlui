# Architecture

## Layers

```mermaid
flowchart TD
    S["Lua script<br/>(returns the root element)"] --> P["DSL prelude<br/>src/resources/imlui.lua: constructors, state, bind, Repeater, theme, timers"]
    P --> T["Element tree<br/>plain Lua tables { __type = 'Button', ... }"]
    T --> R["Renderer<br/>imlui.ui.renderer"]
    R -->|"every element, by __type"| TY["C++ type system<br/>imlui.types.*: TypeRegistry, Element, Frame, TypeBuilder, LuaConvert"]
    TY --> EL["Built-in elements<br/>imlui.ui.elements.*: one Element class each"]
    C["App C++ types and singletons<br/>registerType / registerSingleton"] --> TY
    EL --> SK["Skin<br/>imlui.skin: the active look (theme design): Material, Fluent"]
    SK --> W["Material widgets<br/>imlui.widgets.* (namespace imlui::md)"]
    TY --> N["Lua bridge<br/>imlui.lua.node / value / errors / painter / native"]
    C --> W
    W --> TH["Theme<br/>imlui.theme.*, imlui.color.*"]
    W --> I["Dear ImGui 1.92<br/>(import imgui)"]
    I --> G["SDL3 + OpenGL 3.3<br/>imlui.platform.window"]
    E["Engine<br/>imlui.app.engine"] -.owns.-> G
    E -.runs.-> S
    E -.drives.-> R
    E -.installs into every Lua state.-> TY
```

| Layer | Responsibility |
|---|---|
| **Lua script** | Builds the element tree and returns the root. It owns all state and all decisions, including theme, window title and size. |
| **DSL prelude** (`src/resources/imlui.lua`) | Turns tables into elements (`Button {...}` tags the table with `__type`), and provides observable state, bindings, dynamic children, theme helpers, timers, the snackbar and logging. It also sets up the script environment, the `require` searcher for components and `ui.resource`. |
| **Element tree** | Ordinary Lua tables. Props are fields, children are the array part, and signals are `on*` functions. An element's identity is its C++ instance's id (`ScriptObject::objectId()`, see [Element identity](#element-identity)), from which its ImGui ID scope is made, so elements keep per-widget state such as animations and focus across frames, and an element never inherits a dead one's. |
| **Renderer** | Walks the tree on every rendered frame (immediate mode). For each element it applies the common props (`visible`, `enabled`, `tooltip`, the ID scope and the layout group) and hands the element to the type registry by its `__type` (through `Renderer::Types`, which `TypeRegistry` implements). An unregistered name reports "unknown element type" and takes no layout space, like a non-visual element. |
| **C++ type system** | `imlui.types.*`. C++ classes registered with `registerType<T>()` (elements, one instance per element table) and `registerSingleton()` (Lua globals), with properties, signals and methods declared through `TypeBuilder<T>`. To render an element, the registry syncs the declared properties from the element table into its instance and calls `Element::render(Frame&)`. Ticking elements (`Element::setTicking`) also get `tick(now)` at the start of every frame, rendered or not. See [Registering C++ types](extending.md). |
| **Built-in elements** | One `Element` class per module in `imlui.ui.elements.*` (`Button`, `Column`, `TabBar`, ...), registered by `registerBuiltinTypes()` exactly like an app's types. They draw and measure their controls through the active skin (`skin().button(...)`), write two-way props back (`notify`) and emit signals. See [Elements](elements.md). |
| **Skin** | `imlui.skin`. The look of the controls: a `Skin` draws and measures each one, and gives the chrome some elements draw themselves; the theme's `design` picks it by name. The base class is Material and calls the Material widgets; another skin (the built-in `FluentSkin`) overrides some controls. See [Skins](#skins). |
| **Material widgets** | Material 3 controls drawn with ImGui primitives (`InvisibleButton` plus the draw list), using the current `imlui::theme()`. |
| **Resources** | `imlui.resources`. Every file the engine and the scripts load (Lua, fonts, data) is a resource named `prefix:/path` and served by stacked mounts. See [Resources](#resources). |
| **ImGui / platform** | Dear ImGui with the SDL3 and OpenGL 3 backends, behind the `imgui` and `imlui.platform.window` wrapper modules. SDL3 is the window, input and event layer; the renderer is OpenGL 3.3 core. |

## Frame loop

`Engine::run()` does the following:

1. Creates the window **hidden**, sets the content scale from the monitor, logs the mounts, loads Roboto and
   Material Icons from `imlui:/fonts/`, applies the default theme, and loads the entry script.
2. Applies the root element's `title` and `width`/`height` (dp, multiplied by the content scale) to the native
   window, centers it and shows it.
3. Each loop iteration:
   - Every 400 ms, scans the modification times of the watched resources on the background pool and compares them
     with the previous scan when the result comes back (hot reload, see [Hot reload](#hot-reload)). A change, or a
     `reload()` call, triggers `reloadNow()`.
   - Computes how long it may sleep: until the next **requested frame** (see below), the next C++ main timer or the
     next file check, whichever comes first. With nothing pending, that's the 400 ms hot-reload interval (or forever
     without hot reload, while a scan runs, or when no mount's files can change). While minimized it sleeps at least
     100 ms (but not past a C++ main timer).
   - `window.waitEvents(timeout)` (`SDL_WaitEventTimeout`, then the rest of the queue). Input or window events
     start a **settle period** of
     0.3 s, during which every iteration renders, so transitions and hover layers finish.
   - Runs the functions other threads queued with `imlui::post()` / `Engine::post()` (`imlui.ui.main_thread`;
     one that throws is reported like a script error). They may `notify()` and so request a frame. C++ futures
     settle here, so Lua coroutines awaiting them resume here, outside a frame (and request one); `sleep` and
     timers resume theirs in `ui.__tick`, at the start of a frame, which also reports the future rejections left
     unhandled since the last one ([Async](lua-api.md#async)). Then the C++ main timers due run
     (`imlui.ui.main_timers`: `delay()`, `withTimeout`), also outside a frame.
   - `renderFrame()`, but only if a frame is due. Otherwise the loop goes back to sleep without rendering. It starts
     with `lua::trimMemory`, outside every Lua call: after a collection freed a lot (a big page left), the Lua
     pool's empty chunks go back to the OS ([Lua memory](#lua-memory)). It costs a few comparisons when it doesn't.
4. When the loop ends (window closed, `quit()`, or an exception that escapes it: a scope guard runs the same
   `Engine::shutdown()`): the wake handler is removed, the C++ main timers dropped (a dropped `delay` is cancelled,
   which may resume a coroutine) and the queued posts dropped, the Lua state closes (every element dies, so the work
   its `runAsync` started sees its stop token stop), and then the timers, posts and frame requests that this added
   are dropped as well, so the next `run()` doesn't start with them. Then the window and the fonts go (the window
   before `~Engine` destroys the image cache, whose textures the backend's shutdown still walks), then
   `shutdownBackground()` (`imlui.ui.background`): every pool task's token stops, queued tasks are dropped, and the
   workers are joined if their tasks return within 1 s, else detached. What they posted meanwhile is dropped.

### On-demand rendering

`imlui.ui.frame_request` keeps the pending frame requests: `requestFrame()` (as soon as possible),
`requestFrameAfter(seconds)` and `requestFramesFor(seconds)` (continuously, the settle period).
`secondsUntilFrame()` tells the loop when the next frame is due. At the start of a frame,
`beginFrameRequests()` drops the requests that frame serves, so anything that still needs frames asks again while
it renders. Requests that come in while the loop sleeps wake it through `platform::Window::postEmptyEvent()`: an SDL
user event (`SDL_RegisterEvents`) pushed from any thread, at most one in the queue at a time. With vsync on,
presenting a frame waits for the display, which paces an animation that asks for a frame every frame; with
`vsync = false` (`platform::Window::Config`) the engine sets a minimum frame interval instead
(`setMinFrameInterval`: at most the refresh rate of the monitor the window is on, `platform::Window::refreshRate()`
through `unsyncedFrameRate()`, or 240 frames per second when it isn't known), so `secondsUntilFrame()` never reports a frame due sooner
than that after the last one began.

All of it runs on one monotonic **app clock**, `clockTime()` in `imlui.ui.clock` (a steady clock): the frame
requests, `ui.time()` (`native.time`), the `now` that `ui.__tick` passes to the Lua timers and to ticking elements
(`Timer`), the snackbar's `shownAt` and the `Canvas` painter's `p.time`. Unlike `ImGui::GetTime()`, which advances
only when a frame starts, it is current between frames, so a time taken in a posted function after an idle period
(a `setTimeout`, `ui.snackbar`) isn't already in the past when the next frame comes. Tests replace its source
(`setClockSource`) with a simulated time.

Who requests frames:

| Source | Request |
|---|---|
| Input and window events (mouse, keys, focus, resize, DPI change) | the 0.3 s settle period |
| `md::animate` / `md::stateLayer` (every Material transition) | a frame while the value is still moving |
| Indeterminate `ProgressBar`, `CircularProgress`, `BusyIndicator` | every frame |
| `Canvas { animated = true }` | every frame |
| `Timer` elements | a frame when the interval is due |
| `ScriptObject::notify` / `ScriptObject::emit` (C++ types), `Engine::post` | a frame (waking the loop if it sleeps) |
| Lua timers: `ui.__tick` returns the seconds until the next `setTimeout`/`setInterval` | a frame then |
| `Snackbar` | every frame while it slides in or fades out, and a frame when the fade starts |
| Tooltips | a frame every 100 ms while an item is hovered but the tooltip delay hasn't passed |
| An active text field | a frame every 100 ms for the caret blink |
| A held mouse button | frames at 30 Hz (repeat buttons, drags that pause) |
| `ui.requestFrame(ms?)`, `ui.setZoom`, `native.injectMouse` | a frame (or the settle period) |
| A reload | the settle period |

`md::animate` keeps its values in a hash map of imlui's by ImGui ID (per context; a value unused for
`md::animateKeepFrames` 600 frames is dropped, and its widget starts at rest again), not in the window's
`ImGuiStorage`: that is a sorted vector, and a page showing thousands of widgets for the first time inserted into it
in quadratic time (18% of such a first frame). It caps the frame time it advances by at 1/30 s, so a transition that
starts on the first frame after a long sleep doesn't jump to its end. A value settles on its target within an epsilon,
`md::fractionEpsilon` (0.0015) by default, for a 0..1 fraction; a value in pixels or dp (a tab indicator's ends, a
Fluent knob or dot) passes `md::pixelEpsilon` (a quarter pixel), and stops requesting frames ~20 frames sooner on a
long slide. The Fluent knob and dot sizes animate in dp, so a zoom or monitor change resizes them at once.

### Scaling

`imlui.theme.dpi` holds the monitor **content scale** and the user **zoom**. `dpiScale()` is their product, and
`dp(v)` converts with it. The content scale is in ImGui's units, screen coordinates: SDL's window display scale
(`SDL_GetWindowDisplayScale`, the display's content scale times the pixel density) divided by the pixel density
(`SDL_GetWindowPixelDensity`). Where screen coordinates are points (macOS, Wayland), the density (2 on a Retina display)
is ImGui's framebuffer scale, which the SDL3 backend sets and ImGui 1.92 rasterizes the fonts at
(`FontRasterizerDensity`), so text stays sharp and the density isn't applied twice; on Windows the density is 1. The
window reports its changes (`SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED`,
seen through an event watch, so also while Windows runs the modal loop of a window drag), and
`ui.setZoom` and the zoom shortcuts schedule a zoom change. At the start of the next frame, `syncScale()` applies
the zoom and, if the effective scale changed, calls `reapplyTheme()`: the style is rebuilt from an unscaled
`ImGuiStyle`, then `ScaleAllSizes(dpiScale())` and `FontScaleDpi = dpiScale()` are applied, as for any new
theme. The window opens at its dp size times the primary display's content scale, and when it moves to a monitor
with another DPI, SDL resizes it on Windows to the size the OS suggests (`WM_DPICHANGED`), as for a per-monitor
DPI-aware app.

### Rendering a frame

`renderFrame()` renders one complete frame:

1. `beginFrameRequests()`, then **`syncScale()`**, which applies a pending zoom and the pending theme. `theme{}`
   and `setTheme` only *schedule* a theme. It's applied here, between frames, so a click handler can change the
   theme in the middle of a frame without breaking that frame's ImGui style stack. If only the scale changed, the
   current theme is re-applied.
2. `window.beginFrame()`, which starts a new ImGui frame. Then the zoom shortcuts are handled.
3. `ui.__tick(now)`: runs due `setTimeout`/`setInterval` timers (each in `xpcall`, so one failing callback is
   reported and doesn't skip the rest), then ticks the C++ ticking elements (`Timer`;
   `require("imlui.types").tick(now)`, synced first, rendered or not), then the `onFrame` callbacks, and returns
   the seconds until the next timer. If an inline container dropped children on the last frame (a rebuilt or
   removed `Repeater` delegate, a replaced `Loader` / `Responsive` item) and ticking elements exist, it runs a full
   garbage collection before ticking, so a dropped `Timer` that nothing references stops now.
4. Renders the root element, inside `luaui::renderProtected` (see the error overlay below).
5. Renders **overlays**: the children of `ui.__overlays`, protected the same way. Today that's the app-wide
   `Snackbar` element driven by `snackbar()`. Overlays draw above everything else.
6. Draws the **error overlay** if any script errors were recorded (see below).
7. `window.endFrame()`: clears to the current `WindowBg` color, renders the ImGui draw data and swaps buffers.
8. Copies `Renderer::windowTitle()` to the native window: the root `ApplicationWindow`'s `title` prop if it has
   one, else the last `ui.setTitle()` (the `setTitle` hook stores it in the renderer), else `"imlui"`. The native
   title is only updated when it changes.

**Live resize.** On Windows, the OS runs a modal loop while the user drags the window border, so
`SDL_WaitEventTimeout()` doesn't return. The engine registers a **refresh callback** that runs the posted functions
and the due C++ main timers and then `renderFrame()`, and the window calls it from an SDL event watch
(`SDL_AddEventWatch`, which sees each event as SDL sends it, from inside the modal loop too) for
`SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED` and `SDL_EVENT_WINDOW_EXPOSED` (SDL sends an expose for each repaint and on a
10 ms timer while the drag lasts), only inside `waitEvents()`, so never during a frame. The UI then lays itself out again during the drag, and worker
results and `delay()`s don't stall until it ends. Each step of the drag sends a new framebuffer size and then a
repaint at that size: the repaint is skipped when the frame just presented has that size (`Window::refreshDuringEvents`),
and vsync is off for the rest of the poll (`SDL_GL_SetSwapInterval(0)`, back to 1 when it returns), so a step costs one
frame, not two waits for a vertical blank, and the content keeps up with the edge (the compositor presents a windowed
app's frames without tearing).

**Frames after a size change.** Some layouts place children by the sizes they had on the last frame (a `Row`'s widths,
a stack's `align`, the TopAppBar's actions, an element rendered unseen on its first frame: a branch a new size class
switches on). On the frame after a resize they are a frame late, and a live resize presents each size once, so the
layout would trail the window. `renderFrame()` therefore draws a frame into the back buffer (`renderPass()`,
`Window::draw`) and, when the framebuffer size or `dpiScale()` changed since the last presented frame and the frame
was stale (`layout::staleCount()` moved: a size differed from the one a layout assumed, or `layout::noteStale()` from
`renderUnseen`), renders it again before presenting (`Window::present`), up to `Engine::resizePasses` (3) passes. A
frame that rendered nothing stale, and every frame at an unchanged size, is presented after one pass. Input is taken
by the first pass (ImGui's events are consumed there), so a click runs its handler once.

**Error overlay.** All calls into Lua go through `luaui::safeCall`, which runs `pcall` with a traceback handler.
Errors are logged with the source tag `lua`, deduplicated, and capped at the last 32. While any are recorded, a
panel with the `errorContainer` color sits at the bottom center of the window, with **Dismiss** (clears the list)
and **Reload** buttons. An error in a binding or handler only affects that value or call, and the rest of the UI
keeps rendering. Reads and writes of a `bind(t, k)` source go through `safeCall` too (a small C function doing
`t[k]` / `t[k] = v`), since a `state{}` proxy's `__newindex` runs `watch()` callbacks.

Lua is compiled as C++ (`external/lua_cxx/imlui_lua.cpp`), so a Lua error is a C++ exception (`lua::Raised`)
instead of a `longjmp`: it unwinds the C++ frames between the raise and the protected call that catches it, and their
destructors run. Code at the Lua/C++ boundary may hold C++ objects (strings, RAII guards) and raise anywhere,
including inside a catch block. Two rules remain: C++ code never swallows a `lua::Raised` (a `catch (...)` that may
see one rethrows it first: `catch (const lua::Raised&) { throw; }`), and a destructor that touches the Lua stack
doesn't drop the error value on top while one unwinds it (`lua::StackGuard` leaves the stack alone then).

An error raised outside any `pcall` still reaches the panic handler, and Lua aborts the process. As a last line of
defence the render pass (step 4, and the overlays in step 5) runs inside `luaui::renderProtected`
(`imlui.lua.protected_render`): a C function called with `safeCall`, so an unforeseen error in it is reported like
the others, and `ImGui::ErrorRecoveryTryToRecoverState` then closes the windows, tables and Push/Pop stacks the pass
left open, so the frame still ends. imlui's own stacks unwind with the error: layout boxes are scopes
(`layout::BoxScope`), and `Renderer::render` restores the Material surface and card stacks (`md::pushSurface`,
`md::beginCard`) to their depth before the element that threw, so `md::surfaceColor()` is right for what renders
next (both stacks also drop entries an earlier frame left). The rest of that pass is skipped, so this is not error
handling: code that calls into Lua while rendering still uses `safeCall`. Code that touches Lua outside a frame and
outside any Lua call runs inside `luaui::protectedCall` (`imlui.lua.errors`) for the same reason:
`ScriptObject::notify()` and `emit()` (which posted functions and ticks call), the engine's setup of a new state
(`openlibs`, `install`, the boot script) and its read of the root window's size and title. The engine also installs
`luaui::panicHandler`, which logs an error that escapes even that before Lua aborts.

C++ exceptions become Lua errors with a message at the library's C functions: methods (`TypeBuilder`, a Lua error
`Gauge:reset: ...`), the `imlui.native` functions (the host's `NativeHooks`, theme and font loading: a Lua error
`imlui.native.quit: ...`), `imlui.types` (`tick`, `attach`, `names`, `meta`) and the render pass (`luaui::catchCxx`, which raises
`<where>: <what>` and lets a Lua error pass). Property hooks, `componentComplete()`, `tick()` and `destroyed()` (from
`__gc`, which must never raise) are reported as script errors instead (`luaui::reportCxx`), and the `imlui.resource`
functions return nil and a message. A C++ exception that reaches a protected call without that (a bug) still
doesn't corrupt anything: the build maps a `std::bad_alloc` to a Lua memory error (`"not enough memory"`), and any
other exception to Lua's status -1, an error without a usable message (upstream Lua's behaviour), which `safeCall`
reports as `unknown C++ exception`. A registered type's constructor that throws is reported too
(`<Type>: constructor failed: <what>`, whatever it throws), and the element gets no instance. The table remembers
the failure (`__native = false`), so the constructor isn't tried again (and the error reported again) every time
the element is rendered or measured, and its intrinsic size is zero (it renders nothing), so a `Row` around it
settles instead of asking for frames while it waits for the size. Such a child submits no ImGui item, so the layouts
that place children by their item rects (`Row`, `TopAppBar` actions, `NavigationRail` destinations, `ListView` items,
stacks) give it no size and end the cursor move with an empty item, instead of reading the previous sibling's rect.
A visual element that doesn't render for another reason (cut past `Renderer::maxDepth` or the stack reserve, where it
has no intrinsic size either) still records a size, zero, in the layout cache (`imlui.ui.layout_cache`) under the ID its parent
knows it by, so the layouts that place children by their expected sizes (`Row`, a stack's `align`, `TopAppBar`
actions, `NavigationRail` destinations) settle after its first frame instead of rendering unseen, or asking for the
frame that aligns them, on every frame.
The property sync
of a typed element runs as a protected call, so a Lua error inside it (a metamethod of the element table, ...) is
reported, not raised.

### Lua memory

`lua::newstate()` gives each state a memory pool of its own (`class Pool` in `src/wrap/lua.cppm`; under
AddressSanitizer the plain allocator instead, so ASan still sees Lua's memory). Building a UI allocates tens of
thousands of small blocks at once (tables, strings, closures, userdata), so blocks up to 512 bytes come from
size-class free lists (16-byte classes); larger ones go to the C heap.

- **Chunks.** The free lists are carved from chunks of 64 KiB aligned to 64 KiB, so a block's chunk is its address
  with the low 16 bits cleared. Each chunk counts its live blocks (one increment or decrement in an allocation or a
  free), and the pool counts its reserved bytes (the committed chunks) and its live ones; the rest is free.
- **Slabs.** Chunks come from the OS (`VirtualAlloc` on Windows, whose ranges start on 64 KiB) in slabs of 1, 2, 4, 8
  and then 16 chunks (1 MiB), so a small state takes 64 KiB and a big one makes one OS call per MiB: with one call per
  64 KiB chunk, building the stress scenarios was 5 to 10% slower. A closed state's one-chunk slab is kept for the
  next state (`spareChunk`, one for the process), so creating and closing small states (sandboxes, the tests) costs
  no OS call: about 26 us for a state with the standard libraries, as with the C heap.
- **Trim.** `Pool::trim()` gives back every chunk without a live block but the one being carved: one pass over the free
  lists drops the blocks of those chunks, then each is decommitted (its memory goes back to the OS; the slab keeps
  the address range, and a later chunk is committed there again), and a slab with no committed chunk left is
  released. It never runs inside an allocation.
- **When.** `lua::trimMemory(state, options)` decides (`lua::TrimOptions`): the free bytes must be at least `minFree`
  (8 MiB), more than the live bytes, and `minFree` more than their lowest since the last trim (seen at the calls),
  and the last trim at least `minInterval` (1 s) ago. The hysteresis keeps a fragmented pool, whose free bytes stay
  high because every chunk keeps a live block, from being walked on every frame. The Engine calls it at the start of
  every rendered frame and logs what a trim gave back; `lua::memoryStats` reads the reserved and free bytes and the
  number of trims (tests, the log line).
- **The C heap** (C++ instances, ImGui, the layout caches) is left alone: `_heapmin` after the same drop gave nothing
  back (the private bytes didn't move).

The stress page's `controls` at 10 000 rows (80 000 elements, a 68 MiB Lua heap) left for an empty page: 82 MiB
private bytes after the collection, 24.5 MiB after the trim (`imlui_bench drop`; 83.4 MiB before the pool could trim).
What stays is mostly the C heap and Lua's large blocks (12 MiB, which the pool doesn't hold).

## Property resolution

`luaui::Node` wraps an element table on the Lua stack. Every prop read (`n.string("text")`, `n.number("value")`,
`n.color("color")`, ...) **resolves** the raw field:

| Raw value | Read | Write-back (`Node::set`, when a widget changes it) |
|---|---|---|
| plain value, `text = "Hi"` | the value | stored on the element (`self.text = ...`) |
| function, `text = function(self) ... end` | called as `fn(self)` on **every read**, every frame (a *binding*) | **ignored**: the binding owns the value, so the widget snaps back to what the function returns |
| `bind(t, "k")` | `t.k` | `t.k = v` |
| `bind(getter, setter)` | `getter()` | `setter(v)` |

Because bindings are evaluated every frame, a UI that reads a `state{}` (or any table) inside a function always
shows current data. No dependency tracking is needed. `watch()` is only for side effects. "Every frame" means
every *rendered* frame: state changed by input handlers or timers is shown because those render a frame anyway.
Only a binding whose value changes by itself (for example from `time()`) needs `requestFrame()`.

A bind object is recognized by a raw `__bind` field, and its `t`, `k`, `get` and `set` fields are read raw too
(here and in the DSL): a value with an `__index` metamethod (a proxy, an object) is a plain value, and its
`__index` doesn't run. The element's own fields are read raw when its metatable is one that all elements of its
type share (methods and `parent` only, marked `__imlui_shared`, see
[Element ids and parent links](#element-ids-and-parent-links)); an element with a metatable of its own (a script's)
is read through its `__index`.

Type coercion: numbers read where strings are expected are converted. Other values convert like `tostring()`; a
`__tostring` that raises is reported for that value (which reads as `""`) instead of cutting the pass short. Colors accept a role name, `role/alpha`,
hex, or `{r, g, b, a}` (see [Theming](theming.md#color-specs)). `Node::text()` returns the `text` prop, or the
first positional string: `Button { "OK" }` is the same as `Button { text = "OK" }`.

## Signals

Handlers are `on*` fields called as `handler(self, ...args)` through `safeCall`. Return values are ignored, and
errors go to the error overlay. Which signals exist and what arguments they get is listed per element in
[Elements](elements.md). A widget that changes a two-way prop writes the value first and then emits the signal,
so the handler already sees the new state.

## Children and inline containers

`Renderer::forEachChild` gets an element's children from one of two places:

- the array part of the table, or
- the result of `self.__children(self)` if that function exists. The prelude sets it for `Repeater`, `ListView`,
  `If`, `Loader` and `Responsive`. It runs (as a read, `safeRead`: the model function, the delegates it builds) once
  a frame per element while `luaui::changes()` stands still: the renderer keeps the list it returned (a weak-keyed
  table in the registry, stamped with the frame and the count, its entry refilled in place rather than made anew),
  so a layout's passes over its children (a `Row`'s three, the fill and size questions of its parent) share one
  call. Lua that may change tables (a handler) running in between makes the next pass call it again. A numeric model `n` is the items `1..n` without a table of them; a
  `Repeater` whose count didn't change (and that has no `key`) returns the list it built last time without a loop.

The passes over a container's children also share what they learn of each child: `forEachChild` hands every child
over as a `Renderer::ChildRef`, which answers `shown()` (`visible`), `kind()`, `identity()` (the instance's id and
kind, the instance created if it has none), `width()` (`sizeProp(node, "width")`) and `fillsWidth()` (a fill width, or
none on an element that fills: `Renderer::fillsWidth`) from the container's **children memo** (`Renderer::ChildMemo`,
one per container table, in an `IdMap`): a fact per place in the walk (inline containers' children spliced in), each
holding the child's table, whether it is an element and inline, and the answers looked up so far. A fact holds while
the ImGui frame and `luaui::changes()` are the ones it was taken at and its place still holds the same table: a
handler that ran since (the count moved) or a changed child list (another table at a place) has the child looked up
again, and a new frame starts afresh, so a hot reload (a new state, between frames) never meets an old fact. An answer
is stored only when the count didn't move while it was looked up (a binding that failed). So a `Row`'s plan, its
render and its parent's `contentFillsWidth` and size questions read a child's props, find its instance and ask whether
it fills once a frame. Like the sync skip below, it trusts the count: a write that bypassed it (a raw `lua_setfield`
from C++, a binding that writes another element's plain `visible`) reaches the layout's questions on the next frame
(the render still syncs; a debug build reports such a write to a declared field). The walks that ask before they render
(`Frame::forEachChild`, `stackSize`) record facts (`Renderer::Memo::Record`); a container's render pass (`renderStack`,
`renderChildren`, `Grid`) and `holdsNonVisual` only reuse what is there (`Memo::Reuse`): it is often the only pass over
a long list, most of whose children are culled, where recording would cost more than it saves. Memos of containers
that stopped rendering are dropped every `layout::ageSweepFrames`, while no walk runs (a `ChildRef` points into one).
`Frame::Child` keeps its `ChildRef`, so `child.fillsWidth()` and `child.render()` reuse the facts; a `Child` made
without one (a `ListView` item) looks everything up.

Children whose table has `__inline = true` (`Repeater`, `If`, `Loader`, `Responsive`) are **spliced into the parent**: their
own children are laid out as direct children of the parent. That's why a `Repeater` inside a `Row` flows
horizontally. `visible = false` on an inline container hides all of its children. `ListView` isn't inline. It's
a scrolling `ScrollView` whose children come from `model`/`delegate`, and it doesn't go through `__children`: it's
virtualized (below).

**ListView virtualization.** `imlui.ui.elements.list_view` extends `ScrollView` (its `renderContent` hook) and asks
the Lua side for the delegates it shows, never for all of them. Each render it calls `__count(self)`, which resolves
the model and drops cached delegates the model no longer has, then `__range(self, first, last)` (a read, like
`__children`) for the delegates of indices `first..last`, built on demand into a cache (`self.__view`: by index,
or by key with a `key` function, at most max(`cacheSize`, 4 x shown) entries, the ones shown longest ago dropped
first; the element passes its `cacheSize`, 256 by default, to `__count(self, cacheSize)`).
The element keeps a height per index: `itemHeight` when set (the step from one item to the next, `itemHeight` plus
`spacing`, at least a pixel), else measured when the item renders (a change under
half a pixel is ignored, so whole-pixel rounding doesn't move the estimate), with the measured ones' average for the
rest. From the scroll position it finds the first item in view (the anchor) and renders a margin of half the view's
height above it, placed by the heights known so far, then the items from the anchor down one after the other at the
heights they render at, asking for delegates in chunks until it passes the view and the margin. A dummy item at the
content's total height gives ImGui the scroll range. When the measurements move where the anchor starts, it scrolls
by the same amount (`SetScrollY`, applied on the next frame), so the items in view don't jump; new heights request
a frame (at most `layout::maxSettleFrames` in a row). It reuses the [culling](#culling) rules: the margins also
extend to what `cull::outOfView` counts as in view (a view's height more while a nav move scores items; the chunks
asked for past the list's own limit are then a view's height of items each), and an
item that `cull::held` (the active item, the nav focus, an open popup, a non-visual element) renders on the next
frames at its place even out of range, up to 16 per list.

Where an item starts, and which item is at the view's top, come from a **step tree** (`ListView::StepTree`, a Fenwick
tree over the measured heights): each node holds its range's measured heights' sum, how many are measured and how
many take space, so a range's steps are `heights + unmeasured x estimate + spaced x spacing`, and a new estimate or
`spacing` needs no update. Finding the anchor, placing the margin above it, `positionViewAtIndex`, the pinned items
and the correction that keeps the view still are O(log n), not a walk from the first item (a million-row list
scrolled to its end); a model that grows appends to the tree, one that shrinks cuts it. A negative `spacing` as large
as an item would make steps of zero or less (every item at one place, and no number of them would fill the view): the
tree has a floor, `1 - spacing` for a negative one (else 0), under which it counts no measured height or estimate, so
each step is at least a pixel and the descent stays valid (changing it rebuilds the tree). Items are placed on whole pixels: ImGui truncates
the cursor after each item, so a height measured at a fractional y depended on that fraction, which follows the
estimate, and the two could keep each other changing. Items that take no space (a delegate that returned `nil`, a
hidden or non-visual element) are stepped over a run at a time; a run of more than 256 of them in range isn't
visited in full on every frame (its delegates asked for and checked), but a probe of 32 of them is, at an offset that
moves on each frame, so one that takes space again shows within the run's length / 32 rendered frames. A shorter run
is visited in full.

**Heights by row.** `__count` returns a C++ list model as its second result. The element remembers the model's
object id and revision; on a render where the revision moved it asks the model for its change log since then
(`ListModel::changesSince`) and applies it to the heights: an insertion inserts unmeasured ones, a removal erases, a
move rotates, a sort (`rowsRemapped`) permutes by its mapping, a reset makes every height unmeasured, and the pinned
indices move with their rows. Appends and changed rows need nothing (the length check appends; a changed row keeps
its height as the best guess); anything else is applied to a copy, kept only when every change fits the heights
shown, then the sums and the tree are rebuilt (O(n)). A log that doesn't reach back (more than its 64 entries) leaves
the heights per index. Without a delegate, `followBottom` and `positionViewAtIndex` steer the own children's
`ScrollView` stack: the content height is ImGui's cursor after it, and a position's target is found by stacking the
visible children's sizes from the layout cache as `Renderer::renderStack` does (the gap, ImGui's whole-pixel line
advance), on the frames a position is pending.

**List models.** A C++ list model (`imlui.types.list_model`, see [List models](extending.md#list-models)) reaches Lua
as one full userdata per model and state, found again through a weak-valued registry table keyed by the model's
object id (so it never names a newer object at a reused address). It holds a raw pointer and the model's
`ScriptObject::Handle` (whether the model still lives; nothing in C++ points back into the state), plus a
`shared_ptr` when it was pushed from one, after a tag (an address no Lua code can write into a userdata's bytes): a
value is recognized by its size and tag, not its metatable, so its `__gc` called by a script (reached with
`debug.getmetatable`) on a foreign userdata does nothing, and on a model value finalizes it once, leaving a dead model.
Its metatable's `__index` converts a row on demand, `__len` counts, and `__imlui_model` holds the functions the prelude
calls directly (`count`, `revision`, `hasKeys`, `key`); `getmetatable(model)` returns only `{ __imlui_model = ... }`
(its `__metatable`), not the metamethods. The model
keeps an id per row (`m_rowIds`, started on the first read), moved along by the notifications and renewed by
`rowsChanged`/`reset`; the value's user value caches converted items by row id with weak values (collectable items
only), so an unchanged row is the same table while a delegate holds it, wherever the row moved. The prelude's
`repeaterChildren`, `listCount` and `listRange` tell a model from a list by that metatable (`modelFns`): an unchanged
`revision()` (with the same length and `key`) returns the last list or skips the drop pass, and `__range` then finds
each index's entry without reading the row or its key (`atIndex`); an entry whose item is no longer its row's is
rebuilt (`fresh`); without a `key` function, the model's keys are the key (`keyFunction`), read without converting
rows. A model singleton (a type with a `LuaConvert`) is installed as that value instead of a singleton box.
`__imlui_model` also holds `set` (`model:set(i, v)`, through the virtual `ListModel::setFromLua`, which `VectorModel`
implements once `setScriptWritable(true)`) and `listen`, which the prelude's `connect` calls for a model target: it
checks the signal (`ListModel::signalNames`), marks the model as listened to and adds the state's main thread to a
module-level list of listening states (a userdata in its registry takes it off as the state closes). Each notification
of a listened model then calls the prelude's dispatch for the model's value in each of those states (found through the
values table by object id), with 1-based arguments, right after the change. The prelude keeps a model's connections
in a strong table (the value must stay the one found again), dropped with its last disconnect. A model also keeps a
**change log** once something asked for it (`changesSince`): the last 64 notifications, each one revision, a repair of
the bookkeeping as a reset, and the mapping of the latest sort only (each is a row count long).

A tree is walked at most `Renderer::maxDepth` (256) levels deep: each element rendered or asked for its intrinsic
size or fill, and each inline container spliced in, is a level. Deeper is almost surely a cycle (`a[1] = b; b[1] = a`,
a `Loader` that shows its own ancestor), which would overflow the native stack; the levels past it are skipped and
"element tree nested deeper than 256 levels" is reported as a script error. A level is also cut when less than
`Renderer::stackReserve` (256 KiB) of the thread's native stack is left (`imlui.platform.stack`, `stackRemaining()`):
"element tree nested deeper than the native stack holds (N levels; ...)". A level takes about 2 KiB of stack in a
Debug build, 1.6 KiB in Release and 8 KiB under AddressSanitizer, so with a 1 MiB main-thread stack (the Windows
default) only a sanitized build would run out before 256 levels; sanitized programs on Windows get an 8 MiB stack (see
[Development](development.md#building-and-testing)), so they nest as deep as the others, and a host that renders on
a thread with a small stack gets the error instead of a crash.

Layout notes. ImGui lays items out as they are submitted, so a container must decide where a child goes, and how
much width it gets, before the child draws. imlui's layout is built on that: **constraints go down** (layout boxes),
**sizes come up** (intrinsic sizes, else the layout cache), and a stale size **converges** within a frame.

- Each **visual** element is wrapped in an ImGui group, so it counts as exactly one layout item (a label plus a
  field behaves as one item in a `Row`), and its group's size is what the layout measures. An element that submits
  no ImGui item (a `Table` without columns, a `RadioGroup` or `SegmentedButton` without a model, a `Column` with no
  visual child) would leave a group ImGui measures by the last item before it (`EndGroup` takes in the last item's
  rect): the renderer ends such a group with an empty item where it began, so it measures zero, as its intrinsic size
  says.
- **Non-visual** elements (`ApplicationWindow`, `Window`, `Dialog`, `ModalNavigationDrawer`, `Snackbar`, `Timer`,
  `ImGuiDemo`, `MenuBar` (it draws in its window's menu bar, not in the content), any registered with
  `visual = false`, and typed elements declared `nonVisual()`) take no layout space or spacing.
- **Constraints go down through layout boxes** (`imlui.ui.layout_box`). A container that gives its children less
  than the ImGui window's content region pushes a box (`layout::BoxScope`, a right edge in screen coordinates): a
  `Column` with a `width` or `padding`, each `Grid` cell, each `Row` child (`Frame::Child::render(right)`).
  Containers that open a region (`Card`, `ScrollView`, `Window`, `Dialog`, `ApplicationWindow`) push a root box for
  it. Everything that sizes, aligns or wraps by "the available width" reads the box, never
  `ImGui::GetContentRegionAvail()`: `resolveSize` through `Frame::resolvedWidth/resolvedHeight` and `md::itemWidth`,
  `md::text` (`align`, `wrap`), `md::divider`, the stack `align`, and the containers that fill. The available width
  is `box right - cursor x`, so `Indent`, `SameLine` and a layout's x positions shrink it. A box also sets ImGui's
  item width and text wrap position (`PushItemWidth`, `PushTextWrapPos`), so raw ImGui widgets in a custom element
  follow it. A box belongs to the ImGui window it was pushed in: in another window (a popup, a child window without
  a box of its own) the queries read that window's content region, and where ImGui narrows the region under a box
  (a table cell), the narrower edge wins. No ImGui internals are touched.
- **The fill policy lives in the type.** Whether an unset `width` fills is declared once, with
  `TypeBuilder::fillsWidth()` / `fillsWidthWhen(pred)` (`Card`, `TextField`, `Slider`, `Grid`, `ScrollView`,
  `Table`, `TabBar`, `Section`, `ListItem`, `NavigationItem`, `Plot`, `Canvas`, `TopAppBar`, `NavigationBar`,
  `Divider`; wrapping or aligned `Text`, `Spacer { fill }`). The element's `Frame` applies it (`size("width")` reads
  `-1`, `resolvedWidth()` fills), layouts read it before rendering (`Frame::Child::fillsWidth()`), and the `md::`
  widgets have no fill default of their own: to them a width of 0 is their natural width. A container fills by its
  **content** too (`Element::contentFillsWidth`, asked while its `width` is unset): a `Column` that holds a fill, a
  `Row` that has fills or a `justify`. The rule behind both: an element whose width depends on the available width
  fills, so a `Row` gives it a share (and asks its size with that share) instead of the width left after it.
- **Sizes come up**, before rendering when they can: an element that can tell its size implements
  `Element::intrinsicSize(frame, maxWidth)`, the size it renders at with `maxWidth` available (a fill: the width it
  takes of it). Every built-in leaf whose size follows from its props, the font and the theme does, measured by the
  helper its widget draws with (`md::textSize`, `md::buttonSize`, `md::checkboxSize`, `md::chipSize`,
  `md::textFieldSize`, `md::progressSize`, ...), so the two can't drift: `Text` (wrapped: the size it wraps to;
  aligned: its offset and line), `Icon`, `Image`, `Link`, `Button`, `IconButton`, `Checkbox`, `Switch`,
  `RadioButton`, `RadioGroup`, `Chip`, `SegmentedButton`, `ListItem`, `TextField`, `TextArea`, `Slider`, `SpinBox`,
  `ComboBox`, `ColorPicker`, `ProgressBar`, `CircularProgress`, `BusyIndicator`, `Divider`, `Separator` (plain),
  `Spacer`, `Plot`, `Canvas`, `NavigationItem`. Containers **compose** theirs when all their visual children have
  one: `Column`, `Card` and `Section` through `Frame::stackSize` (the stack `renderStack` draws, with `spacing`,
  `align` and ImGui's whole-pixel line advance), `Row` through the plan its render uses, `TopAppBar` and
  `NavigationBar` (fixed heights). A child without one makes its container's unknown too. Otherwise the size comes
  from the **layout cache** (`imlui.ui.layout_cache`): the `Renderer` records every visual element's group size under
  its ImGui ID (`Frame::Child::id()`), and a layout reads it on the next frame. A stack sets each child's x to its
  own left edge (ImGui would start every line after the first on the window's whole-pixel indent), and a `Row`
  aligns heights on whole pixels, so a stack inside them takes the size it composes.
  `Frame::Child::expectedSize/expectedWidth/expectedHeight` give the intrinsic size, else the cached one: `Row` (non-fill widths, heights for `align`), the stack `align`, `TopAppBar` actions and
  `NavigationRail` destinations place children by them. Containers' own aggregates go through the cache too: an
  elevated `Card`'s shadow height, and an auto-sized window's widest claim and widest aligned child.
- **Convergence.** Placing a child by a size tells the cache so (`expectedWidth`/`lastWidth` and friends, or
  `layout::assumeWidth/assumeHeight`); when the child then renders at another size (by more than half a pixel), the
  cache requests another frame. Rendering is on demand, so without this a label a `Timer` or a posted change made
  longer would stay misplaced until the next input; with it the layout settles by itself, and a settled layout asks
  for nothing. A size that keeps changing for more than `layout::maxSettleFrames` (8) frames in a row stops asking
  (logged once at debug level), so a layout that can't settle doesn't render forever.
- **Retention.** A hidden page (another `TabBar` tab, an `If` branch, a collapsed `Section`) keeps its sizes, so it
  is in place, and seen, on the frame it comes back. An entry is dropped only when it is old both in frames and in
  time (`layout::keepFrames` 600 frames and `layout::keepSeconds` 60s, looked for every `layout::ageSweepFrames` 64
  frames, as a walk over the whole cache costs ~1 µs per hundred entries: on-demand rendering renders few frames while
  idle, an animation many a second), and above `layout::maxEntries` (16384, about 2 MB) the least recently used go
  first (elements that come and go every frame), down to `layout::capTarget` (7/8 of it, so the walk that finds them
  is due only after as many new entries); entries used on this frame or the last are never dropped, and when those
  alone hold the cache above the cap, the next try waits `layout::capRetryFrames` (64) frames or until the cache
  grew by an eighth of the cap, instead of walking it on every frame for nothing. Keys are
  the element's ImGui ID in the parent's ID scope, made from its identity (see [Element identity](#element-identity)),
  stable for as long as the element lives: `TabBar` pages are the same elements every time, and `Repeater`/`ListView`
  keep a delegate while the item at its index doesn't change (with a `key`, while an item with its key is in the model). A new element never finds a dead one's entry, even
  when Lua allocated its table at the dead one's address. A new ImGui context starts empty.
- **First appearance.** A child with neither an intrinsic size nor a cached one, which a layout must place
  horizontally by its width (under a non-start stack `align`; in a `Row` that has fills or justifies; a `TopAppBar`
  action; a non-filling `NavigationRail` child), renders **unseen** for its first frame
  (`Frame::Child::renderUnseen()`: an empty clip rect, so it is measured but nothing is drawn or hovered) and
  requests the next frame, which shows it in place. Only where a wrong guess would misplace things far: a `Row` that
  only aligns heights (the default `align = "center"`) shows such a child at the top and aligns the others among the
  known heights, then aligns them all on the requested frame, a vertical shift of a few pixels for one frame.
- **Fills under the stack `align`** need no size from anywhere: a fill or fill-minus child is the box's width (less
  N), placed by it and rendered in a box as wide as the stack from where it starts, so it resolves to that width
  again. A fill-minus child under `align = "center"` is centered with N/2 on each side on its first frame.
- **One sync a frame.** A layout's questions about a child (`fillsWidth`, `intrinsicSize`, `as<T>()`) and its
  render share one property sync while no Lua code that may change tables ran in between (`luaui::changes()`), so
  a `Row` child's bindings run once a frame; a handler that ran in between makes the render sync again. The answers
  are memoized the same way (`TypeRegistry`, per element: `fillsWidth` once a frame, `intrinsicSize` once a frame per
  `maxWidth`), so composing sizes through nested containers (a stack's `align` asks a `Row`, which asks a `Column`,
  which asks its children, and then each of them renders) neither syncs nor measures an element twice; a sync of the
  element, or Lua that may change tables, drops them. The props every pass reads of every child before any sync,
  `visible`, `width`, `fillWidth` and `height` (`imlui::shown`, `sizeProp` in `imlui.ui.props`), are memoized the same
  way when they are bindings: per element table and binding, for the frame while `luaui::changes()` stands still
  (a plain value is read directly, which costs less than the lookup). A child's identity and kind come from one
  lookup of its instance (`Renderer::Types::identity`), and the passes of a frame share them, its `visible`, `width`
  and whether it fills through the children memo (above). The skip
  doesn't trust the count alone: each sync keeps a fingerprint of the element table's declared fields (their raw
  values: numbers and booleans by value, strings by Lua's identity of them (`lua::strid`: object, length and hash),
  tables and functions by identity), and a skip compares it, so a
  write that bypassed the count (a raw `lua_setfield` from C++, a binding that writes its own element) still reaches
  the render on the same frame. A debug build reports such a write as a script error (`Gauge: a declared field of the
  element table changed without luaui::changes() counting it ...`): the code that made it probably writes other
  tables the same way, which no fingerprint sees (what bindings read, a nested model table changed in place). C++
  that writes Lua writes through `luaui::Node::set` (or calls `luaui::noteChange()`).
- **Static properties sync once.** Across frames, the fingerprint also decides how much a sync reads. A full sync
  records which declared properties hold a *dynamic* raw value: a function, a `bind()` or any other table (changed
  in place, which the fingerprint can't see), userdata, and, when the element table has a metatable of its own, the
  fields it doesn't hold (its `__index` answers). While the fingerprint (raw fields and metatable) and
  `themeGeneration()` (a color role resolves through the theme) are what they were at the last full sync, and that
  sync ran to its end, a sync converts only the dynamic properties: a plain value would convert to what the
  instance holds already, and the setters run only on a change anyway. Any write to the table is seen: element
  tables have no `__newindex` (their shared metatable only has `__index`), so `el.text = "x"` is a raw store, which
  changes the fingerprint (a per-table version counter would need a proxy table, since `__newindex` only runs for
  absent keys). So a `nil` reset, a value that becomes a function or back, and a `notify` write-back of a plain
  value all make the next sync full; `componentComplete()` follows the first sync, which is always full. The
  per-sync cost left for static properties is the fingerprint's raw read. A property the C++ side changed without
  `notify()` is no longer put back from a plain table value every frame (see [Registering C++
  types](extending.md#property-sync)).
- **`Row` is a flex row.** Before rendering it asks each child whether it fills, gives the fills equal shares of
  the width the others take (their expected widths), asks the fills' heights with their share, and renders each fill
  in a box of its share (fill-minus resolves against it, wrapping text wraps at it). Every other child's box ends
  where the children after it start.
- **Auto-sized windows** (a `Window` with `autoResize`, a `Dialog`, menus, anchored popups, the error overlay) take
  their content's width, so nothing inside may size itself by the window's width: a fill would keep the window as
  wide as it ever was (ImGui fits the window to last frame's content, which the fill made as wide as the window).
  Their root box is **shrink-to-fit** (`layout::shrinkToFitBox(min, max)`): a fill (`availableWidth()`) resolves to
  the minimum content width, widened by `layout::claimWidth(natural)` to the widest claim of the last frame (menu
  rows claim their natural width, a `Dialog` its title), never to the window's width. Content may grow past it up to
  the maximum, where text wraps (`Box::wrapRight`). The stack `align` in such a box places children in the widest
  child of the last frame. So the window's width is a function of its content: stable frame to frame, and it
  shrinks back when the content gets shorter; a changed claim or widest child converges like any cached size.
  Sizes: `Window` fills `width` (240dp when unset) and wraps at the viewport's right edge; `Dialog` 280–560dp (or its
  `width`); menus at least 112dp, as wide as the widest row. The `Snackbar` doesn't auto-size at all: it computes its
  width (`md::snackbarWidth`: message + actions + padding within 344–672dp, at most the viewport less 32dp) and sets
  it; a longer message wraps inside it (`md::snackbarLines`) and only the height grows.
- **What still lags a frame:** only children without an intrinsic size: a custom element that doesn't implement
  it, a container holding one, and the containers whose size depends on state outside their props (`ScrollView`,
  `Grid`, `Table`, `TabBar`, `TreeNode`, `NavigationRail` (the available height), a titled `Separator` (ImGui draws
  it to the window's edge), wrapping `Text` directly in an auto-sized window, an aligned stack in one, a fill
  height). Their placement is one frame behind when their size changes, and settles on the requested frame; their
  first-ever appearance is unseen for a frame where their width places things, and a few pixels off vertically for a
  frame in a centered `Row`. A `Card` lays out like the rest (its intrinsic size is its content's), but ImGui fits
  its child window to its content a frame later, so the card itself grows on the frame after its content does
  (another frame is requested); out of view, ImGui doesn't lay out its content at all, so it keeps its size there.

### Culling

Only what is in view renders. The stacks (`Renderer::renderStack`: `Column`, `ScrollView` and a `ListView` without
`delegate`, `Card`, `Section`, `Tab`, `Window`, `Dialog`, `ApplicationWindow`, ...) **cull** a visible visual child
before rendering it (`Renderer::skipOutOfView`, `imlui.ui.culling`): when the layout cache has a settled size for it
(`layout::settledSize`: the last two sizes it rendered at were the same) and the rect that size takes at the cursor
(with the stack's `align` offset) is entirely outside the current window's clip rect, widened by `cull::margin`
(32 dp), the stack lays out an ImGui `Dummy` of that size there and moves on. `EndGroup` (a rendered child's group)
and `Dummy` lay out and add an item of a size the same way (`ItemSize`, `ItemAdd`), so the cursor, the spacing,
the window's content size (the scrollbar) and the positions of the children in view are exactly what they would be
with every child rendered. A culled child isn't synced or rendered: its bindings don't run, its widget doesn't draw
or measure text. A `Row` is culled as a whole by the stack it is in; its children aren't culled one by one (they sit
side by side). A `Table` clips its own rows (`ImGuiListClipper`).

`Grid` culls **whole rows**. At each row's start (`cull::nextTableRow`, `ImGui::TableNextRow`) it knows the row's
top; a row's height, the distance from its top to the next row's, is kept in the layout cache under a key made from
its first cell's child. A row whose settled height puts it out of view is made that tall (`cull::reserveTableRow`,
what `TableNextRow`'s minimum row height does) and its cells aren't entered: the visual children that would fill them
are skipped (a hidden child still takes its cell), non-visual children still render. The rows after it start where
they would. The last row has no next row to measure it by and always renders.

A container walks its children through `Renderer::Culling`, which keeps a memo of them by position from the last
frame (the table's address, its ImGui ID, whether it is visual). A child whose table is the one at its position last
frame needs no type lookup or id for the cull test, so a long list's culled children cost a few table reads and a
cache lookup each. (A memo entry is wrong only for a table Lua collected and reallocated at the same address and
position between frames: that child is laid out at the dead one's size until it comes into view, where it renders
and is looked up afresh.)

The culled child's cache entry is only read (`settledSize` marks it used, so it isn't dropped by age, and it counts as
live for the `maxEntries` cap, which a list with more children than that grows past), never recorded or compared, so
it keeps its size and asks for no settle frames. The entries of what is *inside* a culled child (a `Row`'s controls)
aren't used while it is culled, so they age out like a hidden page's (after `keepFrames` and `keepSeconds`, or under
the cap); a child that comes back then places its content by intrinsic sizes, or renders it unseen for a frame. Its
size is the one it had at the width and the DPI scale it last rendered at: on a frame the stack's (or grid's) width or
`dpiScale()` differs from the last frame's (both kept in the memo; a resize, a zoom, another monitor's scale),
nothing is culled, and a child whose size changes with the width renders until it settles again. A size recorded at
another scale isn't settled (`layout::settledSize` compares the scale it was recorded at), so after a zoom the
children below the view converge to their new sizes like a page's on its first frames, instead of keeping the old
ones until they scroll into view. Turn it off with `ui.setCulling(false)` (every container; on again in a new Lua state) or
`cull = false` on one container (its own children), for debugging and comparison.

Not culled:

- **A child without a settled size** in view or above it: its first two frames, or while its size changes (a `Card`
  whose window fits its content a frame later, text that wraps at a new width), so the size the stack lays out is
  right. **Below the view** of a window that scrolls (`cull::belowView`), such a child renders only while the frame's
  `Renderer::convergeRenders` (256) last, so its size settles; past them it is laid out at its last size and another
  frame is requested (`Renderer::requestConvergeFrame`, at most `maxConvergeFrames` 120 in a row). Nothing in view is
  placed after it, so a size still converging only moves what is out of view, and the scroll range becomes exact over
  a few cheap frames. Without this, every child of a long page rendered on its second and third frames too (the
  scrollbar appears on the second and changes the width the children get, so they settle only on the third): about
  90 ms each for 5000 `Row`s of controls. The same holds on a frame the stack's width changed (a resize), where only
  the children below the view are culled. A child **never measured** (a long page's first frame), below the view and
  past the frame's converging renders, is laid out at the average height of the siblings laid out before it (no
  width, so it widens nothing) and measured on a later frame, unless its subtree holds a non-visual element
  (`Renderer::holdsNonVisual`: a walk over its tables, kinds only, no sync or render, remembered per child): that one
  renders, so a `Dialog` declared anywhere in the page pins and opens from the start. "Below the view" means in a
  window whose height doesn't follow its content (`cull::belowView`): not an auto-sized window, a `Card` (a child
  window that grows to fit) or a window fitting itself on its first frames, where what is past the clip rect is what
  the window grows to fit. An element whose render laid out anything by an unsettled size (an estimate, a last size)
  records its own size as provisional (`Renderer::noteProvisional`, `layout::recordSize(..., provisional)`): a `Row`
  may place by it, but it doesn't settle, so it isn't culled before its content has converged. `Grid` rows follow the
  same rules (an estimated row reserves the average height of the rows before it, a cell holding a non-visual element
  still renders in its column, and its height isn't recorded). On a page's first frame this leaves building the
  delegates in Lua as most of the cost.
- **Pinned children.** Around each child it renders, the stack watches ImGui's state (`cull::watch` / `cull::held`):
  whether the child's render held the active item (`ActiveIdIsAlive`: a `TextField` being edited, a `Slider` being
  dragged), the nav focus (`NavIdIsAlive`), began an open popup (a menu, a combo box's list), or rendered a
  **non-visual** element (`Dialog`, `Window`, `Snackbar`, `ModalNavigationDrawer`, `Timer`, ...: no rect in the
  flow; `Renderer::renderElement` counts them, `cull::noteNonVisual`). Such a child is pinned (`cull::pin`) and
  renders on the next frame too, wherever it is; so a field being edited keeps its edit after being scrolled out of
  view, and a dialog declared inside a long page opens. Pins are recorded per stack level (each stack pins its own
  child that holds them), so only the path to the held item stays, and its siblings are still culled.
- **Keyboard and gamepad navigation.** While a nav move request scores items (`NavMoveScoringItems`: arrow keys,
  Page Up / Down, Tab), the view is widened by its own height above and below, so the item the move lands on is
  submitted and ImGui scrolls to it.
- Non-visual children of a stack are rendered where they are, never culled. Ticking elements (`Timer`) tick whether
  or not they render at all.

Limits:

- A culled child's bindings don't run, so a change that would resize it (a longer text) shows, and shifts what
  follows, only when it scrolls back into view (a frame later than with culling off for the positions after it).
- What a culled subtree would *start* to hold isn't seen: a `Dialog` behind an `If` that is off when the subtree is
  culled, an element that would call `SetKeyboardFocusHere` or open a popup from a binding. Those act when the
  subtree is back in view. A `Dialog` that is in the subtree all along is pinned, so opening it works anywhere.
- Nav: Tab from the last item wrapping to the first, or a move that skips more than a page, can miss culled items
  (they aren't submitted); ImGui then stays or picks the best item submitted.
- `visible` is still read for every child (a hidden one takes no space), so a `visible` binding runs.
- A culled child isn't asked for anything else either: `self.parent` links, ids and element lifetimes are kept by the Lua
  side and don't depend on rendering; `Repeater`/`ListView` still build every delegate (`__children` runs over the
  whole model). The stack still walks every child (a `__type` read, its id and a cache lookup), which is the cost
  left for a very long list.

### Element identity

Every `ScriptObject` gets an id when it's constructed (`objectId()`): a 64-bit count, unique for the process's
lifetime and never reused. Lua frees an element table's memory when it collects it and may allocate the next table
at the same address, so an address isn't an identity across time; the id is. It identifies an element wherever
something outlives a frame:

- **ImGui ID scope and layout cache key.** The renderer asks the registry for the element's id
  (`Renderer::Types::elementId`, which creates the instance of a table built without the constructor) and pushes it
  as the element's ImGui ID scope; `Frame::Child::id()` is the same ID seen from the parent, and the layout cache
  key. So a new element never inherits a dead one's cached size (misplaced for a frame) or its ImGui state (an open
  tree, a scroll position, a text edit in progress). A container that renders a child's children itself pushes the
  child's scope with `Frame::Child::pushId()` (`TabBar`'s pages). An element without an instance (its constructor
  threw, which is reported) isn't rendered.
- **Ticking.** The ticking list holds `(id, Element*)`. `Element::tickingElements()` returns ids and
  `Element::findTicking(id)` the element only while that very element lives and ticks, so a `tick()` whose handler
  destroys a later element and creates another at its address can't make the loop tick the newcomer in the dead
  one's place. It is a hash map by id (O(1) `findTicking`, `isTicking` and stop) next to a start-order vector of
  `(id, sequence number)` whose stale entries (a stop; a restart gets a new number and goes last) are swept once they
  outnumber the live ones. The frame's loop (`tickElements`) takes the ids once into a buffer kept between frames
  (`tickingElements(out)`), so an element that starts ticking mid-loop ticks from the next frame on.

A hot reload builds new elements, so they start fresh too: no cached sizes and no ImGui state from the old tree.

### Element ids and parent links

Both are kept by the DSL (`src/resources/imlui.lua`); C++ calls element functions in their scope and reads
`parent` through the types' shared metatables.

- **Id scopes.** A stack of scopes, each `{ ids, what }`. `ui.component(fn)` pushes a new scope around
  `fn(props, ids)` and `repeaterChildren` one around each `delegate(item, index, ids)` it builds. Every element
  built while the stack isn't empty is recorded in `scopeOf[element] = scope` (weak keys). The resource searcher
  runs a module's top level with an empty stack. An async function's coroutine has a stack of its own (in its task),
  swapped in while it runs, which starts with the scope it was called in; so does a coroutine a script creates: the
  DSL replaces `coroutine.create`, `resume`, `wrap` and `close` with ones that keep a stack per coroutine (`coScopes`,
  weak keys) and swap it in for each resume and close. A coroutine that yields inside a scope then keeps it to itself
  instead of leaving it on the resumer's stack.
- **Functions in their element's scope.** At load the DSL hands `scopeOf`, `inScope(scope, fn, ...)` and
  `scopeStack` (whose `[1]` is the scope stack in use: `step`, `finish` and `closeTask` update it when they swap an
  async function's stack in and out, and the coroutine wrappers when they swap a plain coroutine's) to C++
  (`native.setScopeHooks`, kept at registry keys by `imlui.lua.element_scope`). Every C++ call of an element's function runs inside a `luaui::ElementScope`: when the
  element has a scope, it appends the scope to the stack in use (`stack[#stack + 1] = scope`) before the call and,
  when it goes, removes the innermost one from the stack in use then, as `inScope`'s to-be-closed `POP_SCOPE` does,
  with no Lua call in between; otherwise the call is unchanged (one registry lookup and one table lookup). It reserves
  the Lua stack room of that pop when it is made (`lua::checkstack` keeps it for the running C function), so the pop
  can't fail and the scope never stays active. Without the stack table (or without room for the reservation) it falls
  back to `luaui::scopedArgs`, which inserts `inScope` and the scope below the function. The callers: `Node::push` (bindings), `Node::emit`, `ScriptObject::emit` and `notify` (typed
  signals, `on<Name>Changed`), `Canvas`'s `onPaint`. On the Lua side, `resolve` (`model`,
  `condition`, `Loader.item`, `Responsive` class functions) does the same with `scopeOf[self]`, and `setTimeout`,
  `setInterval`, `watch`, `onFrame` and `connect` run their callback in the scope active when they are called.
- **Callbacks owned by a scope.** What holds those callbacks (the watcher lists, the frame callbacks, the timers,
  the signal listeners) holds a record (`newRecord`), not the function. At app level the record is `{ fn }`, `fn`
  running the callback at app level (`appRecord`), also when a component's code triggers it synchronously (a state
  write, an emitting method). The timers of `sleep` and `timeout` always get such a record: they belong to their
  futures, so an async function awaiting one in a scope that goes away still resumes. In a scope it is weak-valued, `{ [2] = scope }`, and the function, which runs in the scope and so holds it, is
  `ownedFns[scope][record]`, an ephemeron (weak keys): the scope is kept only by its elements (`scopeOf`), so once
  they are collected the callback goes too, without pinning the elements it refers to. A record whose function is
  gone is skipped and pruned: a timer at the next `ui.__tick`, a watcher or frame callback when its list is called,
  and every list when it has doubled since it was last pruned (`addRecord`), so a delegate rebuilt over and over
  (scrolling, a changed model, the cache trimming it) leaves nothing behind. Removing a callback (`stop()`,
  `clearTimer`, a fired timeout, `disconnect`) empties its record.
  `ui.registerId` registers into the innermost scope, or into `ui.ids` (app level, checked with `ui.checkId`) when
  the stack is empty; only `ui.ids` is behind the free names (`ui.env`). Pushes pop through a to-be-closed
  variable (`local _ <close> = POP_SCOPE`), so a component or delegate that raises leaves the stack as it found it.
- **Weak ids.** `ui.ids` and every scope's `ids` are weak-valued. An element registered under an id is also kept in
  a strong `pinned` list until the next `ui.__tick`, which covers the window in which a script has built an
  element but not yet put it in the tree. After that only the tree (or the script's own references) keeps it.
- **Duplicates.** The first element registered under an id in a scope keeps it; another one is reported with the
  scope's description (`the app scope`, `component (file:line)`, `Repeater delegate (file:line)`). `ui.__load`
  starts with an empty `ui.ids`, and a hot reload has a new state anyway.
- **Parent links.** One side table, `parents[element] = parent` (weak keys and values; `imlui.types.parents`,
  in the registry). Every element shares its type's metatable (`TypeRegistry`'s `pushTypeMeta`; `types.meta(name)`
  gives it to the Lua-side containers before they have an instance), whose `__index` is a C function: `parent`
  from `parents`, anything else from the methods table. Elements of a type that isn't registered share the DSL's
  `PLAIN_META`. Both metatables carry `__imlui_shared`, and `Node::pushRaw` (every C++ property read) skips such a
  metatable: it reads the table raw, so no property read calls `__index` (a script's own metatable on an element
  still runs). No element has a metatable or proxy of its own, and writes go straight to the table. A raw
  `parent` field (a script assigned it) would shadow the side table, so `syncInstance` drops it, and reports it in
  debug builds. The constructor (`finishElement`) links its children (positional,
  `menu` / `menuBar` / `header` / `otherwise`, a `Responsive`'s classes) to its *holder*: itself, or for an inline
  container its own parent, so inline containers are skipped. Most elements are built from a fresh table (no
  metatable, no `parent`, `__inline`, `__list`, `__box` or element-valued prop besides positional children); for
  those, a registered type's constructor takes a shorter path with the same result: `types.attach(props, name)`
  sets `__type` (the table resized once for it and `__native`) and the type's metatable, and only the positional
  children are linked, read without a `rawget` each. When an inline container gets a parent, its
  children are re-linked to the new holder. Delegates and `Loader` / `Responsive` items are linked when built or
  shown.

## Hot reload

`Engine::reloadNow()`:

1. Clears recorded errors and, through `HostSettings::reload`, remembers the host settings a script can change
   (the theme, culling, the window title, the zoom shortcuts, a pending zoom or window size), then resets the
   theme to `Theme{}` (seed `#6750A4`, dark) and turns the zoom shortcuts on, before the script runs, so what its
   top level sets wins.
2. Creates a new `lua_State`, opens the standard libraries, registers `imlui.native` (a `package.preload`
   entry) and the Canvas painter metatable, and installs the registered C++ types and singletons
   (`TypeRegistry::install`: the `imlui.types` library the DSL constructors use, methods tables, singleton
   globals). Before it links a singleton that an earlier state had, `install` calls its `scriptReloading()`, while
   the singleton is still linked to the old state: it stops work started for the old script.
3. Registers the resource loader (`luaui::registerResources`): the `imlui.resource` library and a
   `package.searchers` entry that finds modules in `imlui:/`. It also locks `require` to the resources: the stock
   file, C and all-in-one searchers are removed (only `package.preload` and the resource searchers are left),
   `package.path` and `package.cpath` are `""` (so `LUA_PATH`/`LUA_CPATH` from the environment are dropped too) and
   `package.loadlib` is nil. A host is path-free, so a mistyped module name can't load a stray `.lua` from the working
   folder or a planted DLL; a plain Lua library an app wants goes into its resources like its own scripts.
4. Runs a boot chunk: `require("imlui")` (`imlui:/imlui.lua`), `ui.__load(entry)` (`app:/main.lua`, run in its
   own environment over `ui.env`, see [Resources](#resources)), and returns the root, `ui.__tick` and
   `ui.__overlays`. The DSL keeps the whole `debug` library as a local of its own (it reads `debug.getinfo`, the
   registry, and sets a script chunk's `_ENV` with `debug.setupvalue`); scripts get it too only with
   `EngineConfig::fullDebugLibrary`, which `defaultConfig()` sets in a dev build of the library's files only: the build
   tree's `imlui` with `IMLUI_DEV_PATHS=ON` (the app's own setting when imlui is a subproject), never an installed
   imlui (`imlui_files` is always the shipped variant), whatever build it was installed from. The decision lives in
   `default_config.cpp`, compiled once per variant (the compile definition `IMLUI_FULL_DEBUG_LIBRARY` on `imlui` and
   `imlui_files_install`), not in `imlui_core`, which both share. The Engine passes it on as `NativeHooks::fullDebug`,
   which `imlui.native` gives the DSL as `fullDebug`; when it is false the DSL replaces `debug` and
   `package.loaded.debug` with a table holding `traceback` alone, so a script can't reach the registry, upvalues or
   the metatables the DSL and C++ hide. An app that wants the whole library with an installed imlui sets the field
   itself.
5. On failure (syntax error, runtime error, or a non-table return), it closes the new state, points the
   singletons back at the old one, puts back the settings remembered in step 1 (what the failed script set while
   loading, `setTitle`, `setZoom`, `setWindowSize`, `setTheme` and the rest, is undone) and keeps the old UI. On success, it replaces the
   old state and applies the window title, size (only if it changed since the last load) and icon (the root's raw
   `icon`, else `imlui:/icon/icon.png`; the file joins the watched names). Closing a
   state destroys the C++ instances of its elements and detaches the singletons from it. Handlers and listeners
   (`connect`) live in the state, so they go with it, and come back with the old state after a failure. A failed
   reload has run the `scriptReloading()` hooks already: the old script keeps running without the work they stopped.

The watcher polls `Resources::modified` for every `.lua` file in the mounted prefixes (`Resources::listRecursive`,
which walks each mount once through `Mount::listFiles`) and for every resource the current Lua state read or loaded,
plus the current theme's fonts. The scan runs on the background pool, on copies (a `Resources` copy shares the
mounts, which are safe from any thread, and a copy of the watched names), every 400 ms after the previous one came
back; it leaves its result in an inbox and posts to wake the loop, which compares it at its next iteration. Only the
first scan runs on the main thread, before the first load (so every name the first load reads is new to the next
scan, compared by its time as below, and an edit made while the script loads or before the window shows is seen on
the first poll). When no mount's files can change (`Mount::mayChange`:
false for embedded data and `.pak` archives, true for a directory and by default), nothing is polled at all. Each load records its reads in a set of its own (`registerResources`' `loaded`): on
success it replaces the watched names (the theme's fonts added back), so a file the new script no longer reads stops
triggering reloads; after a failure its names are added to the running script's, so fixing what failed reloads.
Two scans are compared by `resourcesChanged` (`imlui.app.file_snapshot`): a changed time, a removed `.lua` file or a
new one is a change, a name no longer watched isn't. A name first read since the previous scan (while reloading, or
by the running script) has no recorded time, so it counts as changed when its time is at or after that scan's start:
an edit made between the read and the next scan isn't missed, at the cost of one extra reload when the edit came
just before the read. Only directory mounts report times; files in immutable mounts
(embedded data, `.pak` archives) never change while the app runs. The same scan times the cached images, and
`ImageCache::refresh(times)` drops those whose file changed; they're decoded again at their next use, without a
reload.

## Resources

`Resources` (module `imlui.resources`) maps names to files. A name is `prefix:/path`: the prefix is a namespace
(`app` for the application, `imlui` for the library, others for libraries and plugins) and the path is
`/`-separated. Names are normalized (`app:/a/./b//c.lua` is `app:/a/b/c.lua`), and a `..` that would leave the
prefix's root, a backslash, a `:` in the path or a malformed prefix makes a name invalid. Prefixes are lowercase and
at least two characters long, so OS paths such as `C:/x` or `/etc/x` are never names (`imlui.resources.name`).

Each prefix has a stack of **mounts** (`Mount`), each at a mount point: the prefix root (`app:/`) or a folder in it
(`imlui:/fonts/`). A name is served by the newest mount that has it, so a later mount overrides single files of an
earlier one; when that mount has the name but can't read it (a file another program holds open), `read` finds
nothing rather than an earlier mount's copy. `read` returns a `ResourceData` (module `imlui.resources.data`): the bytes and a shared handle that
keeps them alive; `exists`, `list`, `listRecursive`, `modified` and `origin` complete the API. `readText` returns a
copy as a string.

**Lifetime of the bytes.** They stay valid while the `ResourceData` (or a copy of it) exists **and** the mount that
returned it does. Immutable mounts serve a stored file from memory they own for their whole lifetime (`owner()` is
null, zero-copy). A `DirectoryMount` reads a file, and an immutable mount decompresses a compressed one, into a buffer
that its cache and the handles share (`owner()`); when the file changes or the cache lets it go, the buffer is freed
with its last handle. So whoever keeps pointing into the bytes
keeps the handle: the font library holds one per atlas font, the icon font one for the icon atlas font; images copy
their pixels when they're decoded and Lua copies the text it loads or reads, so they drop theirs at once.
Hot-reloading a large file therefore holds at most the bytes in use plus the latest version, not every version ever
read.

| Mount | Notes |
|---|---|
| `DirectoryMount` | A folder on disk. Reads are cached per file while its time and size are unchanged. A buffer lives as long as a `ResourceData` holds it; the cache itself keeps alive only the latest buffers of the files read most recently, up to `DirectoryMount::retainedBytes` (8 MiB) in all (a larger file isn't kept, a removed file's is dropped), and otherwise finds a buffer only while a handle still holds it, so a file read once and dropped (an image, once decoded) doesn't stay in memory. Reports modification times. A changed file that can't be read at the moment (an editor holds it without sharing while it saves) is served from its previous buffer while that is still alive (otherwise it reads as missing until it can be read, logged once, and `Resources` doesn't fall back to a lower mount's copy, such as the embedded one), and while the file can't be opened `modified` reports that buffer's time (none without one), so it still counts as changed; once it opens again, before any read, `modified` reports the file's own time, so the next hot-reload poll sees a change and reloads (a poll that waited for a read would compare two equal times and never reload again). `ImageCache::refresh` sees the same change and decodes the image again. An optional `ResourceSelection` (a dev source folder's manifest group, below) limits it to the files the manifest selects: the others aren't read, found, timed or listed, and folders holding no selected file don't show (whether a folder holds one is kept per folder while its time is unchanged, so listing a folder or asking whether one exists times the folders under it instead of walking them and matching every file against the patterns). It never throws: a name that isn't valid UTF-8, a file too large to allocate or a folder that can't be listed reads as missing, and an entry whose name has no UTF-8 form (an unpaired surrogate on Windows) is left out while the rest of its folder is served. Names are case-sensitive, as in the embedded and `.pak` mounts, also on a file system that isn't (Windows, macOS): a name whose spelling on disk differs in case in any segment isn't found, and a warning names the spelling on disk, so a misspelled name fails in development, not once shipped (each folder's entry names are cached while its time is unchanged, and a name missing from a listing read within 2 s of that time lists the folder again, since an entry added in the same tick leaves the time unchanged; a folder that can't be timed or listed fails the check, so nothing in it is found). A link to a folder (a symbolic link, a Windows junction) is listed and walked like a folder, so hot reload, which watches what `listFiles` finds, sees a file reached through one before it is loaded; a link that leads back to a folder the walk came through (the folder holding it or one above it, each resolved on disk through the links on the way) isn't, so a link to the folder itself or a parent, or two links leading to each other, can't make the walk endless; a file under such a link is still read by name. With a `ResourceSelection`, a file only a pattern selects isn't served, listed or timed through a link to a folder below its pattern's scan root (`globScanRoots`, shared with the manifest scan: `ui` for `ui/**/*.lua`, the root for `**/*.lua`), which the build's scan doesn't enter, so the folder serves exactly what the build embeds; a file listed in `files` is served through links, as the build embeds it. Each folder's cached entry names record which entries are links to folders, so this costs no extra disk access per file. `listFiles` walks the folder once, pruning folders the selection can't reach; the selection's `files` and `unmatched` are kept sorted, so each file is checked against them by bisection. The folder listings are read and timed without the mount's lock, which is held only to look them up and store them, so the hot-reload scan on a worker doesn't hold up the main thread's reads. |
| `EmbeddedMount` | Files compiled into the executable by `imlui_add_resources` (see [Embedding and archives](#embedding-and-archives)). Immutable (`mayChange()` is false); `listFiles` is a range of its sorted table. |
| `PakMount` | A `.pak` archive, read into memory once when it's opened. No memory mapping: archives are small, and a plain read is portable. Immutable, like `EmbeddedMount`; the archive names its own mount point. |

`EmbeddedMount` and `PakMount` share `PackedMount`: a sorted table of files, each stored as is or as one zstd frame.
A stored file is served straight from the embedded data or the archive buffer (zero-copy). A compressed one is
decompressed when it is read, under that file's own lock (files decompress in parallel; readers of one file wait for
the one decompressing it), into a buffer the handles share. Like a `DirectoryMount`, the mount itself keeps only the
buffers of the files read most recently, up to `PackedMount::retainedBytes` (16 MiB) in all (a larger file is kept by
its handles alone); a buffer it let go lives while a handle holds it, and a read after the last one is gone
decompresses the file again (`decompressedCount` counts it). So a small archive that declares two files of 2 GiB
doesn't pin 4 GiB for as long as it is mounted. Corrupt compressed data reads as a missing file and is logged once
(the failure is remembered); a file too large to allocate reads as missing and is logged, without an exception (a
failed read is "not found").

`defaultConfig` builds the stack from the bottom (overridden) to the top (wins):

1. **Embedded:** the files of every `ResourcePackage` (module `imlui.resources.package`: a mount point, the files,
   a dev source folder and the paths in it to hide). A package built without embedding (`IMLUI_EMBED_RESOURCES=OFF`) has no files here. The library's own come first, always: `imlui:/` (`src/resources/`) and `imlui:/fonts/` (Roboto,
   Material Icons, the codepoints and the font licenses), the two groups of the library's manifest. Then the host's
   packages, the `app` argument, such as `imlui::embedded::my_app::packages()`.
2. **Archives:** every `*.pak` next to the executable (the extension in any case: `DATA.PAK` too), in file name
   order (`mountPaks`), each at the mount point stored in it. The mount point is read from the header first
   (`PakMount::readMountPoint`), so an archive at a prefix that is skipped (`app:/` when a script on the command line
   replaces it) isn't read whole. An archive that can't be read is logged and skipped: `PakMount::open` checks the
   magic before reading the file whole, refuses one over `pakMaxArchiveSize` (4 GiB), reports an allocation that
   fails, and never throws, so junk named `*.pak` can't stop the app from starting.
3. **Override folders** next to the executable, named after a prefix, where they exist: `<exe folder>/app/` at
   `app:/`, `<exe folder>/imlui/` at `imlui:/` (so `imlui/fonts/` overrides fonts), and the same for the prefix of
   any other package.
4. **Dev source folders:** each package's `sourceDir` at its mount point, where the folder exists. Only dev builds
   have them (`IMLUI_DEV_PATHS=ON` makes `imlui_add_resources` bake each manifest group's absolute `base` folder
   into the generated module);
   the environment variable `IMLUI_DEV_PATHS=0` skips them at runtime. A package without embedded files
   (`IMLUI_EMBED_RESOURCES=OFF`, the default in dev builds) has only this folder: it's mounted even with
   `IMLUI_DEV_PATHS=0`, and when it doesn't exist (the executable was moved to another machine) an error names it.
   The folder is mounted with the package's `selection` (module `imlui.resources.selection`: the group's `files`,
   `include` and `exclude`, and the manifest's own path, which no pattern matches), so it serves exactly the files
   the build embeds or packs: a file next to the sources that the manifest doesn't select isn't found in development
   either, instead of failing only once shipped. A new file that matches a pattern is served at once (hot reload),
   as the next build would embed it. So there is no `imlui:/resources.lua` or `app:/resources.lua` in dev builds
   either, unless the manifest lists itself in `files`, and then it's served from the folder like any other file.

The executable's folder (archives and override folders) is where the OS says the executable is
(`imlui.platform.process`: `GetModuleFileNameW` on Windows, `/proc/self/exe` on Linux) when `argv` is the process's
own command line, not `argv[0]`, which is a bare name when the program was found through `PATH` and relative to the
current folder otherwise. A list the host makes up (tests) is taken as given. On Windows the script argument is
taken from the UTF-16 command line (`CommandLineToArgvW`), since `argv` is in the ANSI code page.

The entry is `app:/main.lua` (`EngineConfig::entry`, which a host can change). A script on the command line replaces
the app: no package, archive or folder is mounted at `app:/`; the script's folder is mounted there instead (on top,
even when it doesn't exist, so the error names it) and the entry becomes `app:/<file name>`. A relative script path
is resolved against the current directory, then against the executable's folder (scripts shipped next to it).

So a dev build reads `src/resources/`, the fonts and the app from the source tree (hot reload, nothing embedded), and a release build runs
from its embedded data alone, while a `.pak` or loose files next to it still override single files. Hosts name no file
paths.

The fonts are added to the ImGui atlas without a copy
(`FontDataOwnedByAtlas = false`), pointing into the bytes `Resources::read` returned. The font library keeps their
`ResourceData` with each atlas font and drops it when the font leaves the atlas (`useFontSet` removes fonts replaced
by newer bytes and the ones neither the new set nor the one before it needs; `clearFontLibrary` when the atlas is
cleared or destroyed). Immutable mounts own those bytes, so the
`Resources` in `EngineConfig` must still outlive the atlas. The Engine keeps it for its whole lifetime, and the atlas
dies with the window in `run()`. Before a font goes to the atlas, `checkFont` (module `imlui.theme.font_check`)
checks its structure (once per font data: the library keeps the verdict, keyed by the bytes' address and size, while
they live, so a theme applied again or a fallback merged into every face isn't checked again, and a changed file is): ImGui parses fonts with stb_truetype, which trusts the data, reads offsets without bounds
checks and aborts through `IM_ASSERT_USER_ERROR`/`STBTT_assert` on data it doesn't expect. The check walks what
stb_truetype reads when a font is added, when glyphs are looked up and when they are rasterized (the table directory,
`head`, `hhea`, `hmtx`, `maxp`, the Unicode `cmap` subtable it picks, `loca`, or the CFF header, INDEXes, DICTs,
Private DICTs and FDSelect). Those tables are checked whole, but **glyphs only as far as ImGui can reach them**: ImGui
asks stb_truetype for a glyph by code point alone (`FontSrcContainsGlyph` and `FontBakedLoadGlyph` call
`stbtt_FindGlyphIndex`; the fallback and ellipsis characters are code points too), only for code points an `ImWchar`
holds (16 bits: `lastCodepoint`, 0xFFFF), and `FontBakedLoadGlyph` loads nothing for glyph 0, which stands for a
code point the font lacks. So the glyphs it can draw are those `stbtt_FindGlyphIndex` returns for code points 0 to
0xFFFF, except 0, and, through composite glyphs, their parts (glyph 0 included). `checkFont` asks its own copy of
stb_truetype for that set (`drawableGlyphs`), so the subtable and its search are stb_truetype's own, and checks those
glyphs' outlines, boxes and charstrings; the `font` fuzz target reads exactly that set the way ImGui does. Fonts
carry glyphs nothing maps to (alternates, ligature parts, placeholders), and a flaw there harms nothing, so it doesn't
cost the app the font. `loca` offsets must be ascending and inside `glyf` for every glyph. **TrueType outlines**
(`glyf`) of the glyphs ImGui can draw are decoded the way `stbtt_GetGlyphShape` decodes them when ImGui rasterizes
one (class `Outlines`): for a simple glyph, the end points, the instruction length, the flags with their repeat counts
and the 1- or 2-byte x and y coordinates all inside the glyph's bytes; for a composite glyph, every part's flags, offset
and scale inside the glyph, no part placed by matching points (an `STBTT_assert`), no part that contains the glyph
itself (stb_truetype recurses without a limit: a stack overflow), at most 16 levels of nesting, at most 2^18 vertices
and a bounded amount of copying per glyph (parts used many times over), and every transformed coordinate within 16 bits
(stb_truetype converts it from float to `short`, undefined out of range). A last contour of one point off the curve
makes stb_truetype read one vertex past its array; real fonts (Calibri, Consolas) have such placeholder glyphs with a
box of zeros, which ImGui never rasterizes, so it is rejected only in a glyph it rasterizes (its box isn't 0 wide or
high at 0) or in a part of one. It mirrors stb_truetype's parser rather than running it under a bounds-checking reader,
because stb_truetype reads glyph data through raw pointers (`ttUSHORT(p)`, `*points++`) that a reader can't intercept.
**What ImGui does with the result** is checked too: `hhea` must give the font a positive height (ascender > descender:
ImGui scales by its inverse, and a negative scale turns the rasterizer's edges upside down, which trips its
`STBTT_assert`s); a glyph's box (from its header, or for CFF from its charstring) must not be inverted or more than 8
font heights wide or high (ImGui sizes the glyph's bitmap by it and `IM_ASSERT`s on a size <= 0 or one its atlas can't
hold: text is at most `maxTextPixels`, 512 pixels, so a glyph is at most 4096, half the side of the 8192-pixel atlas;
see [Theming](theming.md#typography)); and a TrueType glyph whose box ends at or below the baseline must not have an outline that rises above the
baseline, curves included: its bitmap can then start at the baseline, and stb_truetype's rasterizer asserts on an edge
wholly above a bitmap's first row (it clamps such edges only elsewhere). That last check takes the glyph's vertices from
`stbtt_GetGlyphShape` itself, through the private copy below, once the outlines are known to be sound. CFF outlines are
programs: stb_truetype runs a glyph's charstring to get its box, which ImGui does for every glyph it loads, so once the
structure is sound `checkFont` runs those glyphs' charstrings through its own static copy of stb_truetype (the
`stb_truetype` wrapper module), whose `STBTT_assert` records the failure (in `errno`) instead of aborting, and rejects
the font if one trips it (its CFF buffer reads are bounds-checked, so that is safe). Of the 283 fonts in a Windows 11 `Fonts` folder, `checkFont` rejects
the four symbol fonts without a Unicode character map, one that isn't a font, and Linux Biolinum Regular: its glyph 349,
which U+019B (ƛ) maps to, ends in a contour of one point off the curve, and drawing it makes stb_truetype read past its
vertex array (ASan confirms it). A damaged font is reported like a missing one and the built-in face is used.

Lua sees resources in two ways (`imlui.lua.resources`):

- Module search. `require("imlui")` and `require("a.b")` look in `imlui:/` (`a/b.lua`, then `a/b/init.lua`) through a
  `package.searchers` entry. `src/resources/imlui.lua` puts its own searcher in front of it, for components next to the
  entry script (`ui.__dir`). Chunks are named `@app:/main.lua`, so errors and tracebacks read `app:/main.lua:12: ...`.
- Module files. A candidate counts when it reads as a file (a folder named `x.lua` doesn't stop the search before
  `x/init.lua`), and the read is the one the chunk is loaded from. The script-folder searcher does the same through
  `resource.loadModule(module, folder)`, then sets the chunk's `_ENV` to its `chunkEnv`.
- Script environments. Every UI script loaded as a resource (the entry script by `ui.__load`, components by the
  searcher) runs in its own environment (`chunkEnv`): a proxy over `ui.env` whose `ui`, and free names `Image`,
  `theme`, `themeState` and `resource`, are the script's own versions, bound to its full name when it is loaded. So
  relative names (`ui.resource.*`, `Image { source }`, theme fonts) resolve against the folder of the script whose
  code makes the call, wherever that code runs, also in tail calls (`return ui.resource.read("x")`), where Lua drops
  the caller's frame. Everything else reads and writes the shared `ui.env` and `ui` (globals, app-level ids, `ui.x = ...`), as
  before. Code that uses the plain `ui` table (`require("imlui")`, or code loaded from a string in `ui.env`) finds the
  calling script from the caller's chunk name on the stack instead, falls back to the main script, and raises a clear
  error for a relative `ui.resource` name in a tail call, the one case it can't resolve.
- Free-name lookup cost. Bindings look free names up every frame, so the lookup is short. The script's `ui` is a chain
  of tables (an empty proxy, its bound functions, `ui`): `ui.x` runs no function. The environment stays empty (each
  assignment reaches `ui.env`) and reads go to a per-script cache table, then to one `__index` function that does the
  whole lookup in order (a global a script assigned, `ui` and the bound functions, `ui`, the Lua globals, the app-level
  ids, an implicit constructor). The cache holds `ui` and the bound functions, which only a global of the same name
  can shadow: `ui.env`'s `__newindex` (a new global) removes that name from every cache. Everything else is looked up
  each time, so the precedence is the same as without the cache.
- `ui.resource.read`, `exists` and `url`, and `ui.theme { fonts = ... }`: relative names resolve as above (fonts in
  C++, `readFonts(state, idx, fonts, script)`, with the script passed as `native.setTheme`'s second argument).

### Images

`Image` elements draw from the `ImageCache` (module `imlui.image.image_cache`) that the Engine owns and hands to the
`Renderer` (`Frame::images()`). The `Image` constructor in `src/resources/imlui.lua` stores the creating script's name
as `__base`, and the element resolves `source` against it at every render. The cache keys images by the normalized
name (`app:/a/./b.png` is `app:/a/b.png`), decodes a name once with stb_image (PNG and JPEG) and keeps the pixels as an
`ImTextureData` registered with `ImGui::RegisterUserTexture`: ImGui 1.92's texture list, so the OpenGL backend creates
the GL texture before the first frame that draws it (status `WantCreate`) and no GL call is made outside the backend.
The texture takes stb_image's pixel buffer as its own (set up as `ImTextureData::Create` would, without its unchecked
`IM_ALLOC`, zero fill and copy). Once the backend has uploaded it (status `OK`), `collect()` frees that CPU copy
(`stbi_image_free`), so an image costs its pixels once, on the GPU: the backend reads `Pixels` only to create or update
a texture, and nothing updates these (imlui's backend destroys its textures only when it shuts down; one that dropped
them mid-run would have nothing to create them again from). A failure (missing file, not an image) is cached too and
reported once.

Decoding a large image takes hundreds of milliseconds, so `ImageCache::setAsync(true)` moves it to the background pool's
decode lane (`runInBackground(work, BackgroundLane::Decodes)`, `imlui.ui.background`: two workers of its own, the
newest request first, so a page of photos doesn't hold up a `runAsync` queued after it, long tasks don't starve the
images, and the images just scrolled into view decode before those scrolled past): `get()` returns an image that is
`loading()` (not ready, no error) at once, and a worker reads the file (from a copy of the `Resources`, which shares its
mounts) and decodes it. A decode whose image was dropped before it started (`refresh()`, `clear()`, the cache
destroyed: a flag shared with the image) skips the read and the decode. The result goes to an inbox shared with the
cache (so a decode that outlives the cache has somewhere to go), and the worker that finds the inbox empty posts
`requestFrame()` to the main thread (`imlui::post`, which wakes the loop); the results after it ride along until the
main thread takes them. The next `get()` or `collect()` takes the
results on the main thread, makes and registers the textures there, and the requested frame draws them. A decode the
pool drops unrun (a shutdown) hands in a cancelled result from its destructor, so nothing waits for ever; the image is
then an error that the next `refresh()` drops. `refresh()` and `clear()` drop loading images too (each decode carries a
ticket, so a late result for a dropped image is ignored). `waitForPending()` blocks until the decodes in flight are done
and takes them, for tests and tools without a frame loop. The default is synchronous (`get()` decodes before it
returns).

`refresh()` drops changed images: a texture the backend has uploaded is marked `WantDestroyNextFrame`, the backend
destroys it after the next frame and `collect()` (after each frame) deletes it, asking for frames while one waits; one
that was never uploaded is deleted at once. At shutdown the backend destroys the remaining textures with the window, and the cache deletes the data after
the ImGui context is gone. The decoded pixels are kept within a byte budget (`ImageCache::setBudget`, default
`defaultBudget` = 256 MiB, `0` for no limit; the root `ApplicationWindow`'s `imageCacheBudget` prop sets it): `get()`
stamps an image with the ImGui frame, and `collect()` evicts the images drawn least recently (through the same
release path) until the cache fits, never one drawn in the current or the previous frame, whose draw lists may still
refer to it. `decodeImage` rejects an image whose pixels would take more than `maxImageBytes` (256 MiB, 8192 x 8192)
from its header (`stbi_info_from_memory`) before decoding: a flat 16384 x 16384 PNG is about 1 MiB and would decode to
1 GiB, and its texture would allocate as much again, where a failed allocation aborts. A progressive JPEG (its frame
header, found by walking the marker segments before it, is SOF2) gets half that, `maxProgressiveJpegBytes`: stb_image
keeps all its DCT coefficients until the last scan (2 bytes per sample), which about doubles the peak. A failure costs
0 bytes; failures are kept up to `ImageCache::maxFailures` (256; counted as images fail and go, so a frame doesn't walk
the cache to count them), beyond which `collect()` drops those asked for least recently (again sparing the current and the previous frame), so a script making up names of missing files can't grow
the cache without bound. An evicted image is decoded again by its next `get()` (`decodeCount` counts it). `get()` looks
the name up as given first, and normalizes it only when that misses: an `Image` element asks with the canonical name
every frame. The decode isn't scaled down to the size the element draws at: the cache holds one texture per name,
shared by every element that shows it at whatever size, so a smaller decode would need the size in the key. So a
reference from `get()` is valid until the end of the frame, or until `refresh()` or `clear()`. `smooth = false` uses
the backend's `DrawCallback_SetSamplerNearest`/`Linear` draw callbacks.

### Resource manifests

What a resource package holds is described in Lua, like Qt's `.qrc` files: a **manifest**, by convention named
`resources.lua`, returns one group or a list of groups. Each group is a set of files mounted at one mount point:

```lua
return {
    prefix = "app",                        -- required: `app`, `imlui`, a library's own prefix
    mount = "ui",                          -- optional folder under the prefix: app:/ui/ (default: the root)
    base = ".",                            -- the folder paths are relative to, relative to the manifest (default ".")
    files = { "main.lua", "data/a.json" }, -- explicit files
    include = { "**/*.lua", "*.png" },     -- glob patterns, relative to base
    exclude = { "tests/**" },              -- patterns removed from what `include` matched
    compress = { ["big.bin"] = false },    -- per file: true always compresses, false never (overrides the size rule)
}
```

- `files`, `include` and `exclude` take a string or a list of strings. A group needs `files`, `include` or both; the
  result is their union, sorted. `exclude` filters only what `include` matched; explicit `files` are always kept.
- Patterns: `*` matches any characters but `/`, `?` one character but `/`, `**` any characters including `/`; as a
  whole segment, `**/` also matches no folder (`**/*.lua` matches `main.lua` and `ui/Card.lua`). Files added later
  that match a pattern are picked up on the next build. Only the folders a pattern can match under are scanned (its
  leading segments without a wildcard: `ui/icons/*.png` scans `ui/icons/`). The scan doesn't descend into links to
  folders below the folder it starts in (that folder itself, and those on the way to it, may be links) and skips
  entries it can't query (a link to nothing); a linked file is named where it lies and must lead to a file under
  `base`. A listed file may lie under a linked folder (its target, too, must be under `base`). A dev build's folder
  mount applies the same rule (`DirectoryMount` with the group's `ResourceSelection`), so it serves no file under such
  a link that only a pattern selects, and serves the listed ones.
- The manifest itself is never matched by a pattern, so a manifest next to the files isn't embedded; list it in
  `files` to embed it (a dev build's folder mount then serves it too).
- A listed file, and the folder an `include` pattern starts with (`UI/**` scans `ui/`), must be spelled as on disk,
  case included (`Main.lua` for `main.lua` is an error): resource names are case-sensitive, and on a file system that
  ignores case the wrong spelling would be embedded under a name the dev folder mount doesn't serve. Each segment
  must name an entry of its folder, exactly or in another ASCII case: Win32 also finds a file by a name with a
  trailing `.` or space (`main.lua.`), by its 8.3 short name (`MAINSC~1.LUA`) or in a case differing beyond ASCII,
  which would be embedded as `app:/main.lua.` where the dev folder mount finds nothing, so those are errors too.
- Every path stays under `base`: a `..` segment, an absolute path, a `\` or a `:` is an error, and so is a listed
  file that doesn't exist, an unknown field, a value of the wrong type, a string that isn't valid UTF-8, a missing or
  malformed `prefix`, a group that selects nothing, and a `compress` entry that isn't one of the group's files.
  Errors name the manifest and, in a list, the group (`resources.lua: group 2: 'prefix' is required`).
- The manifest runs in a sandbox: a fresh Lua state with the base library only (`pairs`, `ipairs`, `tostring`,
  `error`, `pcall`, ...), without `dofile`, `loadfile`, `load`, `collectgarbage`, `xpcall` and `setmetatable`, and
  no `io`, `os`, `require`, `string` or `debug`. Bytecode is refused. A Lua error is reported at the manifest's
  `file:line`. It may run at most 10 million Lua instructions and use at most 64 MiB (`manifestMaxInstructions`,
  `manifestMaxMemory`), so an endless loop or a runaway table fails the build with an error instead of hanging it.
  The instruction limit is sticky: once reached, every further instruction raises the error again, so a `pcall`
  that catches it gains nothing. (Lua runs an `xpcall` message handler for that error, and a `__gc` finalizer,
  without its instruction hook, which is why both functions are gone.)

The tools evaluate manifests at build time (`imlui.tools.resource_manifest`, with `imlui.resources.glob`), through the
`lua` wrapper module, which is its own library (`imlui_lua`) because `imlui_rc` can't link the `imlui` library it
embeds files into. The library's manifest is `src/resources/resources.lua`: the folder it sits in (`base = "."`, the
manifest itself, the icon's source art `icon/icon.jpg` and the executable icon `icon/icon.ico` excluded) at `imlui:/` and the fonts from `external/fonts/` (`base = "../../external/fonts"`) at
`imlui:/fonts/`; it lives in `src/resources/`, a folder of resources only, so no pattern can pick up a `.cpp` or
`.cppm`. There are two test manifests: `tests/data/smoke_app/resources.lua` (the smoke app, embedded into
`imlui_smoke_host`, into the tests twice: forced embedded and forced not embedded, and packed into `smoke_app.pak` for the dev/shipped parity test `smoke.modes`) and `tests/data/smoke_pak.lua` (the test archive). An app has its own the same way, in
`src/resources/` next to its scripts (see [Getting started](getting-started.md#using-imlui-in-your-app)).

### Embedding and archives

`imlui_add_resources(<target> <manifest> [NAME <name>] [EMBED ON|OFF])` (`cmake/ImluiResources.cmake`) embeds the
files of a manifest into a target, when the build embeds (see [Embedding or not](#embedding-or-not) below). `NAME` defaults to the manifest's folder name (lowercased, other characters as `_`). At build
time the `imlui_rc` tool (`tools/`) encodes each file and writes `<name>.bin` (the stored bytes of every group, back
to back) and the module `imlui.embedded.<name>` into the build tree. The module pulls the blob in with `#embed`, a
clang extension in C++ whose `-Wc23-extensions` warning is turned off only around that line of the generated file.
It holds one static table of `EmbeddedMount::Record`s `{path, offset, storedSize, size, compressed}` per group and
exports:

- `imlui::embedded::<name>::packages()`: a `std::vector<ResourcePackage>`, one per group in manifest order, each
  with its mount point, its `EmbeddedMount` (created on first use and shared) and, when the build has
  `IMLUI_DEV_PATHS=ON` (`imlui_rc --dev-paths`), the group's absolute `base` folder as the dev source folder ("" with
  `OFF`, so a release binary holds no source paths; the module's header comment names the manifest relative to the
  output folder, so the module is the same in every checkout) and its `selection`: the group's `files`, `include` and
  `exclude`, plus the manifest's path in that folder when it lies there (nullopt without a source folder). Hosts
  pass it to `defaultConfig`.
- `mount(Resources&)`: mounts every group's files at its mount point.

A mount's origin is `embedded '<name>'`, or `embedded '<name> (<mount point>)'` when the manifest has several groups.

Dependencies come from the tools, not from configure-time globbing: `imlui_rc` writes a dependency file (`<name>.d`,
`add_custom_command(DEPFILE)`, `imlui.tools.depfile`) listing the manifest, every embedded file and every folder it
scanned, so editing the manifest or a file re-embeds. Ninja on Windows reads folder times from the parent folder's
listing, which NTFS updates lazily, so a file added to a scanned folder can be missed by the folder's time alone. The
custom target `imlui_resources_<target>_<name>_list` therefore runs `imlui_rc --list` on every build: it evaluates the
manifest and rewrites the file list (`<name>.files`, an input of the embedding) only when the set of files changed.
That's cheap (no file is read), and the tool rewrites its other outputs only when they change too, so touching a file
without changing it rebuilds nothing. Each output is replaced whole (written to a temporary file next to it,
`<file>.tmp-<random>-<n>`, unique so two runs writing one output at once don't share it, and renamed over it), so an
interrupted run never leaves a truncated blob or module that looks up to date. On Windows a rename over a file another
process holds open (clang reading a module, an indexer, a scanner) fails until it lets go, so the rename is retried for
about 2 s. A changed blob rebuilds the module
even when the module's text is unchanged: clang lists a file pulled in with `#embed` in the module's own dependency
file, like a header.

#### Embedding or not

The CMake option `IMLUI_EMBED_RESOURCES` decides whether `imlui_add_resources` embeds; its default is the opposite of
`IMLUI_DEV_PATHS`: dev builds don't embed, release builds (`-DIMLUI_DEV_PATHS=OFF`) do. A dev build reads every file
from the source folders anyway (they're mounted on top), so embedding them would only make each edit of a Lua file,
an image or a font re-embed, recompile the generated module and relink. Without embedding, `imlui_rc --source-dirs`
generates the same module `imlui.embedded.<name>` with the same `packages()` and `mount()`, but no blob: each package
has its mount point, its group's `base` folder and selection, `files` is null, and `mount()` mounts the folders. The module
depends on the manifest only (no dependency file, no file list target), so editing, adding or removing a resource
file needs no build at all (`ninja: no work to do`), and hot reload picks it up. Changing the manifest regenerates
the module: the manifest is still evaluated at build time for its groups' mount points and folders.

`EMBED ON|OFF` overrides the option for one call (the library's `imlui_smoke_host` embeds always, so its smoke test
runs it alone in every configuration). Not embedding needs `IMLUI_DEV_PATHS=ON`, as the source folders are then the
only copy of the files: `IMLUI_EMBED_RESOURCES=OFF` with `IMLUI_DEV_PATHS=OFF` stops the configure with an error, and
so does `EMBED OFF` with `DEV_PATHS OFF` (which defaults to `IMLUI_DEV_PATHS`). `imlui_add_pak` always packs. The
generated files go to `imlui_resources/<target>/` in the current binary folder, so two targets may generate a module
of the same name (as the library's two variants below do).

**Compression** (`imlui.tools.resource_encoding`, shared by both tools): a file is stored as one zstd frame (level 19)
when it is at least 64 bytes, its extension isn't an already-compressed format (PNG, JPEG, zstd, zip, ...), and
compression saves at least 10 %. Otherwise it's stored as is. A manifest's `compress = { [path] = true|false }`
overrides that rule for single files (true compresses any non-empty file). `imlui.lua` shrinks to about a third,
the fonts to about half. Level 19 takes about a second per MiB, so the tools keep each file's encoded form between
runs (`imlui.tools.encoding_cache`): `imlui_rc` in `<name>.cache/` next to its outputs, `imlui_pack` (with `--depfile`,
as `imlui_add_pak` runs it) in `<depfile>.cache/`. An entry is keyed by what decides the encoding (the content's size
and hash, whether the extension is compressible, the `compress` override, the zstd level and version, and
`encodingRuleVersion`), checksummed, and used only when intact and, for a zstd frame, when it decompresses to exactly
the file, so a rerun encodes only the files that changed and writes the same bytes as a run without the cache; a stale
or damaged entry is encoded again. Each run removes the entries it didn't use. `imlui_rc` also keeps the blob's size,
hash and time in `<name>.bin.stamp`, so an unchanged blob is recognized without reading it back (a blob of another
size is changed without reading it either).

The library embeds its own files this way (`src/resources/resources.lua`, module `imlui.embedded.imlui` with two
packages), and so does every app (its `src/resources/resources.lua`, as `app:/`) and the test host `imlui_smoke_host`
(`imlui.embedded.smoke_app`).

The library's files live in their own targets, not in the modules' (`imlui_core`), so they come in two variants that
share one compiled `imlui_core` (`src/CMakeLists.txt`). `imlui_core` declares `defaultConfig()`, the only function
that uses them; `src/imlui/app/default_config.cpp`, an implementation unit of `imlui.app.config`, defines it next to
the generated module in each variant:

| Target | Embeds | Linked by |
|---|---|---|
| `imlui` (alias `imlui::imlui`) | as `IMLUI_EMBED_RESOURCES` says, with source folders as `IMLUI_DEV_PATHS` says; the module is public (the tests import it) | everything in the build tree: the tests, the tools that need the library, an app that adds imlui as a subproject |
| `imlui_files_install` (with `IMLUI_INSTALL=ON`) | always, without source folders; the module is private | nothing in the build: installed as `imlui::imlui_files`, which the installed `imlui::imlui` links |

So in a dev build, editing `src/resources/imlui.lua` re-embeds `imlui_files_install` only (embed, compile it, archive
it); `imlui`, the tests and the tools have nothing to rebuild. `imlui_core` never refers to the files (an app calls
`defaultConfig()` in the files' target, which calls `defaultConfigWith()` in `imlui_core`), so a single-pass linker
gets the libraries in a working order.

**`.pak` archives** (`imlui.resources.pak_format`) use the same encoding. The layout, with little-endian integers:

| Part | Contents |
|---|---|
| Header | `IMLUIPAK`, u32 version (1), u32 file count, u32 length + the mount point (`app:/`) |
| Index | per file: u32 length + path, u64 offset (from the start of the archive), u64 stored size, u64 size, u32 flags (bit 0: zstd) |
| Blobs | each file's stored bytes |

`parsePak` checks the magic and the version, that the mount point is a full folder name in canonical form (`app:/`,
`imlui:/fonts/`; not `app:/main.lua`, which would be mounted as a folder of that name), that every path is normalized and appears once and
none is both a file and a folder (`a` and `a/b`), that no path is longer than `pakMaxPathLength` (4 KiB) or has
more than `pakMaxPathSegments` (256) segments (the checks on paths get slower with their length: a hostile 1 MiB
`a/a/a/...` path took minutes before the file-and-folder check became one lookup per path), that every blob lies inside the archive, past the index, and shares no byte with
another (so a small archive can't declare many large files over the same compressed bytes), and caps the sizes: each file at
`pakMaxFileSize` (2 GiB) and all of them together at `pakMaxTotalSize` (4 GiB), decompressed. A truncated or corrupt
archive is rejected with a reason instead of being read out of bounds.

`imlui_pack [--depfile <file>] <out.pak> <manifest>` builds an archive from a manifest, and
`imlui_add_pak(<name> <manifest> [OUTPUT <file>])` does it from CMake (by default `bin/<name>.pak`, next to the
executables, `bin/<config>/<name>.pak` with a multi-config generator; tracked like `imlui_add_resources`: a
dependency file and the list target `<name>_list`). `writePak` refuses what the reader would reject or a field would
truncate (a file over the size cap, files over `pakMaxTotalSize` together, an archive over `pakMaxArchiveSize`, a
duplicate path, a path that is also another's folder, a path over the length or segment limit, a string longer than
its u32 length), and `imlui_pack` writes a temporary file and renames it over the output (`replaceFile`, as above), so
a failed run never leaves a partial archive.
`imlui_pack <out.pak> <mount point> <base folder> [file...]` still builds one by hand (a folder under the base that
can't be listed fails the run rather than packing an incomplete archive; an entry that can't be queried, such as a
link to nothing, is skipped; linked folders aren't walked, and a linked file keeps its own name, as in a manifest). An archive keeps its single
mount point (format version 1 is unchanged), so **the groups of a manifest packed into one archive must share their
prefix**: the archive is mounted at the deepest folder that holds every group's mount point, and each group's files
are stored under their folder below it (`tools::mergeGroups`). The library's manifest, with groups at `imlui:/` and
`imlui:/fonts/`, packs into one archive at `imlui:/` holding `imlui.lua` and `fonts/Roboto-Regular.ttf`, which mounts
to the same names. Groups with different prefixes, or two groups putting a file at the same name, are an error: use
one manifest per prefix. A version 2 with a mount point per entry wasn't worth it, since a prefix-wide archive
already covers every folder of that prefix.

## Skins

The elements don't call the Material widgets for their controls; they call the **active skin**:
`skin().button(...)` draws a `Button`, `skin().buttonSize(...)` is its intrinsic size. `Skin` (`imlui.skin`) has one
virtual draw function and one virtual size function per control (begin/end pairs for containers), with the `md::`
widgets' parameters. Its default bodies call those widgets, so the base class *is* the Material skin, and another
skin subclasses it and overrides only what it draws differently: a control it doesn't override falls back to
Material. The registry makes `"material"` from `MaterialSkin` (`imlui.skin.material.material_skin`), a final
subclass that adds nothing but its name: the peer of `FluentSkin`, so each built-in design has its own module and
class, while the Material draws stay in the base class, where every other skin falls back to them. Apps add skins
with `registerSkin(name, factory)` ([Skins](extending.md#skins)).

**What goes through the skin** is every call that decides a look (shape, colors, metrics, natural size):

| Group | Skin functions (all done) |
|---|---|
| Buttons | `button`/`buttonSize`, `iconButton`/`iconButtonSize` |
| Selection | `checkbox`/`checkboxSize`, `radio`/`radioSize`, `switchToggle`/`switchSize`, `chip`/`chipSize`, `segmented`/`segmentedSize` |
| Ranges | `slider`/`sliderSize`, `progress`/`progressSize`, `circularProgress`/`circularProgressSize` |
| Inputs | `textField`/`textFieldSize`, `spinBox`/`spinBoxSize`, `dropdown`/`dropdownSize`, `colorField`/`colorFieldSize` |
| Lists and menus | `listItem`/`listItemSize`, `expander`/`expanderSize`, `menuItem`, `beginMenu`/`endMenu` (menu-bar menus and submenus), `beginAnchoredMenu`/`endAnchoredMenu` (a `menu` prop's dropdown) |
| Navigation | `tabs`, `navigationItem`, `navigationBarItem`, `navigationRailItem` (each with its size), `navigationBarSize` (the NavigationBar's container), `beginModalDrawer`/`endModalDrawer` |
| Containers, messages | `beginCard`/`endCard`/`cardSize`, `beginDialog`/`endDialog`, `snackbar`, `tooltip` (the renderer's `tooltip` prop) |
| Others | `divider`/`dividerSize`, `tableHeaderCell`, `tableCell`, `chart`/`chartSize`, `brokenImage` (an `Image`'s placeholder for a missing or undecodable file) |
| Tokens | `tokens()`: the skin's metrics (`SkinTokens`) |
| Element chrome | `applicationBackground`, `windowChrome`, `scrollViewRounding`, `navigationBarColor`, `navigationRailColor`, `topAppBarChrome`, `tableChrome`, `separatorTextColor`, `linkColor` ([Element chrome](extending.md#element-chrome)) |

The engine's error overlay draws its buttons through the skin too. **What stays a direct `md::` call** decides no
look: the drawing helpers (`fillRoundRect`, `strokeRoundRect`, `fillCircle`, `strokeCircle`, `hLine`, `vLine`, `fillAreaBelow`,
`drawIcon`; the Canvas painter uses them), the `Text` and `Icon` items (`md::text`/`textSize`, `md::icon`/`iconSize`),
`itemWidth`, `scopedWindowName`, the constants (`hugeExtent`, `maxIconPixels`) and the widgets' own stacks: the surface stack
(`pushSurface`/`popSurface`/`surfaceColor`) carries the color an element chose, and `cardDepth`/`surfaceDepth` with
their restores undo what a render pass an error cut short left open. The vocabulary types (`md::ButtonVariant`,
`md::TextFieldOptions`, ...) are the skin functions' parameter types. Inside, the Material widgets keep calling each
other (`md::snackbar` draws its action with `md::button`); another skin overrides such a composite whole
(`snackbar`, `spinBox`, `dropdown`, `colorField`) rather than threading the skin through `md::`.

**Modules.** `imlui.skin.base` holds the class, `imlui.skin.registry` the active skin and the registry (it knows
`"material"` and `"fluent"`), `imlui.skin.material.material_skin` the Material skin, `imlui.skin.fluent.*` the
Fluent skin; `imlui.skin` exports them all. The registry
imports `FluentSkin` to register it, and `FluentSkin` derives from `Skin`, hence the split. The tokens
(`imlui.theme.skin_tokens`) and the Fluent colors (`imlui.theme.fluent_colors`) live in the theme layer: the theme
maps them onto `ImGuiStyle` under design `"fluent"` (`applyFluent` in `imlui.theme.theme`), and `imlui.theme` can't
import a skin. `Theme` keeps the token overrides (`Theme::tokens`) like the `style` ones.

**The active skin.** The theme holds only the design's name (`Theme::design`, `theme { design = ... }`):
`imlui.theme` can't import `imlui.skin`, since the widgets import the theme and the skin imports the widgets. So
`skin()` resolves the name itself: it keeps the `themeGeneration()` it resolved for, and on the first call after the
generation moved it looks `theme().design` up in the registry (an unknown name, possible from C++, logs a warning
and uses `"material"`) and makes the skin from its factory when the name or its registration changed; otherwise it is
a compare and a pointer read. The generation moves only in `applyPendingTheme()`, between frames, so a design
switches at a frame's start and never in the middle of one; and nothing that applies a theme (the engine, a test)
has to tell the skin. `theme_table` checks a Lua `design` against `hasSkin()` and reports an unknown one, keeping
`"material"`. Main thread only, like the theme.

**The Fluent skin.** `FluentSkin` (`imlui.skin.fluent.fluent_skin`, registered as `"fluent"`) draws from
`look()`, a `fluent::Look` of its `tokens()` (`fluentTokensFor(theme())`) and `colors()`
(`fluent::colorsFor(scheme, dark)`), both cached per `themeGeneration()`. Its overrides are one-line forwards to free
functions, one module per control family under `src/imlui/skin/fluent/` (`fluent::button(look, ...)`), which draw
with the shared primitives of `imlui.skin.fluent.common`. A control it doesn't override draws Material. Under design
`"fluent"` the theme draws text with Segoe UI Variable and Segoe UI Semibold and the icons with Segoe Fluent Icons,
from the OS's font folder where they are installed (see [System fonts](#system-fonts)).

**Keyboard navigation.** Every skin's clickable controls are `md::navButton`s (an `InvisibleButton` with
`ImGuiButtonFlags_EnableNav`, ImGui's nav cursor hidden for it; `fluent::invisibleButton` is the same): Tab and the
arrow keys reach them, Space or Enter activates them, and each draws its own focus indicator while `focusVisible()`
(keyboard focus with the nav cursor showing, not after a click): Material's `md::focusRing` (a 3dp `secondary` ring
2dp outside the control, M3's focus indicator), Fluent's `drawFocusRect`. Inputs that are ImGui items of their own
(`InputText`, menu `Selectable`s) keep ImGui's nav cursor in the theme's `NavCursor` color. A slider owns the keys
that step it while it has the nav focus (`md::sliderKeys`, shared by both skins' sliders: `SetKeyOwner` on
Left/Right, Home/End and PageUp/PageDown, so ImGui's nav, which asks for keys without an owner, doesn't move away on
them; Up/Down and Tab still move the focus on). A keyboard activation of a slider leaves its value alone: only a
press with the mouse held drags.

#### System fonts

Fonts that come with the OS can't be vendored, so they are read from where the OS keeps them:
`imlui.platform.system_fonts` (`src/wrap/`) asks Windows for the font folder (`SHGetKnownFolderPath(FOLDERID_Fonts)`;
none elsewhere), and `imlui.theme.system_fonts` serves its files under the resource names `system:/fonts/<file>`
through a `DirectoryMount` of its own. That mount isn't in the app's `Resources`: scripts don't list the system's
fonts, and hot reload doesn't watch them. The font library reads a `system:/` name from there (so a theme may name
one in `fonts`), and `systemFont(file)` tells whether the system has a file. `designFonts(theme)` (`imlui.theme`) is
the font set `applyPendingTheme()` uses: the theme's `fonts`, and under design `"fluent"` `system:/fonts/SegUIVar.ttf`
(Regular) and `system:/fonts/seguisb.ttf` (Medium) (`fluentRegularFont`, `fluentMediumFont` in
`imlui.theme.fluent_fonts`) for the faces the theme leaves unset, where they exist. The icons
(`useFluentIcons`, set by the theme with the design) load Segoe Fluent Icons (`SegoeIcons.ttf`, or Windows 10's Segoe
MDL2 Assets) on first use and draw a Material name with it when a table maps the name to a Segoe code point the font
has (`iconGlyph(name)`); every other name, and every name without the font, stays Material Icons. Off the system's
fonts (another OS, a missing file) Fluent draws with Roboto and Material Icons. The test harness turns system fonts
off (`setSystemFontsEnabled(false)`, `HeadlessFrame::Options::systemFonts`), so text measures the same on every
machine.

**Sizes after a switch.** A design change is a theme change, so what follows a theme change follows the design:
static properties are synced again (`themeGeneration()` in the property sync), intrinsic sizes are asked per frame
(`TypeRegistry`'s memo lasts a frame) and now come from the new skin, and sizes a layout took from the layout cache
are corrected by convergence (the recorded size differs from the assumed one: another frame). A `Row` that places
its children by their intrinsic sizes lays out at the new sizes on the first frame after the switch.

### Adding a Fluent control

How a Fluent control is added to `FluentSkin`, written so that several are added at once without conflicts. The
Button is the reference: read `src/imlui/skin/fluent/button.cppm` and its tests in `tests/fluent_skin_test.cpp` first.
Every `Skin` function has its Fluent override now (all three groups are done); a new control follows the same steps.

**The groups.** `FluentSkin`'s declaration (`src/imlui/skin/fluent/fluent_skin.cppm`) has three sections, each in
three places: its imports (`// ---- (A) ...: imports` to `// ---- end (A) imports`), its override declarations
(`// ======== (A) ... ========` to `// ======== end (A) ========` in the class) and its forwards (the same markers
after `module :private;`). A group adds its lines **just above its own `end` markers** and touches no other line of
the file, so groups merge cleanly:

| Group | Skin functions |
|---|---|
| (A) buttons, toggles and ranges | `button`/`buttonSize`, `iconButton`/`iconButtonSize`, `checkbox`/`checkboxSize`, `radio`/`radioSize`, `switchToggle`/`switchSize`, `chip`/`chipSize`, `segmented`/`segmentedSize`, `slider`/`sliderSize`, `progress`/`progressSize`, `circularProgress`/`circularProgressSize` (the modules `button`, `icon_button`, `toggles` (checkbox, radio, switch), `chip`, `segmented`, `slider`, `progress`) |
| (B) inputs | `textField`/`textFieldSize`, `spinBox`/`spinBoxSize`, `dropdown`/`dropdownSize`, `colorField`/`colorFieldSize` (the module `inputs`) |
| (C) lists, menus, navigation, containers, messages, chrome | `listItem`/`listItemSize`, `expander`/`expanderSize`, `menuItem`, `beginMenu`/`endMenu`, `beginAnchoredMenu`/`endAnchoredMenu`, `tabs`, `navigationItem`, `navigationBarItem`, `navigationRailItem` (each with its size), `beginModalDrawer`/`endModalDrawer`, `beginCard`/`endCard`/`cardSize`, `beginDialog`/`endDialog`, `snackbar`, `tooltip`, `divider`/`dividerSize`, `tableHeaderCell`, `tableCell`, `chart`/`chartSize`; the chrome hooks `navigationBarColor`, `navigationRailColor`, `topAppBarChrome`, `tableChrome`, `separatorTextColor`, `linkColor` (C1: the modules `list` (list item, expander), `menu`, `tabs`, `navigation`, `navigation_drawer`; C2: `card`, `dialog`, `snackbar`, `tooltip`, `divider`, `table`, `chart`, and `chrome` with the hooks and `applicationBackground`, `windowChrome`, `scrollViewRounding`) |

**Steps for one control family** (say the checkbox and radio, in group A):

1. **A module of free functions**, `src/imlui/skin/fluent/<family>.cppm` (module `imlui.skin.fluent.<family>`,
   namespace `imlui::fluent`; the CMake globs pick it up). It exports the draw and size functions with the `md::`
   widget's parameters after a leading `const Look& look` (`bool checkbox(const Look& look, const char* label,
   bool* v)`, `ImVec2 checkboxSize(const Look& look, const char* label)`), plus any option structs of its own. It
   imports `imlui.skin.fluent.common`, the `md::` module of its vocabulary types (`imlui.widgets.selection`), and
   `imlui.widgets.common` / `imlui.theme.dpi` for the helpers. It never imports `imlui.skin`, nor another family's
   module for shared code (that goes to `common`, see below); only a composite imports the families of the Fluent
   controls it draws (step 4).
2. **One layout function** in the private part, used by both the draw and the size function, so layouts measure
   exactly what is drawn (the Button's `buttonLayout`). Sizes come from the tokens through `controlHeight(look)`,
   `compactHeight`, `paddingX`, `gap`, `controlRadius`, `overlayRadius`, `strokeWidth`, `iconSize`; widths resolve
   with `md::itemWidth(requested, natural)` (0 natural, -1 fill, > 0 fixed). No hard-coded dp where a token exists;
   a Fluent constant without a token (a checkbox's 20dp box) is a named `constexpr` in the module.
3. **The draw function**: `fluent::invisibleButton(id, size)` (keyboard-navigable, no ImGui nav rectangle) or the
   ImGui item the control needs, then `const ItemState item = itemState();` and `stateOf(item)`; colors from
   `controlColors(look, Fill::..., state)` or directly from `look.colors` (the [Fluent colors](theming.md#fluent-colors)
   table says which brush is for what); the background with `drawControl`, an input's underline with
   `drawUnderline` (when `look.tokens.inputUnderline`), icon + label with `content`/`drawContent` in `bodyStyle`,
   and `if (item.focused) drawFocusRect(dl, a, b, radius, look);` last. Draw with the `md::` helpers
   (`fillRoundRect`, `strokeRoundRect`, `fillCircle`, `strokeCircle`, `strokeArc`, `hLine`, `vLine`, `drawText`,
   `textTop`, `drawIcon`, `measure`, `animate` for a moving part such as a switch knob), never ImDrawList's own
   shapes. Return what the `md::` widget returns (clicked, changed). Keep per-control state in ImGui (keyed by the
   item ID), not in statics.
4. **Composites** (`spinBox`, `dropdown`, `colorField`, `snackbar`, menus with their items, a dialog's buttons) are
   drawn whole by the Fluent function: call the other Fluent functions (`fluent::button(look, ...)`,
   `fluent::iconButton`, `fluent::textField`), importing their family modules (`imlui.skin.fluent.button`,
   `imlui.skin.fluent.icon_button`), not `md::` and not `skin()`. The family graph stays acyclic: a family a
   composite imports never imports it back. A popup anchored to a control (a menu, a combo box's list, a color
   field's picker) is a flyout from `common` (`beginFlyout`, or `placeFlyout` and `pushFlyoutStyle` for the steps).
5. **Declare and forward** in `fluent_skin.cppm`, inside the group's markers: the import above `// ---- end (X)
   imports`; the overrides above `// ======== end (X) ========` in the class (`bool checkbox(const char* label,
   bool* v) const override;` with `[[nodiscard]]` on the size function, exactly the base signature); the forwards
   above the second `end (X)` marker, one line each:
   `bool FluentSkin::checkbox(const char* label, bool* v) const { return fluent::checkbox(look(), label, v); }`.
   Override every draw function together with its size function (and begin with end).
6. **Shared primitives.** Something two families need goes to the module of `imlui.skin.fluent.common` (an umbrella)
   whose family it belongs to (`look`, `state`, `control_colors`, `draw`, `rows`, `flyout`): append it at the end of
   that module's exported part and of its implementation (merges stay simple when each group appends a separate block), with a
   `///` comment. Don't change an existing primitive's behavior; add a new one.
7. **Tests**: `tests/fluent_<family>_test.cpp` (globbed), modeled on `tests/fluent_skin_test.cpp` (a `HeadlessFrame`
   with built-ins, `theme { design = "fluent" }` applied between frames, `Spot`s around the element to measure the
   laid-out size). At least: the natural size follows the tokens (the default `controlHeight` or the family's
   constant, and a `tokens = { ... }` override changes it, `density` included); a fixed `width`/`height` and `-1`
   fill resolve; the interaction works (`click`, the value or signal changes; disabled doesn't react); the Material
   variants map as documented; no Lua errors (`luaui::errors()` empty). The full suite must still pass unchanged
   under Material.
8. **Docs**, same change: the control's row in "Fluent-drawn so far" in [The Fluent design](theming.md#the-fluent-design)
   (the variant mapping, sizes, states); a new Fluent color or primitive in the tables of
   [Fluent colors](theming.md#fluent-colors) and of this section.

**The primitives** (`imlui.skin.fluent.common`, namespace `imlui::fluent`, an umbrella of the modules named here).
`imlui.skin.fluent.look`: `Look` (`tokens`, `colors`);
`themeTokens()`, `themeColors()` (the cached defaults); the metrics `controlHeight`, `compactHeight`, `paddingX`,
`gap` (with density), `controlRadius`, `overlayRadius`, `strokeWidth` (whole pixels), `iconSize` (dp, for
`md::drawIcon`); `bodyStyle`, `captionStyle` (12dp: supporting and trailing text). `imlui.skin.fluent.state`: `State` (`Rest`, `Hover`, `Pressed`, `Disabled`), `ItemState` (`id`, `hovered`,
`pressed`, `disabled`, `focused`), `itemState()`, `stateOf()`, `focusVisible()`, `invisibleButton()` (`md::focusVisible`, `md::navButton`).
`imlui.skin.fluent.control_colors`: `Fill`
(`Accent`, `Standard`, `Subtle`), `ControlColors` (`fill`, `stroke`, `bottomStroke`, `text`), `controlColors(look,
fill, state)` (accent follows `buttonFill`), and for group A `darkColors(look)` (lighter text than background),
`solidControlFill(look)` (Fluent's opaque ControlSolidFillColorDefault: a slider's thumb), `accentToggleFill(look,
state)` and `accentToggleGlyph(look, state)` (a checked checkbox, radio or switch, a slider's value, whatever
`buttonFill`), `altFill(look, state)` and `strongStroke(look, state)` (an unchecked checkbox, radio or switch).
`imlui.skin.fluent.draw`: `drawControl(dl, a, b, radius, colors, stroke)`, `drawUnderline(dl, a,
b, radius, color, width)`, `drawFocusRect(dl, a, b, radius, look)`; `Content` and `content(look, text, icon, style,
iconDp)`, `drawContent(dl, content, x, cy, color, style)`. `imlui.skin.fluent.rows`, for row-like items (list rows,
menu rows, navigation items, tabs): `plateInsetX`, `plateInsetY` (the highlight's inset in its row, dp), `indicatorThickness`,
`indicatorLength`, `indicatorPressedLength` (the selection indicator, dp), `selectedColors(look, state)` (a selected
subtle item: the subtle fills one step on), `rowColors(look, state, selected)` (unselected to selected by an animated
0..1), `drawIndicator(dl, center, length, vertical, disabled, look)` (the accent pill).

`imlui.skin.fluent.flyout`, the floating surfaces: `drawFlyout(dl, a, b, radius, look)`, the background of one drawn in a window of its
own (the opaque `flyout` fill, a `flyoutStroke` border of the stroke width): the snackbar's InfoBar, a chart's
readout, a slider's value tip. For a popup anchored to a control (the menus, the combo box, the color field):
`beginFlyout(look, popupId, a, b, minWidth, gap, padding, maxHeight)` (then `ImGui::EndPopup()`), made of
`placeFlyout(look, popupId, a, b, minWidth, gap)` (md's anchored placement and stored size, the shadow with the
overlay radius; `md::trackAnchoredPopup` after BeginPopup), `pushFlyoutStyle(look, padding)`/`popFlyoutStyle()` (the
popup's fill, border, overlay radius and padding; also for a menu-bar `BeginMenu`), and `flyoutPaddingY` (2dp, a
list flyout's padding above and below its rows).

## Repository layout

imlui is a library repository; apps live in their own repositories and add it with `add_subdirectory` (a git
submodule), `FetchContent`, or `find_package` on an installed copy (see
[Getting started](getting-started.md#1-adding-imlui-to-your-project); [imlui-example](getting-started.md#the-example-app-imlui-example),
which uses a submodule, is the example).

| Path | What |
|---|---|
| `CMakeLists.txt` | Project setup: `project(imlui VERSION 0.1.0)`, the options `IMLUI_BUILD_TESTS` and `IMLUI_INSTALL` (both default `ON` only at the top level), the CMake helpers, the install folders (`GNUInstallDirs`), `external/`, `src/` (`add_subdirectory(src)`), the tools, the install rules (`IMLUI_INSTALL`), the tests and the `tidy` target (top level only). Paths are relative to the project (`PROJECT_SOURCE_DIR`, `CMAKE_CURRENT_*`), so it works as a subproject; it sets `CMAKE_RUNTIME_OUTPUT_DIRECTORY` (`bin/`) and `CMAKE_EXPORT_COMPILE_COMMANDS` only at the top level, and no global flags. |
| `cmake/` | `ImluiResources.cmake` (`imlui_add_resources`, which on Windows also adds to an executable a generated `app_icon.rc` with its file icon, `imlui_set_app_icon`, `imlui_add_pak`, and the options `IMLUI_DEV_PATHS` and `IMLUI_EMBED_RESOURCES`: default the opposite of `IMLUI_DEV_PATHS`, both `OFF` is a configure error; `IMLUI_DEV_PATHS=ON` in a `Release`/`MinSizeRel` build is a configure warning unless `IMLUI_DEV_PATHS_RELEASE_OK`), `ImluiWarnings.cmake` (`imlui_set_warnings`, `imlui_set_hardening`), `ImluiSanitizers.cmake` (`IMLUI_SANITIZERS`), `ImluiTidy.cmake`, `ImluiInstall.cmake` and `imluiConfig.cmake.in` (the install rules and the package, see [Install layout](#install-layout)). The functions are global once included, so a parent project calls them after `add_subdirectory`; the installed package's config includes `ImluiResources.cmake` and `ImluiWarnings.cmake` the same way. Each file has an include guard. The sanitizer flags are also usage requirements of `imlui_lua` (so of everything that links imlui), as importing a module needs the flags it was built with; an app includes `ImluiSanitizers.cmake` itself before `add_subdirectory` only to instrument its targets that don't link imlui. |
| `src/CMakeLists.txt` | The library targets: `imlui_lua` (`wrap/lua.cppm`), `imlui_glob` (`imlui/resources/glob.cppm`, shared with the resource tools), `imlui_core` (every other `.cppm` under `src/`, globbed, and the implementation unit `imlui/app/config.cpp`), `imlui` (alias `imlui::imlui`: the library's own files, `imlui_add_resources(imlui resources/resources.lua NAME imlui)`, and `imlui/app/default_config.cpp`, linking `imlui_core`), with `IMLUI_INSTALL=ON` the install's embedded copy `imlui_files_install` (see [Embedding or not](#embedding-or-not)), and their install rules (CMake records a module file set's install folder only from rules in the target's own directory). |
| `src/imlui/`, `src/wrap/` | The library's modules (see the module map below). |
| `src/resources/` | The library's resources: `resources.lua` (the manifest), the Lua side (`imlui.lua`) and the editor definitions of the DSL and the editor plugin (`definitions/imlui.lua`, `definitions/plugin.lua`, which `--lua-defs` copies out), embedded at `imlui:/`. No `.cppm` here, so the module globs never see it. |
| `tools/` | `imlui_rc` and `imlui_pack`, the build-time resource tools, with the aliases `imlui::imlui_rc` and `imlui::imlui_pack`. `imlui_add_resources` and `imlui_add_pak` run them by those names, which an installed package defines too (imported executables), so the helpers work the same in every mode. |
| `tests/` | `imlui_tests` (GoogleTest), `support/` (test-only modules), `smoke_host/` (the test app host `imlui_smoke_host`), `data/` (fixtures: `smoke_app/`, `smoke_pak.lua`, test images), `smoke_run.cmake`, `smoke_modes.cmake` (the dev/shipped parity test), `package/` (the package tests: a consumer app built with each way of adding imlui, see [Development](development.md#package-tests)). |
| `external/` | Vendored third-party code (see [Third-party code](#third-party-code)). |
| `docs/` | This documentation. |

## Install layout

With `IMLUI_INSTALL=ON` (the default when imlui is the top-level project), `cmake --install <build> --prefix <prefix>`
installs a CMake package that apps load with `find_package(imlui 0.1 CONFIG)` (`cmake/ImluiInstall.cmake`, and the
library's own rules in `src/CMakeLists.txt`):

| Path under `<prefix>` | What |
|---|---|
| `bin/` | `imlui_rc`, `imlui_pack`: imported as `imlui::imlui_rc`, `imlui::imlui_pack`, which the helpers run. |
| `lib/` | `imlui_core` (the modules, exported as `imlui::imlui`, which an app links), `imlui_files` (the library's own files, embedded, and `defaultConfig()`: `imlui::imlui_files`, linked by `imlui::imlui`), `imlui_lua` (`imlui::imlui_lua`), `imlui_glob` (`imlui::imlui_glob`), all static. The build tree's target `imlui` isn't installed. |
| `lib/imlui/` | The vendored static libraries the library needs: `imlui::ext_lua`, `ext_imgui`, `ext_sdl3` (with `ext_sdl3_headers`), `ext_spdlog` (compiled, `SPDLOG_COMPILED_LIB`, bundled fmt), `ext_stb_image`, `ext_zstd` (the decompressor). Link-only for the app, except through the modules' BMIs. |
| `lib/cmake/imlui/` | `imluiConfig.cmake` (finds Threads and OpenGL, includes the targets and the helpers), `imluiConfigVersion.cmake` (`SameMinorVersion`: 0.1 accepts 0.1.*, not 0.2), `imluiTargets*.cmake`, `cxx-modules/` (which module each interface unit provides, per configuration), `ImluiResources.cmake`, `ImluiWarnings.cmake`, `ImluiStd.cmake` (builds the module `std` in the app, below). |
| `include/imlui/modules/` | The module interface units, as laid out in `src/` (`imlui/...`, `wrap/...`). Not `imlui.embedded.imlui`: in an install it's private to `imlui_files`, whose archive holds the blob. |
| `include/imlui/ext/<name>/` | The vendored headers the wrappers include in their global module fragments: `lua/` (`lua.h`, `lualib.h`, `lauxlib.h`, `luaconf.h`), `imgui/` (the ImGui headers, the SDL3 and OpenGL3 backend headers, `imlui_imconfig.h`), `SDL/SDL3/` (with the `SDL_revision.h` the build generated), `spdlog/spdlog/` (with the bundled fmt), `stb/stb_image.h`, `zstd/` (`zstd.h`, `zstd_errors.h`). Each is its `imlui::ext_*` target's include folder; under `imlui/` so they never meet another copy of the same library. |
| `share/imlui/licenses/` | imlui's own license (`imlui.txt`, MIT), the vendored code's licenses and the fonts'. |

C++20 modules aren't installed as BMIs: a BMI belongs to one compiler version and one set of flags. The interface
units are installed, and the exported targets carry what compiling them needs (`IMPORTED_CXX_MODULES_*`: the
compile features, `$<$<CONFIG:Debug>:-ftrapv>`, and the link libraries whose usage requirements give the include
folders and definitions, e.g. `IMGUI_USER_CONFIG="imlui_imconfig.h"`, `SPDLOG_COMPILED_LIB`, the `STBI_*` options).
The app's CMake (3.28+, Ninja) adds a synthetic target per imported module target and configuration and compiles
the BMIs in the app's build. Hence:

- The vendored libraries are exported, not just linked: the wrappers' global module fragments include their headers,
  and the BMI compile needs their include folders and definitions.
- The warning flags of `imlui_set_warnings` are `$<BUILD_INTERFACE:...>`, so they aren't exported: a newer clang's new
  warning mustn't break the app's build of imlui's BMIs. `-ftrapv` (Debug) is, and is also an interface option of
  `imlui_lua` (so of `imlui`): clang refuses to import a BMI built with a different overflow setting, so everything
  that imports imlui must be compiled with the same one, in every mode. Sanitizer flags (`IMLUI_SANITIZERS`) are
  interface options of `imlui_lua` the same way, so an installed sanitizer build exports them too.
- The module `std` isn't installed either. Every imlui module does `import std;`, and the `std` BMI belongs to the
  compiler and the STL as much as imlui's do, so `imluiConfig.cmake` builds it in the app
  (`imlui_add_std_module(imlui_std ABI_FROM imlui::imlui_lua)`, `cmake/ImluiStd.cmake`): from the app's standard
  library's own module source (the MSVC STL's `modules/std.ixx`, or the `std` entry of `libc++.modules.json` /
  `libstdc++.modules.json`), compiled with `imlui_lua`'s interface options (`-ftrapv` in Debug, the sanitizers). The
  exported targets link it as `imlui::std`; in the build tree they link `imlui_std`, built the same way. CMake's own
  `import std` (`CMAKE_CXX_MODULE_STD`) isn't used: it's experimental and doesn't support clang on the MSVC STL.
  `IMLUI_STD_MODULE_SOURCE` overrides the module source.
- An app links `imlui::imlui`, which is `imlui_core`, the target holding the modules, not an INTERFACE target over the
  modules and the files: CMake builds BMIs only for the modules of the imported targets an app links directly (and
  those their modules import), so the modules must be in the linked target itself.
- The installed library's own files are always embedded and name no source folder, whatever the build
  (`imlui_files_install`, see [Embedding or not](#embedding-or-not)): the installed package needs neither imlui's
  checkout nor an option set at install time. Likewise its `defaultConfig()` leaves scripts `debug.traceback` alone
  (`EngineConfig::fullDebugLibrary` false), as shipped: nothing in the installed `imlui_core` depends on the
  `IMLUI_DEV_PATHS` of the build that was installed. `imlui::imlui` and `imlui::imlui_files` link each other (`imlui_files`
  as `$<LINK_ONLY:...>`); CMake repeats them on the link line.
- `IMLUI_DEV_PATHS` and `IMLUI_EMBED_RESOURCES` are defined by `ImluiResources.cmake`, so they exist in the app's build
  in every mode (with their defaults) and govern the app's own `imlui_add_resources` calls.

## Module map

All project code is C++20 modules in `src/`. Each module exports one class or one family of functions, and the
implementation goes after `module :private;`. See [Development](development.md#module-conventions).

### Third-party wrappers (`src/wrap/`)

| Module | Purpose |
|---|---|
| `lua` | Lua 5.4 API (Lua is compiled as C++: C++ linkage), with its macros turned into real functions (including full userdata, user values, `rawgetp`/`rawsetp`, `raise`, `reservehash`, and `openbase`, `newstate(allocator, ud)` and `sethook` for sandboxes, `mainthread`); `newstate()` gives each state a memory pool of its own (blocks up to 512 bytes from size-class free lists carved from 64 KiB chunks, larger ones from the C heap; released by `close()`; the plain allocator under AddressSanitizer, so ASan still sees Lua's memory), `trimMemory(state, TrimOptions)` (gives the empty chunks back to the OS when the free bytes are large; see [Lua memory](#lua-memory)), `memoryStats` (`MemoryStats`: reserved and free bytes, trims), `getallocf`; `lua::Raised`, the C++ exception a Lua error is; `lua::Type` enum, `lua::ok`, `registryIndex`, ... Its own library, `imlui_lua`, which `imlui` links publicly and the resource tools use to evaluate manifests |
| `lua.stack_guard` | `lua::StackGuard`: restores the stack top on a normal scope exit (not while a Lua error unwinds it) |
| `imgui` | Re-exports the ImGui API subset that imlui uses (types, flags, `ImGui::` functions, the user-texture calls `RegisterUserTexture`/`UnregisterUserTexture`); macros become `constexpr` functions |
| `stb_image` | stb_image (PNG and JPEG only, from memory) in namespace `stbi`; the implementation is compiled in `external/imlui_stb_image.c` |
| `stb_truetype` | A private, static copy of ImGui's stb_truetype (`imstb_truetype.h`) for `imlui.theme.font_check`, in namespace `stbtt`: `initFont`, `findGlyphIndex`, `getGlyphBox`, `getGlyphShape`, `freeShape`, and `AssertWatch`, which tells whether an `STBTT_assert` tripped (this copy records it in `errno` instead of aborting). ImGui's own copy is `STBTT_STATIC` inside `imgui_draw.cpp` and aborts on an assert, so this one is compiled separately |
| `imlui.log` | spdlog behind a `std::format` API: `imlui::log::info(...)` (`trace` to `critical`), `write(level, msg, source)`, `addFileSink(path)` (opened by its `std::filesystem::path`, so any file name on Windows; false when it can't be opened; safe while other threads log: the logger is replaced by a copy with the sink, and the replaced one is kept for writers still using it, so writing takes no lock), `setLevel`, `enabled(level)` (spdlog's `should_log`: the `info`/`debug`/... templates check it before formatting, and Lua's `log.*` through `native.logEnabled`) |
| `imlui.platform.window` | `platform::Window` + `Window::Config`: SDL3 window, GL 3.3 context, ImGui context and backends, refresh and content-scale callbacks, `waitEvents`, `postEmptyEvent`, `setScaledSize`, `refreshRate` (of the monitor the window is on; cached until it moves or the monitors change), `setTitleBarColors` (DWM on Windows: dark mode, caption and text colors), `setIcon` (RGBA pixels, `SDL_SetWindowIcon`), `setViewports` (ImGui's multi-viewports: `draw()` ends with `UpdatePlatformWindows()`, `present()` renders and swaps the secondary windows (their contexts at swap interval 0) before the app window; turned on before the first `NewFrame`, never at the second, which ImGui rejects; the app window's close, resize and scale events are told from a secondary window's by window id) |
| `imlui.platform.system_fonts` | `systemFontFolder()`: the OS's font folder (`SHGetKnownFolderPath(FOLDERID_Fonts)` on Windows; nullopt elsewhere). See [System fonts](#system-fonts) |
| `imlui.platform.memory` | `privateBytes()` (the process's private bytes: `GetProcessMemoryInfo` on Windows; nullopt elsewhere), for the Engine's log line after a Lua memory trim and `imlui_bench drop` |
| `imlui.platform.process` | `executablePath()` (from the OS: `GetModuleFileNameW`, `/proc/self/exe`), `processArguments(argc, argv)` (`ProcessArguments`: the arguments as paths, from the UTF-16 command line on Windows when `argv` is the process's own, and whether it is) |
| `imlui.platform.stack` | `stackRemaining()`: the bytes of the calling thread's stack left below the caller (`GetCurrentThreadStackLimits` on Windows, less what the thread can't grow into: the guard page, the bottom page and the overflow handler's `SetThreadStackGuarantee`, at least 64 KiB; `pthread_getattr_np` on Linux; nullopt elsewhere), which the renderer checks per level (`Renderer::stackReserve`) |
| `zstd` | The zstd decompressor: `zstd::contentSize(frame)`, `zstd::decompress(frame, out)`. The tools wrap the compressor themselves (`zstd.compress`, in `tools/lib/`). |

### Color (`src/imlui/color/`)

| Module | Purpose |
|---|---|
| `imlui.color` | `Color` (sRGB `r,g,b,a`), `mix`, `overlay`, `parseHex` (`#` required), `toHex` |
| `imlui.color.oklch` | `Oklch`, `toOklch`, `fromOklch` (gamut mapped), `toneToOkL` |
| `imlui.color.tonal_palette` | `TonalPalette { hue, chroma }` with `tone(t)` |

### Theme (`src/imlui/theme/`)

| Module | Purpose |
|---|---|
| `imlui.theme.dpi` | `contentScale`/`setContentScale`, `zoom`/`setZoom`, `zoomStep`, `dpiScale` (their product), `dp(v)` |
| `imlui.theme.scheme` | `Scheme` (all M3 color roles), `roles()`, `findRole`, `generateScheme(seed, dark)` |
| `imlui.theme.typography` | `TextStyle`, `Weight`, `textStyleInfo`, `textStyleFromName`, `loadFonts(resources)`, `font` (the scope's face override, else the theme's face for the weight), `fontSize`, `fontPixels` (at most `maxTextPixels`, 512), `linePixels` (`GetFontSize()` inside `pushFont`, without the push), `pushFont` |
| `imlui.theme.font_library` | The text fonts in the atlas, one per resource name + fallback list, reused while the bytes are unchanged: `FontSet` (a theme's `regular`, `medium`, `fallback`, `named`), `resetFontLibrary(resources)`, `clearFontLibrary`, `loadFontSet` (adds fonts, returns errors; safe in a frame), `useFontSet` (makes a set current and removes replaced fonts and those neither it nor the set before needs; between frames), `regularFace`, `mediumFace`, `namedFont`, `declaresFont`, `faceOverride`/`setFaceOverride`, `libraryFontCount`, `fontCheckCount` |
| `imlui.theme.font_check` | `checkFont(bytes)`: why font data can't go to ImGui (`notAFont`, or what is damaged), nullopt when it can; a structural check of what stb_truetype reads, then the glyphs ImGui can draw (`lastCodepoint`): TrueType outlines decoded like `stbtt_GetGlyphShape`, CFF charstrings run through stb_truetype |
| `imlui.theme.font_face_scope` | `FontFaceScope`: RAII override of the type scale's faces with a named font (the `font` prop) |
| `imlui.theme.icons` | `loadIcons(resources)`, `iconFont`, `iconText(name)`, `hasIcon(name)`; Fluent's Segoe Fluent Icons: `useFluentIcons(on)`, `fluentIconFont`, `fluentIconCode(name)` (the Material name -> Segoe code point table), `iconGlyph(name)` (+ `IconGlyph`: the font and text an icon draws with) |
| `imlui.theme.system_fonts` | The OS's fonts as `system:/fonts/<file>`: `systemFont(file)`, `readSystemFont(name)`, `isSystemFont(name)`, `setSystemFontsEnabled(on)` (off in tests). See [System fonts](#system-fonts) |
| `imlui.theme.theme` | `Theme` (+ `design`, `tokens`, `Shape`, `StyleOverride`, `fonts`), `minFontScale`/`maxFontScale`, `theme()`, `setTheme`, `applyPendingTheme` (also `useFontSet(designFonts(theme))` and `useFluentIcons`), `designFonts`, `reapplyTheme`, `themeGeneration` (moves when the theme changes), `fluentTokensFor`; the ImGui style mapping per preset and design (`applyMaterial`, `applyFluent`) |
| `imlui.theme.color_spec` | Color specs: `resolveColor` (a role, `#hex` (hex needs its `#`; a word is a role) or `role/alpha`, against the theme's or a given scheme), `colorSpecProblem` (why a spec isn't a color: an unknown role, bad hex, a bad alpha) |
| `imlui.theme.style_fields` | The raw ImGui names a theme overrides: `isStyleField`, `styleFieldNames`, `styleValueProblem`, `setStyleField`, `maxStyleValue`, `imguiColorIndex` (an `ImGuiCol` by name) |
| `imlui.theme.fluent_fonts` | `fluentRegularFont`, `fluentMediumFont`: the Segoe system font files design `"fluent"` draws text with |
| `imlui.theme.skin_tokens` | `SkinTokens` (a flat design's metrics), `ButtonFill`, `fluentTokens()`, `materialTokens()`, the token table (`TokenInfo`, `TokenKind`, `tokenInfos`, `findToken`), `TokenValue`, `TokenOverride`, `tokenProblem`, `applyTokenOverrides`, `buttonFillName`/`buttonFillFromName` |
| `imlui.theme.fluent_colors` | Namespace `imlui::fluent`: `Colors` (Fluent 2's brushes), `colorsFor(scheme, dark)`, `designName` (`"fluent"`) |
| `imlui.theme.font_scope` | `FontScope`: RAII push/pop of a text style's font |

### Lua bridge (`src/imlui/lua/`, namespace `imlui::luaui`)

| Module | Purpose |
|---|---|
| `imlui.lua.errors` | `reportError`, `errors`, `clearErrors`, `tracebackHandler`, `panicHandler`, `safeCall`, `safeRead` (a call that only reads), `changes`/`noteChange` (a count that moves when Lua may have changed tables: one sync a frame); `catchCxx` / `reportCxx` (C++ exceptions at Lua C functions: raised as Lua errors / reported), `protectedCall` (C++ code that uses the Lua API outside any Lua call, run protected), `raiseException`, `toDisplayString` (protected `tostring`, a read) |
| `imlui.lua.protected_render` | `renderProtected`: runs a render pass in protected mode, reporting an escaped Lua error and recovering ImGui's stacks |
| `imlui.lua.value` | `Value` variant (nil/bool/number/string), `pushValue`, `isBind`, `toFloat` (a Lua number narrowed safely) |
| `imlui.lua.node` | `Node`: typed, binding-aware prop reads, `set`/`setTop` (write-back), `emit` (signals) |
| `imlui.lua.element_scope` | `setScopeHooks` (the DSL's `scopeOf`, `inScope` and scope stack, at registry keys), `ElementScope` (a C++ call of an element's function runs in the element's id scope, pushed on the DSL's stack), `scopedArgs` (the same through `inScope`) |
| `imlui.lua.listeners` | `setListenerDispatch` (the DSL's `connect` dispatch, at a registry key), `callListeners` (what `ScriptObject::emit`/`notify` call after the slot), `changedSignal` (`"value"` -> `"onValueChanged"`) |
| `imlui.lua.theme_table` | `themeFromTable` (Lua table → `Theme`), `pushScheme` (`Scheme` → `{ role = "#hex" }`) |
| `imlui.lua.painter` | Canvas painter: `registerPainter`, `beginPaint`, `endPaint`; `setPainterFaultForTesting` (tests: throws inside the methods' C++-exception guard) |
| `imlui.lua.native` | `NativeHooks` (quit, reload, title, zoom, window size) and `registerNative`: the `imlui.native` Lua library |
| `imlui.lua.resources` | `registerResources(state, resources, loaded)`: the `imlui.resource` Lua library (`resolve`, `read`, `exists`, `load`, `find`) and the `package.searchers` entry for `imlui:/` |

### Widgets (`src/imlui/widgets/`, namespace `imlui::md`)

| Module | Purpose |
|---|---|
| `imlui.widgets.common` | Umbrella of the shared helpers below (the widgets and skins import it) |
| `imlui.widgets.theme_access` | `scheme()`, `shape()` (the current theme's), `col` (a `Color` as `ImU32`, without ImGui's style alpha), `itemDisabled`, `disabledContent`, `disabledContainer` |
| `imlui.widgets.labels` | `labelEnd`, `visibleLabel` (`"Text##id"` -> `"Text"`), `scopedWindowName` (and `scopedWindowId`, its allocation-free form without a title) |
| `imlui.widgets.animation` | `animate` (a per-id value easing to a target, requesting frames while it moves; `fractionEpsilon`, `pixelEpsilon`, `animateKeepFrames`), `stateLayer` |
| `imlui.widgets.focus` | Keyboard navigation: `navButton`, `focusVisible`, `focusRing` |
| `imlui.widgets.popup_over` | `popupOver`, `notePopupOver`: a popup open over the current window, kept across a frame (one Escape closes one popup) |
| `imlui.widgets.placement` | `itemWidth` (a requested width against the layout box), `windowWorkArea` |
| `imlui.widgets.draw` | `pi`, `hugeExtent`; text/icon/shadow drawing (`measure`, `drawText`, `drawTextV`, `textTop`, `drawIcon`, `drawShadow`), the shape helpers (arcs rotate one point by a fixed step: one sincos per arc), all culled to the clip rect (`rectVisible`) |
| `imlui.widgets.surface` | Surface stack (`pushSurface`, `popSurface`, `surfaceColor`) for cutouts on cards and dialogs |
| `imlui.widgets.text` | `text`, `textSize`, `icon`, `iconSize`, `tooltip`, `divider` |
| `imlui.widgets.button` | `button`, `buttonSize` (+ `ButtonVariant`), `iconButton`, `iconButtonSize` (+ `IconButtonVariant`) |
| `imlui.widgets.selection` | `checkbox`, `radio`, `switchToggle`, `chip` (+ `ChipVariant`), `segmented` |
| `imlui.widgets.slider` | `slider`, `sliderSize`; shared with the Fluent slider: `checkedSliderFormat` (an invalid format reported once), `snapToStep`, and the value logic `sliderRange` (+ `SliderRange`), `sliderDragTo`, `sliderFraction`, `sliderStops`, `sliderStopAt`, and `sliderKeys` (the keyboard of a focused slider) |
| `imlui.widgets.progress` | `progress` (linear), `circularProgress` |
| `imlui.widgets.field` | Shared text-field plumbing (`FieldFrame`, decoration, background, supporting text) |
| `imlui.widgets.text_field` | `textField` (+ `TextFieldOptions`, `TextFieldResult`: `changed`, `accepted` on Enter, `committed` when the input lost focus after an edit, `trailingClicked`) |
| `imlui.widgets.anchored_popup` | `placeAnchoredPopup` (below the anchor, kept in the main viewport, the shadow at last frame's size; a shadow radius for other skins) and `trackAnchoredPopup` (+ `AnchoredPopup`): the menus', dropdowns' and pickers' placement, the Fluent flyouts' too |
| `imlui.widgets.menu` | Menu styling, `menuItem`, `menuDivider`, `beginMenu`/`endMenu` (menu-bar menus, submenus), `beginAnchoredMenu`/`endAnchoredMenu` |
| `imlui.widgets.dropdown` | `dropdown` (+ `DropdownOptions`) |
| `imlui.widgets.spin_box` | `spinBox`; its value rules, shared with the Fluent number box: `spinStepSize` (a step that isn't finite and positive is its magnitude, else 1) and `spinBoxApply` (a typed non-finite value reverts, the step, the clamp, a change only when the value differs) |
| `imlui.widgets.color_field` | `colorField` (swatch and picker popup); shared with the Fluent color field: `colorPickerBody` (the popup's picker and hex box, + `HexField`, the skin's box) and `applyHexInput` (while typing only a whole `#RRGGBB`/`#RRGGBBAA`, the short forms when the edit ends) |
| `imlui.widgets.tabs` | `tabs`, `tabsSize` (+ `TabInfo`, `TabsVariant`: the TabBar's `variant`) |
| `imlui.widgets.navigation` | Navigation destinations: `navigationItem` (drawer), `navigationBarItem`, `navigationRailItem`; `navigationBarSize` (the bar's 80dp) |
| `imlui.widgets.navigation_drawer` | `beginModalDrawer`/`endModalDrawer`: scrim and sliding sheet in a window above the app; shared with the Fluent pane: `beginModalDrawerWindow` (+ `ModalDrawerFrame`: the slide, the window, the scrim click and Escape) and `beginModalDrawerSheet` |
| `imlui.widgets.list` | `listItem` (+ `ListItemOptions`), `expander` |
| `imlui.widgets.card` | `beginCard`/`endCard` (+ `CardVariant`) |
| `imlui.widgets.dialog` | `beginDialog`/`endDialog`; shared with the Fluent dialog: `beginModal` (open, center, size limits) and `closeModalOnRequest` (`*open` turned false, or Escape when no popup over it takes the key) |
| `imlui.widgets.snackbar` | `snackbar` |
| `imlui.widgets.chart` | `chart` (+ `ChartOptions`), `chartSize`, `chartAxis` (+ `ChartAxis`: the y axis); `drawChart` with a `ChartPalette` (a skin's colors, bar radius and readout) draws every skin's chart: the hovered point from the mouse's x, a reused point buffer, and a line with more points than pixel columns drawn through each column's lowest and highest point |
| `imlui.widgets.table` | `tableHeaderCell`, `tableCell` |
| `imlui.widgets.top_app_bar` | `TopAppBarVariant` (the TopAppBar element draws the bar; `Skin::topAppBarChrome` takes the variant) |
| `imlui.widgets` | Umbrella: `export import` of all widget modules |

### Skin (`src/imlui/skin/`)

| Module | Purpose |
|---|---|
| `imlui.skin.base` | `Skin`: one virtual draw and size function per control, `tokens()`, the element chrome hooks (`WindowChrome`, `TopAppBarChrome`, `TableChrome`); the base class is Material, calling the `md::` widgets. See [Skins](#skins) |
| `imlui.skin.registry` | `skin()` (the active skin: the one registered under `theme().design`, resolved again after a theme change, and from the next frame after a registration), `registerSkin(name, factory)` (`SkinFactory`), `hasSkin`, `skinNames`; `"material"` and `"fluent"` built in |
| `imlui.skin` | Umbrella: `export import` of `base`, `registry`, `material.material_skin` and `fluent.fluent_skin` |
| `imlui.skin.material.material_skin` | `MaterialSkin` (`"material"`, `material::designName`): a final `Skin` that only names itself; the Material draws are the base class's |
| `imlui.skin.fluent.fluent_skin` | `FluentSkin` (`"fluent"`): `tokens()`, `colors()`, `look()`, and the overrides, one-line forwards in groups (A), (B), (C) (see [Adding a Fluent control](#adding-a-fluent-control)) |
| `imlui.skin.fluent.common` | Umbrella of the Fluent primitives below (namespace `imlui::fluent`), what every family imports |
| `imlui.skin.fluent.look` | `Look` (tokens + colors), `themeTokens`, `themeColors` (cached per theme generation), the metrics in pixels, `bodyStyle`, `captionStyle` |
| `imlui.skin.fluent.state` | `State`, `ItemState`, `itemState`, `stateOf`, `focusVisible`, `invisibleButton` |
| `imlui.skin.fluent.control_colors` | `Fill`, `ControlColors`, `controlColors`; the toggles' and ranges' colors (`darkColors`, `solidControlFill`, `accentToggleFill`, `accentToggleGlyph`, `altFill`, `strongStroke`) |
| `imlui.skin.fluent.draw` | `drawControl`, `drawUnderline`, `drawFocusRect`, content layout (`Content`, `content`, `drawContent`) |
| `imlui.skin.fluent.rows` | The row selection: `plateInsetX/Y`, the indicator sizes, `selectedColors`, `rowColors`, `drawIndicator` |
| `imlui.skin.fluent.flyout` | The flyouts: `drawFlyout`, `flyoutPaddingY`, `pushFlyoutStyle`/`popFlyoutStyle`, `placeFlyout`, `beginFlyout` |
| `imlui.skin.fluent.button` | `fluent::button`, `buttonSize`, `variantFill` |
| `imlui.skin.fluent.icon_button` | `fluent::iconButton`, `iconButtonSize`, `iconButtonFill` |
| `imlui.skin.fluent.toggles` | `fluent::checkbox`, `radio`, `switchToggle` and their sizes (WinUI's CheckBox, RadioButton, ToggleSwitch) |
| `imlui.skin.fluent.chip` | `fluent::chip`, `chipSize`, `chipFill` (a ToggleButton) |
| `imlui.skin.fluent.segmented` | `fluent::segmented`, `segmentedSize` |
| `imlui.skin.fluent.slider` | `fluent::slider`, `sliderSize` (WinUI's Slider; md's format check and snapping) |
| `imlui.skin.fluent.progress` | `fluent::progress`, `circularProgress` and their sizes (ProgressBar, ProgressRing) |
| `imlui.skin.fluent.chrome` | Fluent's element chrome: `applicationBackground`, `windowChrome`, `scrollViewRounding`, `navigationBarColor`, `navigationRailColor`, `topAppBarChrome`, `tableChrome`, `separatorTextColor`, `linkColor`, `brokenImage` |
| `imlui.skin.fluent.inputs` | Fluent's inputs (group B): `fluent::textField`, `spinBox`, `dropdown`, `colorField` and their sizes; `headerHeight`, `descriptionHeight`, `flyoutRowHeight` and the Fluent constants without a token (`innerButtonWidth`, `innerButtonMargin`, `descriptionGap`, `flyoutGap`, `swatchInset`, `pickerPadding`, `pickerWidth`). The combo box and the color field open `common`'s flyout; privately, the combo box's rows (`flyoutRow`: WinUI's ComboBoxItem, with the selection indicator) |
| `imlui.skin.fluent.list` | `fluent::listItem`/`listItemSize` (WinUI's list row), `expander`/`expanderSize` (the Expander header) |
| `imlui.skin.fluent.menu` | `fluent::menuItem`, `beginMenu`/`endMenu`, `beginAnchoredMenu`/`endAnchoredMenu` (WinUI's MenuFlyout), `menuRowHeight` |
| `imlui.skin.fluent.tabs` | `fluent::tabs`, `tabsSize`: primary as a SelectorBar, secondary as a TabView |
| `imlui.skin.fluent.navigation` | `fluent::navigationItem`, `navigationRailItem`, `navigationBarItem` and their sizes (WinUI's NavigationViewItem) |
| `imlui.skin.fluent.navigation_drawer` | `fluent::beginModalDrawer`/`endModalDrawer` (NavigationView's overlay pane) |
| `imlui.skin.fluent.card` | `fluent::beginCard`, `endCard`, `cardSize`, `cardColors` (+ `CardColors`): md's card child window and card stack, Fluent's colors and stroke |
| `imlui.skin.fluent.dialog` | `fluent::beginDialog`, `endDialog` (WinUI's ContentDialog) |
| `imlui.skin.fluent.snackbar` | `fluent::snackbar`, `snackbarLayout` (+ `SnackbarLayout`), `snackbarActionLabel` (WinUI's InfoBar) |
| `imlui.skin.fluent.tooltip` | `fluent::tooltip` (WinUI's ToolTip) |
| `imlui.skin.fluent.divider` | `fluent::divider`, `dividerSize` |
| `imlui.skin.fluent.table` | `fluent::tableHeaderCell`, `tableCell` |
| `imlui.skin.fluent.chart` | `fluent::chart`, `chartSize` |

### UI (`src/imlui/ui/`)

| Module | Purpose |
|---|---|
| `imlui.ui.clock` | The app clock: `clockTime()` (monotonic seconds, current between frames), `setClockSource` (tests) |
| `imlui.ui.frame_request` | On-demand rendering: `requestFrame`, `requestFrameAfter`, `requestFramesFor`, `secondsUntilFrame`, `beginFrameRequests`, `setMinFrameInterval`, `unsyncedFrameRate` (the cap with vsync off: the refresh rate, else `fallbackFrameRate`, 240), wake handler |
| `imlui.ui.main_timers` | C++ main-thread timers: `addMainTimer(seconds, fn)` / `removeMainTimer(id)` on the app clock, no Lua state needed; the engine's loop runs the due ones (`runDueMainTimers`, after the posts, outside a frame) and sleeps at most until the next (`secondsUntilMainTimer`); `clearMainTimers` drops them at shutdown. What `delay()` uses |
| `imlui.ui.main_thread` | The main-thread queue: `post(fn)` (thread-safe, no `Engine&` needed; only a post into an empty queue calls the wake handler, outside the queue's lock), `runPosted` (exceptions reported), `clearPosted`, `postedCount`, `setPostWakeHandler` (the engine's `Window::postEmptyEvent`, an SDL user event, while it runs; waits for a thread still inside the old one). Its state is never destroyed, so a post from a thread outliving `main()` is safe |
| `imlui.ui.background` | The background pool: `runInBackground(work, lane)` (any thread; `work(std::stop_token)` on up to `backgroundThreadLimit()` workers, `hardware_concurrency() - 1` clamped to [2, 8], started lazily, first queued first run; `BackgroundLane::Decodes`, the image decodes' lane: up to `decodeThreadLimit` (2) workers of its own, newest first; a throw reported on the main thread), `shutdownBackground(wait)` (both lanes: tokens stopped, queues dropped, workers joined within `wait` or detached; a later task starts a new pool; `Engine::run()` calls it), `backgroundTaskCount` |
| `imlui.ui.props` | Prop helpers: `sizeProp`, `labelId`, `Align` and `alignFactor` |
| `imlui.ui.item_size` | `resolveSize(requested, avail, natural)`: the one size rule (fixed, fill, fill minus, natural) for every element and Material widget |
| `imlui.ui.layout_box` | Layout boxes (namespace `imlui::layout`): `Box` (right edge, optional bottom, optional wrap edge, `shrinkToFit`), `BoxScope` and `pushBox`/`popBox` (push a box, mirrored to ImGui's item width and text wrap position per `Mirror`), `availableWidth`, `availableHeight`, `boxRight`, `textWrapPos`, `shrinkToFit`, `claimWidth`, `regionBox`, `boxTo`, `insetBox`, `shrinkToFitBox` (auto-sized windows): the space a container gives its children (see the layout notes in [Children and inline containers](#children-and-inline-containers)) |
| `imlui.ui.culling` | Culling (namespace `imlui::cull`): `enabled`/`setEnabled` (`ui.setCulling`), `outOfView` (the clip rect, `margin`, widened during nav moves), `watch`/`held`/`noteNonVisual` and `pin`/`pinned` (children that must render: the active item, nav focus, open popups, non-visual elements), `nextTableRow`/`reserveTableRow` (`Grid` rows). See [Culling](#culling) |
| `imlui.ui.layout_cache` | The layout cache (namespace `imlui::layout`): `lastSize`, `settledSize`, `assumeWidth`/`assumeHeight`, `recordSize`, `maxSettleFrames`, `keepFrames`/`keepSeconds`/`maxEntries`/`capTarget`/`capRetryFrames`/`capRetryGrowth`, `cacheEntries`: the last measured sizes by ImGui ID (kept while hidden, bounded by age and an LRU cap), and another frame when a layout placed something by a stale size (convergence) |
| `imlui.ui.navigation_scope` | `NavigationScope`: the scoped navigation context (drawer, bar or rail style and destination width) that navigation containers open and `NavigationItem` reads |
| `imlui.ui.size_class` | Material 3 window size classes: `SizeClass`, `sizeClassForWidth`, `sizeClassName`, `sizeClassFromName` |
| `imlui.ui.renderer` | `Renderer`: `render` (the per-element wrapper, dispatching to `Renderer::Types`), `forEachChild` (`ChildRef`, `Memo`: the children memo the passes of a frame share), `renderChildren`, `renderStack`, `stackSize`, `renderUnseen`, culling (`cullsChildren`, `skipOutOfView`, `Culling`: the children by position from the last frame), `isVisual`, `fillsWidth`, `intrinsicSize`, `elementId`/`elementImGuiId`/`pushElementId` (element identity), `attachMenu`, window title, the `ImageCache` (`images`/`setImages`) |
| `imlui.ui.id_map` | `IdMap<V>`: an open-addressing hash map from 64-bit ids (table addresses, ImGui IDs) for the renderer's per-container memos |
| `imlui.ui.elements.<name>` | One built-in element class per module, named after it in snake case: `application_window` (`ApplicationWindow`), `window`, `dialog`, `snackbar`, `imgui_demo`, `column` (also `Item`), `row`, `grid`, `scroll_view`, `list_view` (extends `ScrollView`), `card`, `tab_bar`, `tab`, `section` (also `Expander`), `tree_node`, `inline_container` (`Repeater`, `If`, `Loader`, `Responsive`), `top_app_bar`, `navigation_item`, `navigation_bar`, `navigation_rail`, `modal_navigation_drawer`, `menu_bar`, `menu`, `menu_item`, `text` (also `Label`), `icon`, `image`, `link`, `divider`, `separator` (extends `Divider`), `spacer`, `button`, `icon_button`, `checkbox`, `switch_toggle` (`Switch`), `radio_button`, `radio_group`, `chip`, `segmented_button`, `list_item`, `slider`, `spin_box`, `text_field`, `text_area` (extends `TextField`), `combo_box`, `color_picker`, `progress_bar`, `circular_progress`, `busy_indicator`, `plot`, `table`, `canvas`, `timer`; and `stack_props` (`stackProps`, `rawCullProp`, `StackAlign`: the stacking containers' raw `spacing` and `cull` for the definitions, and their `align` property) |
| `imlui.ui.elements.builtin` | `registerBuiltinTypes(TypeRegistry&)`: registers every built-in class under its Lua name and aliases |
| `imlui.ui.elements` | Umbrella: `export import` of all element modules, including `builtin` |

### C++ type system (`src/imlui/types/`)

See [Registering C++ types](extending.md).

| Module | Purpose |
|---|---|
| `imlui.types.lua_convert` | `LuaConvert<T>`: C++ to Lua value conversion and back (bool, arithmetic, strings, `Color`, `optional`, `vector`, string-keyed `map`/`unordered_map`, `pair`/`tuple`, `variant`/`monostate`; enums through `EnumNames<E>`, structs through `LuaFields<T>` + `field()`; names for error messages built at compile time; user-extensible); tables nested past 200 levels (a cycle) fail `check()`; `takesLuaFunction<T>()`; `luaEquals<T>(s, idx, v)`, the in-place comparison the property sync asks first (the optional `equals` hook: strings, numbers, `optional`, `vector`, `variant`, `LuaFunction`; else `check`/`get` and `==`), so an unchanged table property isn't converted every frame; `luaTypeOf<T>(LuaTypes&)`, the LuaLS type of the values (the optional `luaType` hook, else from `name`) |
| `imlui.types.lua_function` | `LuaFunction`: a copyable, main-thread handle to a Lua function (a registry reference); `call(args...)` / `call<R>(args...)` convert through `LuaConvert` and report errors; expires when its state closes (a per-state liveness token: a registry userdata, recognized by its size and tag, whose finalizer clears it; the last state's token is cached, so a conversion reads no registry field), so a stale handle is a no-op; its `LuaConvert` (`takesFunction`: an element property of the type gets the function, not a binding's value) |
| `imlui.types.progress` | `Progress`: a thread-safe, copyable progress reporter (`report(double)`) that `runAsync(work)` hands to work taking it; `Promise::reporter()` makes one |
| `imlui.types.future` | `Future<T>` / `Promise<T>` / `makePromise<T>(owner)`: a result settled once on the main thread (done, failed, cancelled), with progress before it (`Promise::progress`, coalesced into one posted apply per loop iteration; `Future::progress`/`onProgress`). Promises are thread-safe (settling is posted; the last copy dropped unsettled cancels; an owner token that stops cancels). Pushed to Lua as a prelude future (`ui.__futureLink`), linked through a `LuaFunction`, so settling after the state closed is a no-op; Lua's `cancel()` reaches C++ through a C closure holding a weak reference and stops the promise's token. Read from Lua (a `Future<T>` argument): the future's `__core` userdata gives a pushed future back; another is adopted (`ui.__futureAdopt`: a receiver C closure holding the state settles it, converting with `LuaConvert<T>`; its finalizer cancels it when the state closes). Both userdata hold a tag before their reference and are recognized by size and tag, and their metatables are hidden (`__metatable = false`): a finalizer a script calls itself (through `debug`) ignores a foreign userdata and leaves a real one empty, so a second call, the canceller and the receiver find nothing |
| `imlui.types.future_combinators` | `delay(ms)` (a main timer holding the state like a promise), `withTimeout(f, ms)`, `race(...)`, `all(vector)`: main-thread futures built on `future_detail::Access` (a future's state); the result settles synchronously inside the deciding input's settlement, and cancels the pending inputs once it settles (an internal handler that doesn't mark it handled) |
| `imlui.types.task` | `Task`: the handle `runAsync(work, done[, fail])` returns: `cancel()` (stops the work's token; `done`/`fail` never run), `running()`, `cancelled()`; thread-safe, the end decided once by an atomic |
| `imlui.types.script_object` | `ScriptObject`: base of everything exposed to Lua; `objectId()` (unique, never reused); weak Lua link, `notify(property)`, `emit(signal, args...)`, `handle()` (`ScriptObject::Handle`: a thread-safe weak token whose `post(fn)` runs only while the object lives; `stopToken()` stops when it dies), `cancelHandles()`, `runAsync(work, done[, fail]) -> Task` (work on the background pool with a token stopped by the object's death, a pool shutdown or the task's cancel; `done`/`fail` on the main thread through the handle, unless cancelled), `runAsync(work) -> Future<R>` (also stopped by the future's cancel; the object's death cancels the future; work taking a `Progress` reports to it), `runAsyncThen(work, then) -> Future<R>` (the same, with `then(result)` on the main thread in between: the future gets what `then` returns, so big results stay in C++); signals call the slot, then the listeners (`noteConnection()` turns on the dispatch through `imlui.lua.listeners`); `scriptReloading()` (virtual: a singleton's reload hook, called by `TypeRegistry::install`) |
| `imlui.types.list_model` | `ListModel`: rows in C++ read lazily by Lua (`count`, `pushItem`, optional `key`), row-level notifications that keep per-row ids and bump `revision()`, its Lua value (a userdata per model and state: `__index`, `__len`, weak item cache by row id, `pushShared` for an owned model) and the `LuaConvert`s of models (see [List models](#children-and-inline-containers)) |
| `imlui.types.vector_model` | `VectorModel<T>`: a `ListModel` over `std::vector<T>` whose edits notify (`append`, `insert`, `erase`, `set`, `update`, `move`, `sort`, `replace` matched by key or index); optional keys; `setMaxRows(n)`, a cap that erases the oldest rows in the same edit; `appender()`, a thread-safe batch applied once per loop iteration like `Live<T>` (rows waiting for it are trimmed to the cap as they come, so a fast worker doesn't pile up rows that never show), and `appender(onApplied)`, one with its own batch whose applies call `onApplied(appended, erased)` in the same step |
| `imlui.types.live` | `Live<T>`: a property any thread `set()`s; one apply per loop iteration through the owner's handle (latest value, then `notify`); `writer()` for workers that may outlive the owner |
| `imlui.types.frame` | `Frame`: render-time context: children (`renderChildren`, `renderStack`, `forEachChild` with `Frame::Child` handles: `render`, `render(right)` (inside a layout box), `renderUnseen`, `isVisual`, `fillsWidth`, `node`, `type`, `id`, `pushId`, `intrinsicSize`, `expectedSize`/`expectedWidth`/`expectedHeight`, `lastWidth`/`lastHeight`, `as<T>()`), `stackSize`, element-valued props (`withElementProp`, `renderElementProp`), `attachMenu`, `size` (with the type's fill policy), `available`, `resolvedWidth`/`resolvedHeight`, `widthIn`, `labelId`, `alignFactor`, `dp`, `drawList`, `requestFrame`, theme, `images()`, `setWindowTitle`, `node()` |
| `imlui.types.element` | `Element`: `render(Frame&)`, `intrinsicSize(frame, maxWidth)`, `contentFillsWidth(frame)`, `componentComplete()`, `destroyed()`, `tick(now)` / `setTicking(on)`; the ticking list by id (`tickingElements()`, `findTicking(id)`) |
| `imlui.types.type_info` | `TypeInfo`: the type-erased member table (properties, methods, signals, raw properties, factory, visual flag, fills-width policy), indexed by name (one hash lookup for `findProperty`/`findMethod`/`hasSignal`; the default property's index precomputed; `Method::syncs`, cleared by `TypeBuilder::unsynced()`), with the members' Lua types for the editor definitions (`LuaTypes::Describe` per property, method parameter and result, typed signal argument) |
| `imlui.types.type_builder` | `TypeBuilder<T>`: `property`, `signal` (or `signal<Args...>(name, argNames)`, typed for the definitions), `method` (optional parameter names), `rawProperty` (a prop the element reads from its table, declared for the definitions only), `nonVisual`, `defaultProperty`, `fillsWidth`/`fillsWidthWhen` (an unset width fills; a `Row` shares space with it), `extends<Base>` (a subclass's declaration extends its base's) |
| `imlui.types.lua_types` | `LuaTypes`: the named types (structs, enums) a set of Lua definitions declares once (`claim`, `define`, sorted `definitions`), and the type-expression helpers (`fromName`, `grouped`, `optional`, `required`, `isIdentifier`, `quoted`); `LuaConvert<T>::luaType` and `luaTypeOf<T>` build on it |
| `imlui.types.lua_definitions` | `luaTypeDefinitions(registry)`: the LuaLS `types.lua` of the registered types and singletons (props/element classes, constructors, signal aliases, `connect` overloads); `writeLuaDefinitions(registry, dir, prelude, plugin)` writes it, the hand-written `imlui:/definitions/imlui.lua` (`luaPreludeDefinitions`) and the editor plugin `imlui:/definitions/plugin.lua` (`luaIdPlugin`: app-level element ids as typed globals), leaving unchanged files alone |
| `imlui.types.registry` | `TypeRegistry`: registered types (by name) and singletons (`typeNames`, `singletonTypes`); `install` into each Lua state (first calling the singletons' `scriptReloading()`; `imlui.types.listen`/`setDispatch` for `connect`); `detachState(mainThread)`, which only compares, so the engine calls it with a state it closed already; the property sync; the instance boxes (hidden metatables; anchored to their element table in an ephemeron table, so dropping `__native` frees nothing; a finalizer a script calls on a box in use does nothing); the `ScriptObject::PropertyPusher` that `notify()` reads a property through; the ticking; implements `Renderer::Types` (`kind`, `renderElement`, `fillsWidth`, `intrinsicSize`, `elementId`; the layout answers memoized per frame), so the renderer renders every element through it |

### Resources (`src/imlui/resources/`)

| Module | Purpose |
|---|---|
| `imlui.resources.name` | `ResourceName`, `parseName`, `normalizeName`, `normalizePath`, `hasPrefix`, `resolveName(base, name)`, `folderOf` |
| `imlui.resources.data` | `ResourceData`: the bytes `read` returns and the handle that keeps them alive (`bytes`, `data`, `size`, `text`, `owner`) |
| `imlui.resources.mount` | `Mount`: the interface of a file source (`read`, `exists`, `list`, `listFiles`, `modified`, `origin`, `mayChange`); `ResourceTime` |
| `imlui.resources.directory_mount` | `DirectoryMount`: a folder on disk, with a per-file read cache (the latest buffer of each file still held, the most recently read kept alive up to `retainedBytes`), and an optional `ResourceSelection` |
| `imlui.resources.glob` | `globMatch(pattern, path)` (dynamic programming, time proportional to pattern × path), `globRoot`, `globProblem`: manifest patterns. Its own library, `imlui_glob`, shared by the tools and the library |
| `imlui.resources.selection` | `ResourceSelection`: a manifest group's `files`, `include`, `exclude` and `unmatched` paths; `contains(path)`, `mayContainUnder(folder)` |
| `imlui.resources.packed_mount` | `PackedMount` + `PackedMount::Entry`: an immutable table of stored or zstd-compressed files, decompressed on first read and cached; `entries()`, `decompressedCount()` |
| `imlui.resources.embedded_mount` | `EmbeddedMount` + `EmbeddedMount::Record`: files compiled into the executable (the generated `imlui.embedded.<name>` modules build it) |
| `imlui.resources.pak_format` | The `.pak` layout: `writePak(mountPoint, files)`, `parsePak(bytes, error)`, `parsePakMountPoint(head, error)` (the header alone, `pakHeaderFixedSize`), `PakFile`, `PakIndex`, `PakIndexEntry`, `pakMaxFileSize`, `pakMaxTotalSize`, `pakMaxArchiveSize` |
| `imlui.resources.package` | `ResourcePackage`: an embedded group's mount point, files, dev source folder and its `ResourceSelection`; `imlui::embedded::<name>::packages()` returns one per manifest group |
| `imlui.resources.pak_mount` | `PakMount`: a `.pak` archive in memory; `open(file, error)`, `fromBytes(bytes, name, error)`, `mountPoint()`, `readMountPoint(file, error)` (the header alone, `parsePakMountPoint`) |
| `imlui.resources` | `Resources`: mount points with stacked mounts; `read`, `readText`, `exists`, `list`, `listRecursive` (a folder name with or without its trailing `/`, like `list`), `modified`, `origin`, `mayChange` (whether any mount's files can change), `prefixes`, `describe` |

### Images (`src/imlui/image/`)

| Module | Purpose |
|---|---|
| `imlui.image.decode` | `decodeImage(bytes)`: PNG/JPEG to RGBA8, at most `maxImageBytes` (256 MiB) of pixels (`maxProgressiveJpegBytes`, 128 MiB, for a progressive JPEG) (`DecodedImage`, move-only: `width`, `height`, `rgba` (a view of the decoder's buffer, `pixels`, not a copy), `error`) |
| `imlui.image.fill_mode` | `FillMode` (`Stretch`, `Fit`, `Crop`, `Tile`; its Lua names are in `imlui.ui.enum_names`), `imageSize(natural, scale, w, h)` (natural size x dp, aspect from one side), `placeImage` (the `ImageQuad`s: screen rects and texture coordinates per fill mode) |
| `imlui.image.image_cache` | `ImageCache`: one decode per normalized resource name, kept as an ImGui user texture over the decoder's buffer (`get`, `contains`, `names`, `refresh` for changed files, also with times read beforehand, `clear`, `collect`, which frees the CPU pixels once uploaded), within a byte budget (`budget`/`setBudget`, `bytes`, `defaultBudget`: the least recently drawn images are evicted after a frame) and at most `maxFailures` failures; optionally decoded on the background pool (`setAsync`, `Image::loading`, `pendingCount`, `waitForPending`) |

### App (`src/imlui/app/`)

| Module | Purpose |
|---|---|
| `imlui.app.config` | `EngineConfig` (resources, entry name, window config, hot reload, `exitAfterFrames`, `luaDefinitions`: `--lua-defs <dir>` / `IMLUI_LUA_DEFS`), `defaultConfig(argc, argv, std::vector<ResourcePackage>)` and `defaultConfig(argc, argv, {a::packages(), b::packages()})`, `mountPaks(resources, folder, skipPrefix)`. Declarations only: the definitions are in the implementation units `config.cpp` (in `imlui_core`) and `default_config.cpp` (in the target that holds the library's files), so the module has no private module fragment, which would forbid other units |
| `imlui.app.host_settings` | `HostSettings`: what a script sets on its host through `imlui.native` (`install(hooks)`: title, zoom, zoom shortcuts, window size; the zoom and size are taken between frames with `takePendingZoom`/`takePendingWindowSize`), and `reload(attempt)`: a load as a transaction that starts from the default theme and zoom shortcuts and, when it fails, puts the theme, culling, title, zoom shortcuts and pending zoom and size back |
| `imlui.app.file_snapshot` | `FileSnapshot` (watched resource names and their modification times) and `resourcesChanged(before, after, loaded, beforeTakenAt)`: the rule the hot reload compares two scans by (see [Hot reload](#hot-reload)) |
| `imlui.app.engine` | `Engine`: window, Lua state, frame loop, hot reload, error overlay; `registerType<T>`, `registerSingleton`, `types()`, `resources()`, `post` (thread-safe), `requestQuit`, `requestReload`, `window()`, `writeLuaDefinitions(dir)`, `run()` (writes the Lua definitions instead, without a window, when `EngineConfig::luaDefinitions` is set) |
| `imlui` | Umbrella for apps: `import imlui;` |

The host is the app's `main.cpp`, outside this repository. It has no `#include`, only `import imlui;` and
`import imlui.embedded.<name>;` (generated from the app's manifest), and calls
`Engine{defaultConfig(argc, argv, imlui::embedded::<name>::packages())}.run()`, after registering its C++ types.
The library's own host is `tests/smoke_host/main.cpp`, used only by the smoke tests.

### Generated and tool modules

| Module | Where | Purpose |
|---|---|---|
| `imlui.embedded.<name>` | build tree, one per `imlui_add_resources` call | `imlui::embedded::<name>::packages()` (one `ResourcePackage` per manifest group), `mount(Resources&)`. The library has `imlui.embedded.imlui` (two packages: `imlui:/`, `imlui:/fonts/`). |
| `zstd.compress` | `tools/lib/` | The zstd compressor (`zstd::compress`) |
| `imlui.tools.resource_encoding` | `tools/lib/` | `encodeResource(path, data, compress)`, `compressible(path)`: the compression rule and its override |
| `imlui.tools.encoding_cache` | `tools/lib/` | `EncodingCache`: `encodeResource` results kept between runs of the tools, keyed by the content's hash and what decides the encoding, checked before use |
| `imlui.tools.source_files` | `tools/lib/` | `SourceFile` (path, file, compression override), `collectFiles`, `contentHash`, `readFile`, `replaceFile` (through a unique temporary file and a rename, retried while another process holds the file), `utf8`/`utf8Name`/`pathFromUtf8`, `toolMain` (the tools' `wmain`/`main`: UTF-8 arguments from Windows' UTF-16 command line, an exception printed instead of `abort()`) |
| `imlui.tools.resource_manifest` | `tools/lib/` | `ResourceGroup` (with the selection as written: `listed`, `include`, `exclude`), `ResourceManifest`, `loadManifest`/`parseManifest` (sandboxed Lua), its two halves `evaluateManifest` (the Lua, into `ManifestGroupFields`) and `resolveManifest` (the file system), `manifestDependencies`, `manifestListing` |
| `imlui.tools.depfile` | `tools/lib/` | `depfileText`, `writeDepfile`: Make-style dependency files for Ninja |
| `imlui.tools.rc` | `tools/lib/` | `runRc(args)`: the `imlui_rc` tool (writes the blob, the generated module and the dependency file; `--list`) |
| `imlui.tools.pack` | `tools/` | `runPack(args)`, `packFiles(mountPoint, files, error)`, `mergeGroups(manifest, error)`: the `imlui_pack` tool |

The tools are built from `tools/` with the same toolchain. `imlui_rc` doesn't link the library, which is embedded
with it (only `imlui_lua`, the Lua wrapper, and `imlui_glob`, the patterns); `imlui_pack` links `imlui_core`, for the archive format (not the
library's files, so editing them never rebuilds it or re-packs the `.pak` archives).

## Third-party code

Vendored code in `external/` is built as ordinary static libraries, with module scanning turned off. Project code
never includes their headers directly. Only the wrapper modules above do, in their global module fragment. The
targets are named `imlui_ext_<name>` and reached through the aliases `ext::lua`, `ext::imgui`, `ext::sdl3`,
`ext::spdlog`, `ext::stb_image`, `ext::zstd`, `ext::zstd_compress` and `ext::gtest_main`, so they don't clash with an
app's own copies when imlui is a subproject. SDL3 is the exception: it keeps its upstream names (`SDL3-static`,
`SDL3_Headers`, the aliases `SDL3::SDL3`, `SDL3::SDL3-static`, `SDL3::Headers`). When the parent project already has
`SDL3::SDL3`, `spdlog::spdlog` or `GTest::gtest_main` as imlui is added, imlui uses those (`imlui_ext_<name>` is then an
INTERFACE target that links the app's and sees its headers as system headers), and `IMLUI_INSTALL=ON` stops the
configure for SDL3 and spdlog (an install can't carry the app's copy). See
`external/CMakeLists.txt` and [Getting started](getting-started.md#1-adding-imlui-to-your-project).

- **Dear ImGui 1.92.9b, docking branch** (`v1.92.9b-docking`, the core files and both backends unchanged from that
  tag; docking and multi-viewports are compiled in but not enabled) is built with the SDL3 (`imgui_impl_sdl3`) and OpenGL 3 backends, `IMGUI_DISABLE_OBSOLETE_FUNCTIONS`, and a
  user config (`external/imlui_imconfig.h`). The config routes `IM_ASSERT` to a handler that reports the failing
  expression and the ImGui window it happened in, then aborts. ImGui 1.92 rasterizes glyphs on demand, so every
  text size and icon size stays sharp.
- **Lua 5.4.8** is compiled as C++, as one translation unit (`external/lua_cxx/imlui_lua.cpp` includes Lua's
  `onelua.c`), without the `lua`/`luac` executables. The vendored sources are unchanged: the file only sets the
  error-handling hooks `ldo.c` leaves to the build (`LUAI_THROW`/`LUAI_TRY`), so Lua throws `imlui_lua_error`
  (`external/lua_cxx/imlui_lua_error.h`, `lua::Raised` in the wrapper) and maps a `std::bad_alloc` to a memory error.
  The API has C++ linkage: `src/wrap/lua.cppm` includes the headers without `extern "C"`. After `onelua.c`, the same
  file defines two additions that need Lua's internals (`external/lua_cxx/imlui_lua_state.h`, installed with the
  headers): `imlui_lua_newstate` (`luaL_newstate` with another allocator, keeping lauxlib's private panic and warning
  functions), `imlui_lua_reservehash` (`lua::reservehash`: room in a table's hash part for `n` more keys, in one
  resize), and the field reads of the render path: `imlui_lua_rawgetfield` (`lua::rawgetfield`: a raw read by a C
  string in one call, no key pushed), `imlui_lua_rawgetkey` (`lua::rawget` with a `lua::Key`: the key's string made
  once per state and kept in a per-state cache under the Key's slot, reached through the threads' `LUA_EXTRASPACE`,
  its strings kept alive in the registry, freed by `lua::close` after `lua_close`) and `imlui_lua_strid`
  (`lua::strid`: a string's object, length and Lua hash, which the property fingerprint mixes instead of hashing the
  bytes). The same file sets `STRCACHE_N` (509, the C-string cache `lua_getfield` and `rawgetfield` look keys up in)
  and routes Lua's `strcmp` to an inline comparison, and `luai_userstateopen` clears the extra space of a new state.
  The fields imlui reads for every element every frame (`visible`, `enabled`, `tooltip`, `width`, `fillWidth`,
  `__children`, `__native`, each property's name: `TypeInfo::Property::key`, ...) are `lua::Key`s
  (`luaui::keys`); `luaui::Node` takes a Key wherever it takes a name for the hot reads. `tooltip`'s text is read
  only while its element is hovered.
- **SDL 3.4.20** (`external/SDL`, zlib license, tag `release-3.4.20`) is built via `add_subdirectory` (its CMake does
  the per-platform work) as a static library only. The tree is trimmed to what that build needs (no `test/`,
  `examples/`, `docs/`, `build-scripts/`, `VisualC*/`, `Xcode/`, `android-project/`, `src/test/`). Only video (with
  OpenGL) and events are used: audio, GPU, the 2D renderer, camera, joystick and gamepad, haptic, HIDAPI, power,
  sensor, dialogs and Vulkan are off (their functions exist and fail). `SDL_REVISION` is set, as the archive has no
  `REVISION.txt`. imlui sets the hints `SDL_HINT_VIDEO_ALLOW_SCREENSAVER` and `SDL_HINT_NO_SIGNAL_HANDLERS` (a UI app
  leaves the screen saver and Ctrl+C alone), defines `SDL_MAIN_HANDLED` and calls `SDL_SetMainReady()`, so apps keep
  their plain `main`, and routes SDL's log to imlui's (tag `[sdl]`).
- **spdlog 1.15.3** is built from its sources as its own CMake would build the static library: `SPDLOG_COMPILED_LIB`
  with the bundled fmt.
- **GoogleTest 1.17.0** (`googletest/` only, for the tests: `IMLUI_BUILD_TESTS`) is built from `gtest-all.cc` and
  `gtest_main.cc`.
- **stb_image 2.34** (`external/stb/`, public domain or MIT) is compiled as C in `external/imlui_stb_image.c` with
  only the PNG and JPEG decoders, no stdio and a 16384-pixel size limit.
- **zstd 1.5.7** (BSD, `external/zstd/LICENSE`): only `lib/common`, `lib/compress` and `lib/decompress`, single
  threaded, without the hand-written assembly or the legacy formats. The library links only the decompressor
  (`ext::zstd`); the build-time tools also link the compressor (`ext::zstd_compress`).
- **Fonts**: Roboto Regular and Medium, plus Material Icons Round with its `.codepoints` file (Apache 2.0).
