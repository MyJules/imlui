# Architecture

## Layers

```mermaid
flowchart TD
    S["Lua script<br/>(returns the root element)"] --> P["DSL prelude<br/>src/resources/imlui.lua and its parts (imlui/_dsl/): constructors, state, bind, Repeater, theme, timers"]
    P --> T["Element tree<br/>plain Lua tables { __type = 'Button', ... }"]
    T --> R["Renderer<br/>imlui.ui.renderer"]
    R -->|"every element, by __type"| TY["C++ type system<br/>imlui.types.*: TypeRegistry, Element, Frame, TypeBuilder, LuaConvert"]
    TY --> EL["Built-in elements<br/>imlui.ui.elements.*: one Element class each"]
    C["App C++ types and singletons<br/>registerType / registerSingleton"] --> TY
    EL --> SK["Skin<br/>imlui.skin: the active look (theme design): Material, Fluent"]
    SK --> MS["Add-on skins<br/>MaterialSkin (imlui.skin.material.*, md::), FluentSkin (imlui.skin.fluent.*)"]
    MS --> W["Control toolkit<br/>imlui.widgets.*, imlui.draw.*, imlui.text.*"]
    MS --> CV["Control vocabulary<br/>imlui.controls: ButtonVariant, TextFieldOptions, ..."]
    W --> CV
    TY --> N["Lua bridge<br/>imlui.lua.node / value / errors / painter / native"]
    C --> W
    W --> TH["Theme<br/>imlui.theme.*, imlui.color.*"]
    W --> I["Dear ImGui 1.93<br/>(import imgui)"]
    I --> G["SDL3 + OpenGL 3.3 or SDL_GPU<br/>imlui.platform.sdl_window"]
    E["Engine<br/>imlui.app.engine"] -.owns.-> G
    E -.runs.-> S
    E -.drives.-> R
    E -.installs into every Lua state.-> TY
```

| Layer | Responsibility |
|---|---|
| **Lua script** | Builds the element tree and returns the root. It owns all state and all decisions, including theme, window title and size. |
| **DSL prelude** (`src/resources/imlui.lua` and its parts in `src/resources/imlui/_dsl/`, see [The DSL's files](#the-dsls-files)) | Turns tables into elements (`Button {...}` tags the table with `__type`). Provides observable state, bindings, dynamic children, theme helpers, timers, the snackbar and logging. Also sets up the script environment, the `require` searcher for components and `ui.resource`. |
| **Element tree** | Ordinary Lua tables. Props are fields, children are the array part, signals are `on*` functions. An element's identity is its C++ instance's id (see [Element identity](#element-identity)). Its ImGui ID scope is built from that id, so per-widget state (animations, focus) survives across frames and never passes to a new element. |
| **Renderer** | Walks the tree on every rendered frame (immediate mode). For each element it applies the common props (`visible`, `enabled`, `tooltip`, the ID scope, the layout group) and hands the element to the type registry by its `__type`. After a visual element's group it applies the visual props (`opacity`, `offsetX`/`offsetY`, `scale`/`scaleX`/`scaleY`) to what it drew: `draw::mark` before the group records the window draw list's vertex and command counts and its child windows, `draw::transform` after it scales the alpha of the vertices added since and moves them (about the center of the group's rect), with the child windows begun meanwhile and the foreground draw list's vertices. A moved element starts a draw command of its own, held by a zero-area triangle so ImGui can't drop or merge it, and its clip rects are moved and cut to the clip rect it began in (a `Box` layer's: the box's, `draw::setLayerBound`); while it renders, ImGui's clip rect is widened to what its transform brings into view (by its last size), so ImGui's culling and imlui's draw what will show. An error unwinding its render still applies the props to the vertices (`UnwindTransform`). The layout never sees them: the element keeps its slot and its size in the layout cache, and hit-testing stays on its laid out rect. Vertex alpha rather than ImGui's style `Alpha`, because the widgets draw with explicit colors that ignore it (`imlui.runtime.draw_transform` says more). The render's sync comes first (`Types::prepareRender`): the type registry keeps which of their fields (and `enter`, `exit`) the element table holds (`imlui::visualKeys`, raw lookups) with the table's stamp it takes for the sync anyway (`lua::tableStamp`, which any write to the table moves, `rawset` too), so unset they cost no lookup and no draw-list work, and the render skips its second sync check. A table with a metatable of its own (a prototype's `__index`, which the stamp doesn't watch) reads them all. After the group come the pointer props, for the elements whose table holds one of their fields (one more bit of the same key set, `pointerKeys`): `hovered` (`PointerProps::trackHover`, `imlui.ui.pointer_props`: the rect test), and `pressed`, `onPressedChanged` and a common `onClicked` (`PointerProps::trackPress`: a *press item* over the group's rect, `ImGui::ItemAdd` without layout space plus `ButtonBehavior`, submitted after everything inside, so an item inside that is hovered or active keeps the pointer: the innermost element wins; its hover test counts the child windows begun inside the element as its own window, a later `Box` layer not; the group stays the last item; Tab-navigable with a common `onClicked`, Space or Enter clicking it). On the frame the primary button goes down, every visual element checks whether its group holds the item just activated (`notePress`, the first one is the innermost), so `Button { pressed = ... }` is pressed by its own control and its ancestors aren't. `Types::declaresOnClicked` keeps the types' own `onClicked`. `focused` and `onFocusedChanged` (`focusKeys`, any element) are seen after that: the element is focused when ImGui met the focused item (`NavIdIsAlive` turning true) during its render, press item included, and not before it, while the keys go to that item: its focus ring shows (`NavCursorVisible`) or it is a text field being typed in (`keyboardFocus`, `Renderer::trackFocus`). A change of `hovered` or `focused` is only seen during the render; it is written, and its handler called, at the end of the frame (`TrackedStates::writeLater`, which keeps a registry reference to the table, and `deliver`, from `Renderer::finishFrame` after the tree and the overlays): those change without a press on the element (the pointer moved on, a click elsewhere took the focus), often on the frame a press goes to another element, and a handler run mid-frame that hid a row above that element moved it from under the pointer before it rendered (`visible` and the layout are read as each child renders), so the press was lost. `pressed`, `onClicked` and the widgets' write-backs still run mid-frame: they follow the input that goes to that element itself. An unregistered name reports "unknown element type" and takes no layout space. |
| **C++ type system** | `imlui.types.*`. `registerType<T>()` registers element classes (one instance per element table). `registerSingleton()` registers Lua globals. Properties, signals and methods are declared through `TypeBuilder<T>`. To render, the registry syncs the declared properties into the instance and calls `Element::render(Frame&)`. Ticking elements (`Element::setTicking`) also get `tick(now)` at the start of every frame, rendered or not. See [Registering C++ types](extending.md). |
| **Runtime** | `imlui.runtime.*`. What the type system and the elements run on: the app clock, frame requests, the main-thread queue and timers, the background pool, layout boxes and the layout cache, `IdMap`, and what elements made in ImGui (`windows::Owner`). It imports nothing above it (see the [Module map](#module-map)). |
| **Built-in elements** | One `Element` class per module in `imlui.ui.elements.*` (`Button`, `Column`, `TabBar`, ...), registered by `registerBuiltinTypes()` exactly like an app's types. They draw and measure through the active skin (`skin().button(...)`), write two-way props back (`notify`) and emit signals. See [Elements](elements.md). |
| **Skin** | `imlui.skin`. A `Skin` draws and measures each control. The theme's `design` picks it by name. The base class is abstract and draws nothing; every skin is an add-on a program links when its build chooses it: `MaterialSkin` (`imlui_skin_material`), `FluentSkin` (`imlui_skin_fluent`) and an app's own, often derived from one of them. See [Skins](#skins). |
| **Control toolkit** | `imlui.widgets`, `imlui.draw`, `imlui.text`: what every skin's controls share, with no look of their own: the behaviour of a field, a slider's keys, a modal's window, a card's window, the drawing primitives and the text. The Material controls built on them (`md::`) are the Material skin's, in `imlui.skin.material.*`. |
| **Resources** | `imlui.resources`. Every file the engine and scripts load (Lua, fonts, data) is a resource named `prefix:/path`, served by stacked mounts. See [Resources](#resources). |
| **ImGui / platform** | Dear ImGui with the SDL3 platform backend and a renderer backend, behind the `imgui` and `imlui.platform.window` modules, in the `gui` feature ([Backends](#backends)). SDL3 handles window, input and events. Rendering is OpenGL 3.3 core or SDL_GPU (Direct3D 12, Vulkan, Metal), as the root's `renderer` prop asks (see [Renderers](#renderers)). |

### The DSL's files

`require "imlui"` runs `src/resources/imlui.lua` (`imlui:/imlui.lua`): the header that shows the DSL at a glance,
`native`, `lastIndex`, the shipped build's restrictions (the debug library and binary chunks), `types` and the `ui`
table. It then runs the rest of the DSL, its parts in `src/resources/imlui/_dsl/`, in this order, and returns `ui`:

| Part | Holds | Uses (from the parts before it) |
|---|---|---|
| `elements` | Element ids and their scopes (the scope stack `scopes`/`scopeStack`, `inScope`, `scopeOf`, the pinned ids), the records that hold callbacks (`newRecord`, `ownedFns`), `ui.reportError` and `callReporting`, parent links (`parents`, `setParent`, `finishElement`), bulk builds (`beginBulk`), `ui.element`, the built-in constructors, `RadioButton` groups, `ui.component` | `imlui.lua` only |
| `state` | `ui.state`, `watch`, `raw`, `bind`; the states carried over a hot reload (the snapshot, `newState`, `endLoad`); `ui.connect` and the dispatch of signals (`types.setDispatch`); `setTimeout`, `setInterval`, `clearTimer`, `onFrame`, `requestFrame`, `rectOf` | `elements` |
| `presence` | What containers drop (`dropped`, `droppedTicking`) and the enter and exit of their children (`presenceList`, `inheritPresence`, the exiting children held for a frame) | `elements` |
| `containers` | `resolve` (`ui.__resolve`), delegates and keyed children, `Repeater`, `ListView` (`listCount`, `listRange`), `If`, `Loader`, `Responsive`, `pickSizeClass` | `elements`, `state`, `presence` |
| `async` | Futures, `async`/`await`, `all`, `race`, `timeout`, `sleep`, the futures C++ pushes and reads (`__futureLink`, `__futureAdopt`), the `coroutine` functions that give each coroutine a scope stack | `elements`, `state` (timers), `presence` |
| `frame` | `ui.__tick`, `ui.reload`, the snackbar, `ui.log`, `ui.print`, the `native` functions `ui` passes on, the platform (`ui.platform`, `isPlatform`, `byPlatform`) | `elements`, `state`, `presence`, `async` |
| `scripts` | `ui.theme`, `themeState`, `scheme`; `ui.env` and the script environments (`chunkEnv`); `ui.resource` and `Image`; `ui.storage` and `ui.app`; `savedState` (and its saves at `ui.__quit`, `ui.__lifecycle("background")` and the registry's `"imlui.saveStates"`); the component searcher and `ui.__load`; `ui.__memory` | `elements`, `state`, `presence`, `async` |

- **How the parts share.** A part is a chunk run with `(ui, dsl)`. `dsl` holds `native`, the whole debug library,
  `types`, `lastIndex` and what each part adds for the parts after it (`dsl.inScope = inScope`). A part copies what
  it uses from `dsl` into locals when it runs, so its functions reach them as upvalues, as they did when the DSL was
  one file, and nothing reads `dsl` afterwards. There are no cycles: a part uses only the parts before it.
- **State a part rebinds** can't be shared by value, so the other parts reach it through the part that owns it. The
  scope stack in use (`scopes` in `elements`, swapped while an async function or a script's coroutine runs) is also
  `scopeStack[1]`, which C++ reads too: `async` swaps it with `useScopes` and reads `scopeStack[1]`. The ids pinned
  until the next tick are let go by `unpinIds()`, the unhandled rejections reported by `reportUnhandled()` (both
  from `ui.__tick`), and the memory stats read both lists through `pinnedIds()` and `unhandledList()`. The bulk build's
  flags stay in `elements`: a container counts a delegate with `noteDelegate()`. What `presence` rebinds (`droppedAll`,
  the exiting children of this frame and the last) is used there only.
- **The whole debug library.** In a shipped build the global `debug` is the scripts' (`traceback` only) by the time
  the parts run, so a part that needs more takes `dsl.debug` (`local debug = dsl.debug`), never the global.
- **Internal, not modules.** The parts are named `imlui._dsl.<part>` and found as `require` finds a module (the
  resource searcher: `imlui:/imlui/_dsl/elements.lua`, also the stock file searcher of the tests that load the DSL
  from the source tree), but `imlui.lua` runs each chunk itself instead of requiring it: `package.loaded` holds none
  of them, so a script can't get at the DSL's internals through `require`, and a part a script requires raises
  ("a part of the DSL, not a module"). The `_` segment keeps the names apart from the libraries C++ preloads
  (`imlui.native`, `imlui.types`, `imlui.storage`, `imlui.resource`: one plain word after `imlui.`), which
  `package.preload` would serve first, and tells app code they aren't API.
- **Per state.** A hot reload makes a new Lua state, which runs `imlui.lua` and its parts anew: nothing is cached
  between states. Loading a part marks it for hot reload like any resource the state reads, so editing one reloads.

## Frame loop

`Engine::run()` does the following:

1. Starts SDL and the ImGui context, sets the content scale (the primary monitor's), loads the default design's faces
   (Roboto under Material, Selawik under Fluent) and the linked icon packs' fonts (`loadIcons`: Material Icons, Fluent
   UI System Icons) from `imlui:/fonts/`, applies the default theme, and loads the entry script.
2. Opens the native window **hidden**, with the renderer the root's `renderer` prop asks for (see
   [Renderers](#renderers)), applies the root element's `title`, `icon` and `width`/`height` (in dp) to it, centers
   it and shows it.
3. Each loop iteration:
   - Every 400 ms, checks the watched resources for changes on the background pool. A change, or a `reload()` call,
     triggers `reloadNow()` (see [Hot reload](#hot-reload)).
   - Sleeps in `window.waitEvents(timeout)` until the next **requested frame**, C++ main timer or file check.
     With nothing pending it may sleep indefinitely. Input or window events start a **settle period** of 0.3 s,
     during which every iteration renders, so what they start settles (a popup measured hidden, then shown; a key's
     release, which ImGui takes a frame later). Pointer motion with no button held is hover, and asks for only four
     frames in a row and one 0.06 s after it: what hover changes further (state layers, transitions, `hovered`
     writes, tooltips) asks for its own frames, so a mouse moving over a still UI doesn't render 0.3 s of frames.
     (`requestInputFrames` in `imlui.runtime.frame_request`; the window says which it was, `Window::Received`.)
   - Runs the functions other threads queued with `imlui::post()` / `Engine::post()` (`imlui.runtime.main_thread`).
     C++ futures settle here, so Lua coroutines awaiting them resume here, outside a frame. Then the due C++ main
     timers run (`imlui.runtime.main_timers`: `delay()`, `withTimeout`). `sleep` and Lua timers resume in `ui.__tick`
     instead ([Async](lua-api.md#async)).
   - `renderFrame()`, only if a frame is due. It first calls `lua::trimMemory` ([Lua memory](#lua-memory)). While the
     window is minimized and ImGui has no other OS window (multi-viewports), a due frame is `tickWhileMinimized()`
     instead: `ui.__tick` alone (Lua timers, ticking elements, `onFrame`), outside an ImGui frame, with the frame
     requests it serves dropped; no tree, drawing or present, so an animation (a spinner) doesn't ask again and the
     loop sleeps until a timer, input or the restore, whose event starts the settle period (a full frame). Animated
     values aren't stepped meanwhile: on the restore a moving one takes the whole elapsed time as its step (it ends).
   - In the background (a phone's), none of this but the posts and C++ timers: no frame until the app is back
     ([App lifecycle](#app-lifecycle)).
4. When the loop ends (window closed, `quit()`, or an escaping exception), `Engine::shutdown()` drops pending
   timers and posts and closes the Lua state. Every element dies, so its `runAsync` work sees its stop token stop.
   Then the window and fonts go, and `shutdownBackground()` stops and joins the worker pool.

### On-demand rendering

The engine renders only when a frame is requested. `imlui.runtime.frame_request` keeps the pending requests:
`requestFrame()` (as soon as possible), `requestFrameAfter(seconds)` and `requestFramesFor(seconds)` (continuously).
At the start of a frame, the requests that frame serves are dropped, so anything that still needs frames asks again
while it renders. A request from any thread wakes a sleeping loop. With vsync off, the engine caps the frame rate at
the monitor's refresh rate (unless `EngineConfig::capFrameRate` is off). With vsync on, presenting paces it. (Details: `imlui.runtime.frame_request`, `imlui.platform.window`.)

Everything runs on one monotonic **app clock**, `clockTime()` in `imlui.runtime.clock`. It drives frame requests,
`ui.time()`, the `now` passed to timers and ticking elements, the snackbar and `Canvas`'s `p.time`. Unlike
`ImGui::GetTime()`, it advances between frames, so a time taken after an idle period isn't already in the past.
Tests replace its source (`setClockSource`).

A test's clock runs through ten seconds in a few milliseconds, before another thread has done anything. So a wait for
what a device or another thread brings is a `DeviceWait` (same module): over once its time has passed on the app clock
**and** in real time, which in an app are one. The camera's first picture and its light, a recording's first sound and
its camera's return, and a video's `"buffering"` use it. A timeout that is only the UI's (a snackbar, an animation, the
controls' hiding) compares `clockTime()`. A test of what happens when nothing comes advances both clocks: the harness's
`advanceTime(seconds)` and `advanceRealTime(seconds)`.

Who requests frames:

| Source | Request |
|---|---|
| Input and window events (buttons, the wheel, keys, text, fingers, a pen, a drop, focus, resize, DPI change) | the 0.3 s settle period (`InputKind::Other`) |
| Pointer motion with no button held (also in the terminal) | 4 frames in a row, and one 0.06 s after the motion (`InputKind::Hover`: the frame at the new position, the next, where ImGui's `MouseDelta` is back to zero and hover-to-open menus decide, two for a menu opened on hover to appear, and the 0.04 s ImGui waits before it shows a resize border or a splitter as hovered) |
| `motion::animate` / `motion::tween` / `motion::spring` / `motion::animateColor` / `md::stateLayer` (every Material transition) | a frame while the value is still moving |
| Indeterminate `ProgressBar`, `CircularProgress`, `BusyIndicator` | every frame |
| A prop moving under its element's `transition` | every frame until it settles |
| An element's `enter` or `exit` playing | every frame until its props settle (an exit at most 2 s), and a frame when an exit ends (to lay out without it) |
| `Canvas { animated = true }` | every frame |
| `Timer` elements | a frame when the interval is due |
| `ScriptObject::notify` / `ScriptObject::emit` (C++ types), `Engine::post` | a frame (waking the loop if it sleeps) |
| Lua timers: `ui.__tick` returns the seconds until the next `setTimeout`/`setInterval` | a frame then |
| `Snackbar` | every frame while it slides in or fades out, and a frame when the fade starts |
| Tooltips | a frame every 100 ms while an item is hovered but the tooltip delay hasn't passed |
| An active text field (imlui's text editor; ImGui's `InputText` in the `ImGuiDemo` window, through the engine) | a frame at each caret blink, on and off: two every 1.2 s (`widgets::secondsToCaretBlink`), none with `io.ConfigInputTextCursorBlink` off |
| A held mouse button | frames at 30 Hz (repeat buttons, drags that pause) |
| `ui.requestFrame(ms?)`, a `window` write, `native.injectMouse` | a frame (or what the input it fakes asks for: a move with no button held and no wheel is hover) |
| A reload | the settle period |

`motion::animate` (exponential smoothing), `motion::tween` (a fixed duration along an `motion::Easing`),
`motion::spring` (a damped spring that keeps its velocity) and `motion::animateColor` share one store per ImGui context:
each is called every frame with the current target, keyed by an ImGui ID, starts at its target on its first call and
drops values unused for a while. They are frame-rate independent. The first step after a value rested is capped at 1/30
s, so a transition starting after a long sleep doesn't jump to its end; a value that was moving takes the real time
step, so steady slow frames don't run it in slow motion. A value steps once a frame: asked for again in the same frame
(a layout's passes, two widgets sharing an id) it answers with that frame's value; a different target then is taken for
the next frame, and asks for it, unless that id was contested the frame before too (two readers that disagree every
frame would ask forever). A value settles within its epsilon, or once a frame's step left it where it was (near a large
target a step is below a float's resolution: a spring to 300 used to freeze 3e-4 short with a velocity above the
epsilon). A tween whose target changes while it moves keeps its progress and bends its curve (its start is solved
again), so a target that changes every frame is followed at the same pace at any frame rate. (Details:
`src/imlui/runtime/animation.cppm`.)

The common `transition` prop (`imlui.types.transition`) eases props through that store: the readers of the visual props
and of `width`/`height` (`imlui.types.props`) and the property sync of float, double and color properties
(`imlui.types.property_sync`) pass what they read through it. A color property eases each channel (`motion::channelId`
of its id) and is written into the instance as an exact `{r, g, b, a}` table (`Property::heldColor` reads it back: the
hex a color pushes as is rounded); an unset color jumps, and so does every color on the first sync after a theme change
(the sync's `themeGeneration()` moved), so a theme switch doesn't fade the whole UI. Each value's id is the element's
identity (its instance's `objectId()`) hashed with the prop's name, independent of the ImGui ID stack, since the sync
runs outside the element's scope; a declared property's id (`typedPropId`) is seeded apart from the common prop's of the
same name (`Window`'s declared `width` and the `width` the layout reads ease apart). The parsed table is cached per
element table for the frame; a table without a `transition` costs one raw lookup per read and gets no cache entry. A
table whose element eased a size stays in the cache while its animation is stored, so a size that goes to fill always
drops it (`dropSize`, which costs nothing while no entry has eased a size: a count of them). The sync eases only what it
writes into the instance, takes a value the instance already holds (a widget's write-back) at once, starts from what the
instance holds when that isn't what it assigned last (a widget changed it, and a handler the target), settles a property
within 1/10000 of its target, and keeps syncing a moving static property each frame. A property declared
`animatable(false)` isn't eased (`default` skips it; an entry for it, or for an integer or choice property, is
reported).

`enter` and `exit` (`imlui.types.presence`) work through the same store and ids. Each element with one has a state by
its identity (New, Shown, Exiting, Hidden), dropped when its instance dies. `visualProps` asks it for the frame's
`Motion`: on an appearance it puts each prop `enter` names at its value (`motion::jumpTo`), and those props are then
eased, set or not, by their `transition` entry or a 200 ms tween until they settle; while it exits, the props `exit`
names have their `exit` values as targets, and the frame after they all reached them (or 2 s, or its longest tween) the
exit ends (a frame is requested for it). `shown` keeps an element whose `visible` went false rendering while it exits,
if it was rendered on the last frame (one that isn't rendered meanwhile is over at once). The renderer wraps an exiting
element in an inert scope (`widgets::beginInert`): its items take no input, an item inside that was active is released
when the scope ends (`ActiveIdIsAlive` tells it was submitted there), and no tooltip, `hovered` or press reaches
anything inside (`widgets::inertDepth`). Around the children of an element with an `enter` it opens a
`presence::EnterScope`: an element that appears while its nearest such ancestor enters on the same frame doesn't play
its own. When an enter settles, its props' store values go (`motion::forget`), so an exit starts where each prop is. The
Lua-side `If`, `Loader` and `Repeater`, once they or a child have an `enter` or `exit` (`__animates`), keep what they
returned (`presenceList` in `imlui/_dsl/presence.lua`): a child new in their list gets their
`enter`/`exit`/`transition`/`enterOnStart` (`inheritPresence`, taken back by `releasePresence` once it is gone); a child
that leaves their list is told to `native.presenceLeave` and stays in it, after what preceded it, until
`native.presenceGone` (asked on every frame, which is what keeps the child exiting: one its container didn't ask about
on a frame is shown by another place); one that comes back is told `native.presenceReturn`. An inline child (an `If` row) is never
rendered itself, so those calls go to what it showed (`leaveTree`). A delegate rebuilt in the same place (`swap`, filled
by `repeaterChildren` and the `Loader`) replaces the old one without either. The list they return holds exiting children
weakly; `holdNow`/`holdLast` (rotated by `ui.__tick`) hold the ones rendered on the last two frames. Without either prop
an element pays nothing in `visualProps` (its sync's `visualKeys` say so; two raw lookups when they can't tell) and two
raw lookups in `shown` while hidden, a container one field read per call.

### Scaling

`imlui.theme.dpi` holds the monitor **content scale** and the user **zoom**. `dpiScale()` is their product, and
`dp(v)` converts with it. A monitor or zoom change (`window.zoom`, `window:zoomBy()`) is applied at the
start of the next frame by `syncScale()`. If the effective scale changed, `reapplyTheme()` rebuilds the ImGui style
scaled by `dpiScale()`. (Details: `imlui.theme.dpi`, `src/imlui/features/gui/sdl_window.cppm`.)

### Safe area

On a phone the window is edge to edge, under the system bars and a display cutout; the **safe area** is what they
leave ([Elements](elements.md#the-safe-area) for what an app sees). The mechanism is ImGui's own **work rect** of the
main viewport, which everything that places itself already used:

1. `platform::Window::safeArea()` holds the insets in window coordinates (ImGui's units) from `SDL_GetWindowSafeArea`
   (on Android: the insets SDL's Java side reports: the system bars', the cutout's and the system gestures', which
   `ImluiActivity` filters out, see [Getting started](getting-started.md#android)), read again on
   `SDL_EVENT_WINDOW_SAFE_AREA_CHANGED` and every resize (a rotation), which wake the loop. A frame rendered inside the
   event poll for a new size keeps the insets it had: SDL has that size's safe area only after the size event. All 0 on
   a desktop.
2. Before each frame the Engine hands them to `imlui.runtime.safe_area` (`setPlatformSafeArea`), and right after
   `ImGui::NewFrame()` `applySafeArea()` adds them to the main viewport's work insets (`ImGuiViewportP::WorkInsetMin` /
   `WorkInsetMax`, on top of what ImGui locked for the frame) and updates `WorkPos` / `WorkSize`. With no insets it
   does nothing: the work rect is the main rect, as before. Insets injected in dp (`native.injectSafeArea`, the UI
   tests' and previews' way, `injectSafeArea`) replace the platform's; the test harness applies them the same way.
3. What uses the work rect keeps out of the bars with no change: the `ApplicationWindow`'s window (its content), menus,
   flyouts and pickers (`layout::windowWorkArea`), tooltips (`widgets::placeTooltip`), the dialogs
   (`widgets::beginModal` centers in the work rect), the snackbars. The **main rect** (`Pos`, `Size`) stays the whole
   window, for what goes edge to edge: the `ApplicationWindow`'s background (painted on the background draw list over
   the whole viewport while there are insets), a modal drawer's scrim and sheet (its scrolling contents keep to the work
   rect: `ModalDrawerFrame::contentMin`/`contentMax`), and `ApplicationWindow { safeArea = false }`'s window.
4. Bars at the safe area's edges own the insets beyond them (`layout::bleedIntoSafeArea`, `imlui.runtime.placement`): a
   `NavigationBar` whose bottom is at the work rect's bottom (within a pixel) fills on to the window's bottom edge (and
   through the left and right insets it touches), a `TopAppBar` at the top up to the window's top, by pushing a clip
   rect past their window's for that fill; their contents stay inside. Such a `NavigationBar` also records its top edge
   each frame (`layout::reserveBottomEdge`), and `layout::overlayBottom()` (the work rect's bottom, or the highest edge
   recorded this frame or the last) is where the snackbars of both skins anchor: above bottom navigation, as Material
   and Fluent place them on mobile. That rule holds on a desktop too.

`safeArea()` reads the insets back from the work rect, in dp. On Android the window is edge to edge only if the app's
activity makes it so (`setDecorFitsSystemWindows(false)`, transparent bars, the cutout mode), as imlui's
`ImluiActivity` does; otherwise SDL reports no insets. On Android 10, where SDL's surface reports none,
`ImluiActivity` lays the window out with the system UI flags and reports the bars' and the cutout's insets to SDL
itself. The system bars' icon color follows the app: `Window::setTitleBarColors`, which the Engine calls every frame
with the theme's window background, sends `SDL_SendAndroidMessage(Window::androidSystemBarsCommand, light)` when the
background turns light or dark, and the activity (`ImluiActivity.COMMAND_SYSTEM_BARS`) applies it on its UI thread
([Getting started](getting-started.md#android)).

### On-screen keyboard

A phone's on-screen keyboard (the IME) covers the bottom of the window while text is typed. What a field asks of it,
where it is and what the system does with it go through three modules ([Elements](elements.md#the-on-screen-keyboard)
for what an app sees):

1. **`imlui.input.keyboard`** (a base module, namespace `imlui::keyboard`) holds the state. The text input being
   edited asks for its keyboard each frame (`request(Options)`: `InputType`, password and multi-line, `Capitalize`,
   autocorrect, `ImeAction`): `widgets::textFieldInput` for every skin's `TextField` / `TextArea` from
   `TextFieldOptions::keyboard` (the element's `inputType`, `capitalize`, `autocorrect`, `imeAction`), and
   `widgets::spinBoxInput` (a number pad). The platform reports the keyboard's height over the window's bottom edge
   (`setPlatformInset`, window coordinates) and whether it is shown; `inject(dp)` (`native.injectKeyboard`) replaces
   both for tests. `beginFrame()`, right after `ImGui::NewFrame()` in the Engine and the test harness, fixes the
   frame's `inset()`.
2. **The layout** (`imlui.runtime.safe_area`): `applySafeArea()` takes the inset off the bottom of the main viewport's
   work rect, where it reaches higher than the safe area's bottom (it counts from the window's edge, over the
   navigation bar). Everything placed in the work rect ends above the keyboard, as Android's `adjustResize` resizes
   a window: the content, a `ScrollView` filling it (shorter, so it scrolls further), dialogs and snackbars.
   `safeAreaInsets()` (`safeArea()`) leaves the keyboard's part out; `keyboardInset()` reads it in dp, and
   `keyboardOverlap()` is that part (how far the keyboard reaches above the safe area's bottom). A bottom navigation
   bar is the exception, as in a Compose `Scaffold`: a `NavigationBar` along the safe area's bottom (and a
   `NavigationSuite`'s bar, through `NavigationBar::shownHeight`) is laid out and drawn at its height less that
   overlap, its top part in place, so the keyboard covers it before the content above moves.
3. **The field in view** (`imlui.runtime.keyboard_reveal`): after the tree, `keepActiveInputInView()` scrolls the
   windows the active text input is in, innermost first and then each parent (as ImGui's `ScrollToRect` does), until
   the field is inside each one's visible part (its inner clip rect, cut at the keyboard's top) with a 16dp margin:
   the whole field that `TextField` and `SpinBox` report (`fieldBounds`: the container and its supporting text), or
   the caret's line (ImGui's IME position) for another input or a field taller than the room. It does so when the
   input becomes active, when the room changes (the keyboard came, slid, changed height), when the text is edited and
   when the field is drawn in another window (a `Dialog` whose content no longer fits above the keyboard scrolls it in
   a child window; again on that window's first frame, before it knows its range), not on other frames, so the user may scroll it away meanwhile; never while no keyboard is up (a desktop). Right
   after the work rect changed (a rotation, a resize, the keyboard coming up at once), an input the frame left out is
   held for 4 frames: kept alive, the IME data and the keyboard it asked for (`keyboard::request`) as they were, and
   its windows scrolled to where the field was in its own window (or its caret's line), whatever the keyboard does.
   Android puts the keyboard down as the window turns, so without this a field the new layout put out of view inside
   a `Card` (a child window, which ImGui skips whole when it is clipped away) was never drawn again: its editing
   ended, and the text input first switched to a plain one.

**Why the work rect and not a pan or padding.** With a pan (Android's `adjustPan`, or moving the whole UI up) the top
of the app goes off screen with the field, and a field at the bottom of a `ScrollView` that already shows its end
can't come up at all; padding each scroll view's content at its end (Compose's `imePadding`) would need every
scrolling element to take part, and a field outside one (a chat's input row under a list) would stay covered. Ending
the work rect at the keyboard is the one place everything already lays out against (the safe area), and scrolling
then only has to bring the field into its windows' visible part.

**The platform** (`imlui.platform.text_input`, the wrapper):

- It wraps the ImGui backend's IME callback (`Platform_SetImeDataFn`, `installTextInput()` from `Window::open`), so
  the text input starts with the field's properties (`SDL_StartTextInputWithProperties`; `textInputProperties()`
  maps the options to SDL's type, capitalization, autocorrect and multi-line, and to Android's `inputType` and
  `imeOptions`, also passed as `SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER`) before the backend's own
  `SDL_StartTextInput` finds it on. Single-line fields say so: SDL's default is multi-line, which gives no action key.
  A field asking for another keyboard while the text input is on (a tap from an e-mail field to a number field) gets
  it each frame (`syncTextInput()`, from `Window::beginFrame`): SDL's properties updated and, on Android, the
  input restarted with the new type (`androidRestartInputCommand`), the keyboard staying up. A keyboard shown again
  after the keyboard's own hide key comes with the new field's type: `ImluiTextEdit`, which keeps the focus then,
  restarts the input when SDL gives it another type. A key held since before a field was edited doesn't repeat into
  it: `ImluiTextEdit` drops the system's repeats of a key it didn't see go down (`dispatchKeyEventPreIme`), and the
  text editor locks an Enter already down when the field activates until its release
  (`ImGuiInputFlags_LockUntilRelease`), on every platform. Neither SDL's surface nor `ImluiTextEdit` shows Android's
  focus highlight, which covered the whole app once a hardware key ended a field (SDL focuses its surface then).
- **Next**: a single-line field accepted with `ImeAction::Next` (Enter: Android's action key sends it) calls
  `keyboard::focusNext()`; the next text input submitted on that frame (not read-only, disabled or inert) calls
  `ImGui::SetKeyboardFocusHere()`, and while the focus is on its way (`hopping()`, a few frames at most) the stop the
  backend would make in between is held back, so the keyboard doesn't go down and up again.
- **The system hiding the keyboard**: Back (SDL's editor view turns it into `SDL_StopTextInput`) and the keyboard's
  own hide key send `SDL_EVENT_SCREEN_KEYBOARD_HIDDEN` while the field is still edited; `keyboard::hiddenBySystem()`,
  and the next `beginFrame()` stops the editing (`ImGui::ClearActiveID`), as Back does with a hardware keyboard. The
  field doesn't stay active without a keyboard (before, a tap on it then didn't bring the keyboard back, and a
  rotation did). A hide the module's own stop caused comes within a second of it and is told apart; a field that
  became active meanwhile asks for the keyboard again (SDL doesn't show it while it still thinks it shown). A rotation
  is told apart too: Android reports the keyboard gone while the window turns, with SDL's text input still on (Back
  stops it first). A hide with the text input on settles 400ms later (an SDL timer wakes the loop): with a resize or a
  turn of the window within a second of it, or the keyboard back, the field stays edited and asks for the keyboard
  again; else (the hide key) the editing ends. A tap on a field still being edited (`keyboard::requestShow()`) shows a
  hidden keyboard too.
- **An input method's composition** (an IME's, a dead key's): `SdlWindow` sets `SDL_HINT_IME_IMPLEMENTED_UI` to
  `"composition"` before `SDL_Init`, so the system draws no composition window of its own (Windows: SDL clears
  `ISC_SHOWUICOMPOSITIONWINDOW` and traps the IME's messages; X11 and IBus: preedit callbacks; Wayland and macOS send
  it anyway, and it showed nowhere before) and SDL sends `SDL_EVENT_TEXT_EDITING` instead: the text, the caret and the
  part being converted, in characters. `handleTextInputEvent` hands it to `text_edit::setComposition`, and imlui's
  editor being edited shows it inline (`imlui.widgets.text_editor`); the committed text comes as
  `SDL_EVENT_TEXT_INPUT`, typed text. The candidates stay the system's window (no `"candidates"`), placed by the IME
  data, which point at the composition's start while it composes. When the editor drops it (a click, Escape, the field
  ending or another one taking over) `syncTextInput()` cancels the input method's with `SDL_ClearComposition`, as
  `SDL_StopTextInput` does (Windows `CPS_CANCEL`; macOS has no such call in SDL, its IME keeps its text until the next
  key). Android (SDL's input connection commits the text being composed at once, with backspaces as it changes) and a
  browser (no composition events; the page's field holds the composed word, which the mirror types) send none. An
  ImGui `InputText` (the `ImGuiDemo` element's, the only one left) shows no composition: the system draws none for it
  either.
- **A browser** (`imlui.platform.web_keyboard`, `$imluiKeyboard` in `web/imlui.lib.js`): SDL has no keyboard there, and the
  browser shows its own only for an HTML field. So starting the text input focuses an invisible one with the field's
  `inputmode`, `enterkeyhint` and the like, unless the user's last press was a mouse's. A keyboard edits more than the
  caret's place (it corrects the word before it), so that field holds the same text and selection as the text input being edited (imlui's editor, through
  `imlui.input.text_edit_state`; the `ImGuiDemo` element's ImGui `InputText` isn't mirrored): before each frame `TextMirror`
  compares them, selects in the input what the user replaced and types the new text over it,
  or sets the page's field when the app changed the text. Its height is what the visual viewport lacks of the page's;
  shown and hidden are pushed as SDL's events, and the rest is as on Android. The field losing the focus is the
  keyboard hidden, but for the canvas taking it while a finger is down: Chrome on Android focuses the canvas for a
  long press (no `mousedown` to refuse), which is the editor's (it selects a word), so the field takes the focus back.
- **Android** (`ImluiActivity`, [Getting started](getting-started.md#android)): the window's soft input
  mode is `adjustResize`, which edge to edge neither resizes nor pans it; `ImluiActivity.Surface` reports the IME's
  window inset (`WindowInsets.Type.ime()`), frame by frame while it slides (a `WindowInsetsAnimation` callback), to
  the native method `ImluiActivity.nativeKeyboardInset` (exported by `android/libmain.map`), which stores it and wakes
  the loop with an SDL event of the module's own (`handleTextInputEvent`). SDL sets no IME options (no action key);
  the module sends them first (`androidImeOptionsCommand`), and the activity puts `org.libsdl.app.ImluiTextEdit`, a
  subclass of SDL's editor view in SDL's package (its constructor is package private; SDL's sources stay unmodified),
  in place of SDL's, which adds them when the keyboard connects. The keyboard's action key reaches the app as Enter
  (Android's `BaseInputConnection.performEditorAction`). The test `android.constants` checks the messages' numbers.

### Back

**Back** is Android's Back button or back gesture, or a keyboard's Browser Back key on a desktop: SDL delivers both as
the key `SDL_SCANCODE_AC_BACK`, which ImGui's backend turns into `ImGuiKey_AppBack`. On Android SDL's views pass the
Back key to the app as it is (`SDLActivity.handleKeyEvent` consumes it), whatever `SDL_HINT_ANDROID_TRAP_BACK_BUTTON`
says: the hint only changes `SDLActivity.onBackPressed`, which a Back the views didn't consume reaches. imlui leaves it
alone. One press does the first
of these that applies, innermost first (`imlui.runtime.back_press`, the press taken once per frame by `back::take()`):

1. A `Shortcut` element on AppBack that fires takes it before anything else (`imlui.ui.shortcuts`): the presses are
   matched at the start of the frame, before the tree, so the surfaces below find it taken.
2. While the tree renders, the top-most `Dialog`, `ModalNavigationDrawer` or `BottomSheet` closes, on the same
   conditions as for Escape (no popup over it, `popupOver`; not inert; the drawer focused) and not while a text field is
   being typed in: `back::dismissPressed()` where they read Escape (`widgets::modalCloseRequested`,
   `widgets::beginModalDrawerWindow`, `widgets::beginBottomSheetWindow`, so both skins).
3. After the tree and the overlays, `back::finishFrame()`: an active text field stops being edited (its text kept;
   `ImGui::ClearActiveID`), else the top popup closes unless it is modal (a menu, a `ComboBox`'s list, a flyout:
   `ClosePopupToLevel`, what ImGui's Escape does in `NavUpdateCancelRequest`); a modal one left open (a dialog that
   couldn't close on this press: a popup closed over it a frame ago, or inert while it leaves) keeps the press, so
   Back never reaches the app under a modal dialog.
4. Else the Engine runs `ui.__back` (`Engine::runBackHandlers`): the `onBack` handlers, the newest first, until one
   returns `true`; else the platform's default: on Android `window:minimize()`, which moves the task to the
   background with the process kept, as Android does for a root activity (not `SDL_SendAndroidBackButton`, which
   would finish the activity and end the app); on a desktop nothing.

Steps 2 to 4 happen at the press's frame, so one press closes one surface; a menu closed over a dialog leaves the
dialog to the next press (its `popupOver` record is a frame old). Escape is not Back: it keeps its own handling and
never reaches `onBack`. On Android the soft keyboard takes the Back that hides it before the app sees a key; the field
stays active (step 3 stops it on the next press). The test harness (`imlui::testing::HeadlessFrame`) runs steps 3 and
4 after its tree and overlays like the Engine, so tests inject `AppBack` (`native.injectKey`) and see the default as a
`WindowAction::Minimize` (`setWindowActionHandler`).

### App lifecycle

A phone's OS runs the app through a lifecycle: it sends it to the **background** (another app in front, the screen
off), may **kill** it there without any quit event (Android does), warns it when **memory runs low**, and **ends** it
(Android destroys its activity). SDL 3 reports these as app events (`SDL_EVENT_WILL_ENTER_BACKGROUND`,
`DID_ENTER_BACKGROUND`, `WILL_ENTER_FOREGROUND`, `DID_ENTER_FOREGROUND`, `LOW_MEMORY`, `TERMINATING`), which it
**doesn't queue**: it calls the event watches with them, and the app must act before the watch returns. On Android
they come from `Android_PumpEvents`, inside the frame loop's own event poll on SDL's thread (the Java side only
queues them as lifecycle requests: `nativePause`, `nativeResume`, `nativeLowMemory`, `nativeSendQuit`); right after
the pause's pair, SDL backs up the EGL context and, with `SDL_HINT_ANDROID_BLOCK_ON_PAUSE` (on by default), blocks in
that poll until the resume. A desktop sends none of them.

1. `platform::Window` handles them in its event watch, on its own thread, at once (`onAppEvent`): the first of the
   background pair sets `background()` and calls the lifecycle callback (`setLifecycleCallback`) with `Background`;
   `DID_ENTER_FOREGROUND` (after SDL restored the GL context) clears it and calls `Foreground`; `LowMemory` and
   `Terminating` go straight through. An app event sent on another thread (SDL 3 doesn't) is kept and handled at the
   end of the poll. While `background()`, `draw()` and `present()` leave the renderer alone and no live-resize refresh
   runs: no GL call nor swapchain use while the surface may be gone. A GL context SDL had to make anew
   starts the renderer again ([a lost device](#renderers)); an SDL_GPU device outlives the background, and its renderer goes on.

   Android takes the **surface** away on Java's thread, though, while a frame may be under way on SDL's, and an activity
   that is destroyed at once (a new screen density, a system overlay's change) sends no background event at all: SDL
   drops the pause it had queued when the end comes. OpenGL is safe, as SDL has Java wait for the frame loop there
   (up to 0.5 s). SDL_GPU's Vulkan driver (3.4.20, `VULKAN_INTERNAL_AcquireSwapchainTexture`) notes a lost surface, and
   at the next frame destroys it and makes another. With no `ANativeWindow` making the surface fails, SDL keeps the
   handle of the destroyed one, and whatever comes next destroys it again: a SIGSEGV in `vkDestroySurfaceKHR`. (When only
   the swapchain fails, the new surface's handle is good.) SDL's main still does so (2026-12-31). Nor does it see the
   loss when the window's size changed meanwhile (a rotation): it rebuilds the swapchain on the old surface, at every
   frame, in vain. So on Android imlui never lets SDL get there. `GpuBackend::present()` keeps to
   **`imlui.platform.surface_claim`**:
   - *Before each frame* it looks whether the claimed surface is lost: the window has another `ANativeWindow` or none
     (SDL takes it from the window's properties before the surface goes), or the old one takes no pictures any more.
     Then the window is released, while SDL's handle is still a surface, and claimed again as soon as there is an
     `ANativeWindow` (`reclaim()`, with the vsync present mode again). That frame shows already.
   - *No swapchain image* means that the surface went since that look. SDL has only noted it so far (and calls it a
     success), so the window is released at once, before SDL is asked again. That frame is lost: `present()` returns
     false, and `Window::present()` asks for another (`postEmptyEvent`), so a still UI shows too. After three claims in
     a row without a frame shown it stops asking (no frame loop on a surface that keeps failing).
   - A surface lost *as the frame is presented* SDL notes without telling anybody. The look before the next frame finds
     it, as a surface once lost stays lost.

   Tests: `SurfaceClaim.*`, with a stand-in for SDL that loses the surface before each of its steps in turn, and
   [a loop on the emulator](development.md#leaving-an-android-app-and-coming-back).

   With OpenGL ES a frame that was swapped without an error needn't be the one on the screen. A page that moves, or
   whose frames are quick, draws others in the settle period (0.3 s); a still one with a slow frame draws only that one.
   `OpenGLBackend::present()` asks **`imlui.platform.surface_frames`** and returns false for such a frame, so
   `Window::present()` has another drawn:
   - *A new size* (a rotation): an EGL surface takes the window's size with its next buffer, at the swap, so the first
     frame of the new layout goes into a buffer of the old size and is cut off. The surface's size (`eglQuerySurface`)
     is compared with the window's before each swap. After three misfits in a row it stops asking.
   - *The first frame after a return* (`RenderBackend::surfaceRenewed()`, at `DID_ENTER_FOREGROUND`: SDL resumes only once
     the new surface is there). SDL makes the EGL surface on Java's thread (3.4.20, `onNativeSurfaceChanged` in
     `SDL_android.c`) and draws into it on its own. EGL allows that, but the Android emulator's driver leaves the
     surface's first buffer in the commands of the thread that made it, unsent, and the first frame goes nowhere: a black
     window. A phone's own driver isn't known to do so. SDL_GPU makes its surface on the thread that draws.
2. The Engine's callback runs **`handleLifecycle`** (`imlui.app.lifecycle`, which the test harness runs too):
   - *Background*: `permissions::setForeground(false)`, the script's `onBackground` hooks (`ui.__lifecycle("background")`,
     which then saves the `savedState`s), then `saveNow()`
     (`imlui.runtime.save_hooks`): every `SaveHook` saves what its owner held back for a later frame (a `DockSpace`'s
     arrangement, the window of `ApplicationWindow { persist = true }`), what the hooks left too; then the log is flushed. All synchronous, before the watch returns, so
     done before SDL blocks or the OS kills the process. `ui.storage` writes are synchronous anyway (atomic file
     replace, flushed to the disk).
   - *Foreground*: the `onForeground` hooks, the permissions asked again and a queued permission request started
     (`imlui.app.permissions`: `setForeground(true)`; in the background a request waits), and a frame; the Engine forgets the last presented size (a full frame,
     laid out again: the screen may have rotated) and starts the settle period.
   - *LowMemory*: the `onLowMemory` hooks (the app drops its own caches), then `releaseMemory`: the cache registry's
     trim functions (`diag::trimCaches`: `layout.cache` drops every entry that isn't live, `image.cache` every image
     not drawn in the last two frames and the failures, `fluent.shadowMeshes` the meshes not drawn), the font atlas
     compacted (`imgui::compactFontAtlas`: glyphs of sizes no longer used), a full Lua collection
     (`lua::collectGarbage`) and the Lua pool's empty chunks given back (`lua::trimMemory`, forced). It logs the Lua
     heap, the trimmed stores' entries and bytes, the font atlas and the process's private bytes before and after.
     The released textures are destroyed by the backend in the next frame drawn, so in the background only their CPU
     side goes at once.
   - *Terminating*: `saveNow()`, then the Engine runs the `onQuit` callbacks at once (Android waits a second at most for
     the loop to end once the activity is destroyed; SDL queued a quit before the event) and quits; the loop doesn't
     run them a second time.
3. While `background()`, the frame loop renders nothing, checks no files, reloads nothing and sweeps no images: it
   sleeps until an event, a post or a C++ main timer (those still run). Frame requests (animations, timers, `onFrame`
   callbacks asking again) wait, and Lua timers come due on the first frame after the foreground.

`Window::simulateLifecycle(event)` pushes the same SDL events on the window's thread (`SDL_PushEvent` calls the
watches before it queues the event; `handleEvent` ignores the queued copy), between frames: `native.injectLifecycle`
uses it (posted, or after a delay as a C++ main timer), and the smoke tests `smoke.lifecycle.*` check that no frame is
rendered in the background and one follows the foreground. In the headless harness `native.injectLifecycle` runs
`handleLifecycle` before the next frame, with no background state (UI tests render the frames they ask for).

### System colors

A theme can follow the OS's colors (see [Theming](theming.md#system-colors-and-dynamic-color)): `dark = "system"`, the
OS's light or dark mode, and `dynamicColor = true`, Android 12's dynamic color (Material You: five tonal palettes the
system derives from the wallpaper). What the OS says is kept in `imlui.theme.system_colors` (`systemColors()`), which
`themeFromTable` reads as it makes a theme. So are high contrast, with a contrast theme's colors, and reduced motion,
which a theme follows unless it says otherwise ([High contrast](theming.md#high-contrast), [Reduced
motion](theming.md#reduced-motion)).

1. `platform::readSystemAppearance()` (`imlui.platform.system_appearance`, the only module with JNI) reads it:
   `SDL_GetSystemTheme()` for the mode (SDL follows Windows' app mode, macOS's appearance, Android's dark theme:
   `SDLActivity` reports `Configuration.uiMode`, which the manifest's `configChanges` lets it handle without a
   restart), and on Android `ImluiActivity.getSystemPalettes()`, called through JNI from the frame loop's thread
   (`SDL_GetAndroidJNIEnv`, `SDL_GetAndroidActivity`): an `int[65]` of ARGB colors, `android.R.color.system_accent1_0`
   ... `system_neutral2_1000` in a fixed order (the test `android.constants` checks the Java side's name, count and
   order against the C++ side's), or `null` before Android 12. An activity that isn't an `ImluiActivity` has no such
   method: logged, no palettes. No native method of the library's own is needed (`libmain.so` exports only `main` and
   `JNI_OnLoad`): C++ calls Java, never the other way. High contrast and reduced motion are `SystemParametersInfo` and
   `GetSysColor` on Windows, `ImluiActivity.getSystemAccessibility()` (bits) on Android and media queries on the web.
   SDL has no event for them, so `watchSystemAppearance(window)` pushes SDL's theme event when Windows or the browser
   reports a change; on Android the read on the foreground covers it.
2. The Engine reads it (`refreshSystemColors`) before the script loads, when SDL reports
   `SDL_EVENT_SYSTEM_THEME_CHANGED` (`Window::setSystemThemeCallback`), and when the app comes back to the foreground.
   When it changed (`setSystemColors`), the Engine runs `ui.__systemColors`, which makes the theme in effect again from
   its table (`ui.__theme`, with its script `ui.__themeScript`) if that table follows the system (`dark = "system"` or
   `dynamicColor = true`, or high contrast, which changed), and asks for frames. A `themeState` is made again from its current values the same way.
3. The palettes change with the wallpaper, which the user changes outside the app. Android then recreates the
   activity (a configuration change an app can't handle itself, from Android 12L on): SDL ends the app's `main` (a
   quit, after the background's saves), and as `SDL_HINT_ANDROID_ALLOW_RECREATE_ACTIVITY` is off by default it ends the
   process, which Android starts anew for the new activity. The new start reads the new palettes; the read on the
   foreground covers a change that came without a recreation.

**High contrast** is `Theme::contrast`, the contrast theme the `Theme` is made from: `applyContrast`
(`imlui.theme.theme_for`), the last step of making one, sets the scheme (`schemeFromContrast`), the mode and the seed
from it and drops the raw ImGui colors; color tokens are skipped as they are resolved (`takesColorTokens`). A skin with
colors of its own makes them from `Theme::contrast` (`fluent::colorsFor(contrast, error)`). **Reduced motion** is
`motion::reduced()`, asked by `animate`, `tween` and `spring` themselves, so a skin's motion needs nothing for it.

Tests and tools inject them: `native.injectSystemColors{ dark =, palettes =, highContrast =, contrast =, reducedMotion = }` sets them as the platform would and runs
`ui.__systemColors` when they changed.

**The app's language** goes the same way: the Engine reads the languages the user prefers
(`imlui.platform.system_languages`) into `imlui.language`, which also keeps the app's choice (`setLanguage`) over a reload.
The rest is Lua (`src/resources/imlui/_dsl/language.lua`): it finds the file, `translations/<tag>.lua`, runs it without
globals, keeps its texts for `tr()` and hands imlui's own (`imlui.language.own_texts`) to C++, where `language::text()`
gives them. When the OS's languages change, `ui.__systemLanguages()` reloads an app whose language changes with them. A
failed reload puts imlui's texts back (`HostSettings`).

**How the OS writes dates** goes the same way: the Engine reads it (`imlui.platform.date_preferences`) at the start, on
SDL's `SDL_EVENT_LOCALE_CHANGED` and when the app comes back to the foreground, into `imlui.calendar.locale`, which lays
the script's `dateLocale{}` over it. The pickers compare `appLocaleGeneration()`, so a change shows on the next frame.
Today's date is the script's (`imlui.lua.wall_clock` calls `os.date`), so UI tests pin it with the rest of the clock.

### Rendering a frame

`renderFrame()` renders one complete frame:

1. `beginFrameRequests()`, then **`syncScale()`**, which applies a pending zoom and the pending theme. `theme{}`
   and `setTheme` only *schedule* a theme. Applying it between frames lets a click handler change the theme without
   breaking that frame's ImGui style stack.
2. `window.beginFrame()` starts a new ImGui frame.
3. `Renderer::beginFrame()`: the keys pressed go to the `Shortcut` elements of the frame before, what was on screen
   when they went down (`imlui.ui.shortcuts`), so their actions run before the tree, as an `onFrame` callback does.
4. `ui.__tick(now)` runs, in order:
   - due `setTimeout`/`setInterval` timers, each in `xpcall`, so one failure doesn't skip the rest;
   - the C++ ticking elements (`Timer`), rendered or not;
   - the `onFrame` callbacks.

   It returns the seconds until the next timer. If an inline container dropped children last frame and a ticking
   element is one of them or inside one (found through its parent links), it first runs a full garbage collection,
   so a dropped `Timer` stops now. Dropped content without one costs no collection: a full one is proportional to
   the whole heap (about 20 ms a frame on the bench's `loader` at 5000 rows, a `Loader` whose item changes every frame).
5. Renders the root element, inside `luaui::renderProtected` (see the error overlay below).
6. Renders **overlays**: the children of `ui.__overlays`, protected the same way. Today that's the app-wide
   `Snackbar` driven by `snackbar()`. Overlays draw above everything else. Then a **Back** press that nothing took
   ends here (`back::finishFrame()`, and `ui.__back` for what is left: see [Back](#back)).
7. Draws the **error overlay** if any script errors were recorded, and checks the fresh-reload hotkey
   (`ReloadControls`, `imlui.app.reload_controls`; the reload runs before the next frame). A Ctrl + wheel
   that no zoomable `ScrollView` under the mouse took goes to the app's `Shortcut { "Ctrl+WheelUp" }` at the start of
   the next frame (`touch::wheelNotches`, `imlui.ui.shortcuts`).
8. `window.endFrame()`: clears to `WindowBg`, renders the ImGui draw data and presents it (the renderer's).
9. Sets the native window title from `Renderer::windowTitle()`: the root `ApplicationWindow`'s `title`, when it has
   one.

**Live resize.** On Windows, the OS runs a modal loop while the user drags the window border, and
`SDL_WaitEventTimeout()` doesn't return. The engine registers a **refresh callback** that the window calls from an
SDL event watch during that loop. It runs the posted functions, the due C++ main timers and `renderFrame()`. It only
runs inside `waitEvents()`, never during a frame. So the UI keeps up with the drag.
Vsync is paused from the second frame of a poll until the poll returns, so the frames of a drag don't each wait for a
vertical blank; a poll that renders one frame (the window shown, a move, a size the app set, another monitor's scale)
keeps it, as on SDL_GPU each switch of the present mode waits for the GPU and rebuilds the swapchain (its Direct3D 12
and Vulkan drivers). (Details: `Window::refreshDuringEvents` in `src/imlui/features/gui/sdl_window.cppm`.) The watch acts only on events sent on the window's
own thread, the one that runs the frame loop: on Android SDL sends the window's events (a resize, the surface coming
back after a pause) from the Java UI thread, and a frame rendered there would race the loop's (with SDL_GPU, two
threads destroying one Vulkan swapchain). Those events reach the loop through the queue, which also keeps the content
scale and the refresh rate up to date for them.

**Frames after a size change.** Some layouts place children using sizes from the last frame (a `Row`'s widths, a
stack's `align`, the TopAppBar's actions, a `Box`'s later layers). Right after a resize they would be one frame late. So when the framebuffer
size or `dpiScale()` changed and the frame was stale (`layout::staleCount()` moved), `renderFrame()` renders it
again before presenting, up to `Engine::resizePasses` passes. Only the first pass takes input, so a click runs its
handler once. (Details: `src/imlui/app/engine.cppm`.)

**Error overlay.** All calls into Lua go through `luaui::safeCall`, which runs `pcall` with a traceback handler.
Errors are logged with the source tag `lua`, deduplicated, and capped at the last 32. While any are recorded, a panel
at the bottom center shows them, with **Dismiss**, **Reload** and **Reload fresh** buttons (the last one, like
Ctrl+Shift+R in a dev build, `EngineConfig::freshReloadHotkey`, starts every state from its initial values: see
[Hot reload](#hot-reload)). An error in a binding or handler only
affects that value or call, and the rest of the UI keeps rendering. Reads and writes of a `bind(t, k)` source also go
through `safeCall`, since a `state{}` proxy's `__newindex` runs `watch()` callbacks.

Lua is compiled as C++ (`external/lua_cxx/imlui_lua.cpp`), so a Lua error is a C++ exception (`lua::Raised`), not
a `longjmp`. Destructors of C++ frames between the raise and the catch run normally. Code at the boundary may hold
C++ objects and raise anywhere. Two rules remain:

- C++ code never swallows a `lua::Raised`. A `catch (...)` that may see one rethrows it first:
  `catch (const lua::Raised&) { throw; }`.
- A destructor that touches the Lua stack must not drop the error value while it unwinds (`lua::StackGuard` handles
  this).

An error raised outside any `pcall` reaches the panic handler, and Lua aborts the process. So there are last lines
of defence:

- The render pass (steps 4 and 5) runs inside `luaui::renderProtected`. An unforeseen error is reported, and the
  ImGui and imlui stacks the pass left open are closed, so the frame still ends. The rest of the pass is skipped,
  so this is not error handling: code that calls into Lua while rendering still uses `safeCall`.
- Code that touches Lua outside a frame and outside any Lua call runs inside `luaui::protectedCall`
  (`imlui.lua.errors`). This covers `ScriptObject::notify()` and `emit()`, and the engine's setup of a new state.
- `luaui::panicHandler` logs anything that escapes even that before Lua aborts.

C++ exceptions are converted at the library's C functions:

- Methods (`TypeBuilder`), `imlui.native`, `imlui.types` and the render pass (`luaui::catchCxx`) raise a Lua error
  with a message, such as `Gauge:reset: ...`.
- Property hooks, `componentComplete()`, `tick()` and `destroyed()` are reported as script errors instead
  (`luaui::reportCxx`). `destroyed()` runs from `__gc`, which must never raise.
- The `imlui.resource` functions return nil and a message.
- An unconverted exception (a bug) is reported as `unknown C++ exception` (or `"not enough memory"`).

A constructor that throws is reported once as `<Type>: constructor failed: <what>`. The element then renders
nothing, with zero size. (Details: `src/imlui/types/instances.cppm`, `src/imlui/ui/renderer.cppm`.) The property sync
of a typed element runs as a protected call, so a Lua error inside it is reported, not raised.

### Renderers

The window draws through one of two renderers, both behind `platform::RenderBackend` (`imlui.platform.render_backend`)
in `src/wrap/`:

| Renderer | Module | ImGui backend | What it holds |
|---|---|---|---|
| OpenGL 3.3 core (OpenGL ES 3.0 on Android) | `imlui.platform.opengl_backend` (`OpenGLBackend`) | `imgui_impl_opengl3` | an SDL GL context on the window |
| SDL_GPU: Direct3D 12, Vulkan or Metal | `imlui.platform.gpu_backend` (`GpuBackend`) | `imgui_impl_sdlgpu3` | an SDL GPU device that claims the window (its swapchain) |

`platform::Window` owns the SDL window, the events and the ImGui context, and calls the backend for everything that
touches the GPU: the window flags it needs (`prepareWindow`), the context or claim and the ImGui backends
(`attach`/`detach`), vsync, and each frame's `newFrame`, `draw` and `present`. Nothing outside these two modules
calls a graphics API: fonts and images are `ImTextureData` the ImGui backend creates and updates, Canvas and Plot
draw into ImGui draw lists, and `Image { smooth = false }` uses ImGui's standard sampler callbacks
(`DrawCallback_SetSamplerNearest`/`Linear`), which both backends implement.

**Choosing one.** The root `ApplicationWindow`'s `renderer` prop (`"auto"`, `"opengl"`, `"gpu"`, `"direct3d12"`,
`"vulkan"`, `"metal"`; [Elements](elements.md#applicationwindow)) is app configuration, so it's in Lua like the rest.
A window's renderer is fixed when it's created (an OpenGL window is made with `SDL_WINDOW_OPENGL`), so the engine
opens the OS window only after the first load: `Window::create()` starts SDL and ImGui (the fonts and the theme are
loaded into it, built for a renderer that updates textures), the script runs and sets the title, size and icon, which
the window keeps until it exists, and `Window::open(GraphicsApi)` creates it with that renderer. A reload that asks
for another renderer is logged: it applies at the next start. `EngineConfig::renderer` (`IMLUI_RENDERER`) overrides
the prop, for the tests and for a user's broken driver.

**Fallback.** `Window::open` tries the renderer asked for, then the other one: an SDL_GPU request falls back to
OpenGL when `SDL_CreateGPUDevice` fails (no such driver on the platform, a GPU without the features SDL_GPU needs, a
software-only Vulkan, which is refused) or the device can't claim the window; an OpenGL request falls back to SDL_GPU
when no OpenGL 3.3 core context can be made. Each failure is a warning; only both failing stops
`run()`. The window is created again for the second try, since its flags were the first renderer's.

**The default.** `"auto"` (`defaultGraphicsApi()`) is SDL_GPU on Direct3D 12 on Windows, Vulkan on Android (below) and
OpenGL 3.3 elsewhere. SDL_GPU draws the same pixels (checked by comparing screenshots of both on Windows: Direct3D 12
and Vulkan match OpenGL but for a handful of anti-aliased edge pixels, the same mean brightness, so no gamma
difference). Why Direct3D 12 on Windows:

- *CPU use while something animates.* With vsync on, animated benchmark scenes take 4 to 15% of a core at 60 Hz on
  Direct3D 12, whose swapchain waits asleep, and about 100% on OpenGL with NVIDIA's driver. That driver swaps on a
  thread of its own, and the next frame's first GL call spins until the swap is done. The spinning is the driver's, so
  imlui doesn't work around it; an app that asks for `"opengl"` gets it.
- *Memory.* Direct3D 12's stays flat, where an OpenGL driver keeps a pool of framebuffer memory for each window size a
  resize goes through (an app with many images 53 → 75 MB of working set under fast resizing) and creeps by 2 to 5 MB an hour
  outside the heaps (the [soak tests](development.md#soak-tests)).

(For a few days in December 2026 the Windows default was OpenGL, for its faster start.) What Direct3D 12 costs,
measured on release builds 6 s after the start (December 2026, an NVIDIA RTX 5070 Ti):

| App, renderer | Window open | Private bytes | Private working set |
|---|---|---|---|
| A small app, OpenGL | 0.50 s | 62 MB | 36 MB |
| A small app, Direct3D 12 | 0.66 s | 108 MB | 51 MB |
| A small app, Vulkan | 0.66 s | 192 MB | 89 MB |
| An app with many images, OpenGL | 0.20 s | 107 MB | 52 MB |
| An app with many images, Direct3D 12 | 0.45 s | 124 MB | 55 MB |
| An app with many images, Vulkan | 0.51 s | 224 MB | 120 MB |

Most of Direct3D 12's extra time to open in this table is gone since on Windows 11. SDL created a device only to look at
its features, threw it away and created the real one, each taking as long. `GpuBackend::create` now sets
`SDL_PROP_GPU_DEVICE_CREATE_D3D12_ALLOW_FEWER_RESOURCE_SLOTS_BOOLEAN` (at most 8 storage resources across the shader
stages; ImGui's shaders have none), with which SDL skips the first one there. From the process's start to the first
frame shown, an idle benchmark scene, medians of 12 runs: 427 → 288 ms, and 236 ms with OpenGL. Windows 10 still
creates both.

**The device is made on a thread of its own, once the renderer is known.** The device is most of the time to open (210 to
280 ms of Direct3D 12's driver, against about 35 ms of imlui's own work from `main` to the script loaded).
`Window::prepareRenderer` has `GpuBackend::createInBackground` make it on its own thread (`std::async`), and
`Window::open` creates the SDL_GPU window meanwhile (it takes no flag of the device's), then takes the device.
`Engine::openWindow` calls it as soon as the renderer is certain, never by guess, so no device is made and thrown away:
right after `SDL_Init` when it is fixed before the script (`IMLUI_RENDERER`, `EngineConfig::renderer`), while the fonts,
the icons and the script load; else once the script has loaded (its `renderer`, or the default), while the OS window is
created (about 11 ms). Only Direct3D 12 is made this way: its
creation touches nothing of SDL's video state, where Vulkan's loads its library into it (`SDL_Vulkan_LoadLibrary`),
and an `SDL_GPU_DRIVER` hint (which could name Vulkan) turns it off. A small app, release build,
15 runs of each interleaved, with the device started right after `SDL_Init`: first frame 312 → 296 ms, memory
unchanged. The
[startup timeline](development.md#startup-timeline) shows the device's own start and end.

What the same app holds 3 s after its start (same machine, medians of 5 to 15 runs): OpenGL first frame 256 ms, 95 MB
private, 53 MB private working set; Direct3D 12 296 ms, 111 MB, 54 MB; Vulkan 490 ms, 193 MB, 91 MB. Before the
window opens it holds 10 MB private (5.5 MB in its heaps): the rest is the graphics driver's.

So a higher start (about 15 MB of working set on a small app, 3 MB on one with many images) and 0.05 s more to open (0.2 s on
Windows 10), for memory that doesn't grow. `"auto"` names Direct3D 12 rather than `"gpu"`: SDL may pick Vulkan, which costs about
twice as much. An app that wants the smallest start asks for `renderer = "opengl"`. macOS is the next platform where
SDL_GPU (Metal) should become the default, once checked there: Apple's OpenGL is deprecated.

**Android (in progress: built, not yet run).** There is no desktop OpenGL there: the OpenGL renderer asks
SDL for an OpenGL ES 3.0 context (EGL), includes the NDK's `GLES3/gl3.h`, starts `imgui_impl_opengl3` with
`#version 300 es` (`IMGUI_IMPL_OPENGL_ES3`, linked to `GLESv3` and `EGL`) and calls itself `OpenGL ES 3.0`. `"auto"`
is `"vulkan"` (SDL_GPU): Vulkan is Android's primary graphics API, and SDL_GPU recreates its surface when the app
returns from the background (with `GpuBackend`'s help after a rotation: see [Lifecycle](#app-lifecycle)). On a device without the Vulkan features SDL_GPU needs, the window falls back to OpenGL
ES 3.0, which every device has; to reach more devices, `GpuBackend` doesn't ask for the features `imgui_impl_sdlgpu3`
never uses there (clip distances, indirect draws' first instance, anisotropy). Which default is better (start time,
memory, battery) is to be measured on devices, as the table above was on Windows.

**Same pixels on both.** The SDL_GPU swapchain is `SDL_GPU_SWAPCHAINCOMPOSITION_SDR` (8-bit UNORM, not sRGB): colors
are written as they are, as into OpenGL's default framebuffer, so neither renderer converts gamma.

**Which one runs.** Since `"auto"` and the fallback decide at start-up, the app can ask: `Window::rendererInfo()`
returns a `platform::RendererInfo` (`imlui.platform.graphics_api`: the API in use, OpenGL ES or not, the SDL_GPU
driver's name, the driver's version and the GPU's name as the API reports them, what was asked for and whether it fell
back), filled by each backend's `info()` (`GL_VERSION`/`GL_RENDERER`; SDL_GPU's device properties) after `attach`.
Scripts read it as [`renderer()`](lua-api.md#misc) through `NativeHooks::renderer`; it is `nil` while the first load
runs, before the window opens, and in the test harness, which has no window.

**Frames.** OpenGL draws in `draw()` and swaps in `present()`. SDL_GPU can't take back a frame once it's submitted,
so its `draw()` only keeps the draw data and creates, updates and destroys the textures the frame asked for, and
`present()` records the frame (copy pass, render pass) into a command buffer and submits it with the swapchain image.
A frame's texture uploads go in a batch (`imlui.platform.gpu_texture_uploads`, `GpuTextureUploader`, one per attached
device) through one staging buffer it keeps: the batch's size rounded up to a power of two, at least 256 KiB and at
most 1 MiB (`maxStagingBytes`). A batch that fits is one command buffer with one copy pass; a larger one takes several,
each written only once the GPU is done with the one before (its fence, which is never released before it signaled: SDL
would give it to the next submission, on Vulkan while it is still in flight), and a texture larger than the buffer goes in
bands of rows. Rows are laid out as Direct3D 12 copies them without a buffer of SDL's own (256-byte rows, 512-byte
offsets). `imgui_impl_sdlgpu3` submits a command buffer for each texture, from one transfer buffer mapped with
cycling, so an app showing hundreds of new images while the GPU was busy had hundreds of command buffers and buffer
copies in flight, and that memory stayed committed for good: what upload memory a process had, Direct3D 12 on NVIDIA
keeps after it is released, so batches with transfer buffers of their own didn't help either; only a bounded buffer,
reused, does (`GpuTextureUploadsWindowTest`: 331 icons of 96 x 96 in a frame under GPU load, release build, +54 MB of
private bytes still there after they went with ImGui's backend, +24 MB batched, about the textures themselves). The
textures are the backend's kind (`ImTextureID` the `SDL_GPUTexture*`), so its shutdown destroys them. Should the
device not make a texture or take a batch, the frame isn't drawn (the backend's own catch-up in `present()` would
assert making them its way) and counts as a failed frame: three in a row are a lost device (see below). A very large
new texture uploads in 1 MiB bands, waiting for the GPU between them.

An *update* larger than 1 MiB is a video's frame (a [`StreamTexture`](#images)): a 1920 x 1080 one would be eight bands
with a wait after each, every frame. The large updates of a frame go through a second buffer instead, their size
together (at most 64 MiB, `maxLargeStagingBytes`; more goes in several submissions): one copy into it, one copy pass,
one submission. It isn't cycled either: writing it waits for its own fence, a frame old and signaled by then. It is
released when a texture larger than 1 MiB is destroyed (the video closed, or changed its size) and after 120 drawn
frames without a large update (`largeStagingIdleUpdates`: a paused video). Observed with Direct3D 12 on NVIDIA
(`GpuTextureUploadsWindowTest.AVideoPlaysAndGoes`, a debug build, 1920 x 1080): private bytes 115 MB before, 152 MB
playing (two frames in memory and the texture among it), 144 MB after the texture and the buffer were released, and the
same 152 and 144 MB for each video after that: the driver keeps what the first one took and uses it again.

OpenGL is unchanged: ImGui's backend updates a rectangle with one `glTexSubImage2D` call, whatever its size (on
OpenGL ES and WebGL from a copy without the texture's other columns). A frame drawn again before
it's shown (a resize's extra passes) only replaces the draw data. Vsync is the present mode: `VSYNC`, or `MAILBOX` (else `IMMEDIATE`) while vsync is off or paused for a
live resize, where OpenGL sets the swap interval. SDL is asked only for a change of mode: its Vulkan driver rebuilds
the swapchain on every call, Metal's waits for the GPU. Multi-viewports work on both (each secondary window gets its own
context or claim from the ImGui backend; `GpuBackend` records their frames itself, for the next paragraph's sake).

**A picture through a shader of its owner's** (`imlui.image.shader_picture`). A picture may come in planes that aren't
colors yet (a video's Y, U and V). For those a renderer can take a fragment shader in place of ImGui's, for as long as
some draw commands last. It is for imlui's own C++, not for Lua: the [video feature](#video-feature-srcimluifeaturesvideo-target-imluifeature_video)
is its only user.

- `shaderPictures()` is the renderer's part, null where there is none. `make(PictureShader, planes)` gives a
  `ShaderPicture`, or null: up to three textures of one or two channels, 8 or 16 bits each. `update(pixels)` uploads the
  planes, `begin(drawList, constants)` and `end(drawList)` go around the draw commands, whose texture is `texture()`,
  the first plane.
- Both are ImGui draw callbacks, so what is between them keeps its place in the draw order, its clip rect, its vertices
  (round corners, a turn) and its tint. The vertices are ImGui's and so is the blending; `end` is ImGui's own reset.
- **SDL_GPU** (`imlui.platform.gpu_shader_pictures`): a pipeline of this fragment shader and ImGui's vertices: its own
  vertex shader on Vulkan, the `PictureShader`'s on Direct3D 12 (`imlui.image.picture_vertex_code`), as ImGui's is
  DXBC and a pipeline is of one kind. ImGui tells a callback the device alone, not what it records into, so `GpuBackend` says it before each draw
  (`recordsInto`). That is why it draws the secondary windows itself: `ImGui_ImplSDLGPU3_RenderWindow` keeps its render
  pass to itself.
- **OpenGL** (`imlui.platform.opengl_shader_pictures`): a program with a vertex shader of its own, as ImGui doesn't give
  its own out.
- **16 bits a channel** are a texture's own where the device has such textures. OpenGL ES 3.0 has none that filter, and
  a phone's Vulkan needn't have any: there the samples go up as half floats, which filter on every device
  (`toHalfFloats`, on the main thread as the picture is uploaded). Up to 11 bits they are exact, so a video's 10 are.
- **Where there is none**, the owner converts on the CPU into a `StreamTexture`: a terminal, a test without a window,
  Metal (the shader isn't compiled for it), a browser (which gives a video's picture in RGB already).
- **The shaders are compiled ahead**, and the owner has them: SPIR-V for Vulkan, DXIL for Direct3D 12, GLSL for OpenGL,
  made from one source in Slang, each compressed with zstd until a renderer needs it
  ([how they are made](development.md#shaders)). No program has a shader compiler for them.
- They go with the device. `alive()` is false after a loss, and the owner, which keeps the pixels, makes another.

**A lost device.** A driver update, a GPU reset or an unplugged GPU takes the device away under a running app; Android may
take the GL context, and a browser the WebGL one. The window then starts its renderer again, between frames:

1. *Noticing it.* SDL_GPU has no call that tells, and neither SDL nor ImGui's backend survives drawing on a lost device.
   `GpuBackend::lost()` therefore asks a fence that was signaled long ago: removing a Direct3D 12 device resets its fences.
   It is asked before everything that draws. Three frames in a row that can't be submitted are a lost device too. With
   OpenGL, SDL sends `SDL_EVENT_RENDER_DEVICE_RESET` on Android, and `imlui.platform.web_page` passes the canvas's events on.
   SDL (3.4.20, `android_egl_context_restore`) sends it at every return of the app for a window without a GL context
   too: `SdlWindow` ignores it for one, as it says nothing of an SDL_GPU device. Fixed upstream in SDL's commit
   `5e2f8adce9` (in the 3.5.2 preview); the workaround stays while imlui vendors SDL 3.4 ([roadmap](roadmap.md#next)).
   A minimized window, or a phone's app whose surface is gone while it is in the background, is none of these.
2. *Starting again.* `RenderBackend::restart()` makes a new device or context (the same API) and ImGui's backends for it.
   ImGui uploads the fonts again, and makes the secondary windows again. The window's reset callback has the Engine clear
   the `ImageCache` (the images' pixels were only on the GPU), so they are decoded again. A field being edited keeps its
   on-screen keyboard or IME (`installTextInput` has ImGui tell the new backend of it).
3. *Trying again.* The first try is at once, the next ones after pauses of 0.25 s up to 4 s (`Window::recoveryPause`).
   `Window::background()` is true meanwhile, so the app renders nothing. After `Window::maxRecoveries` tries the window logs
   an error and closes: `onQuit` runs and the storage is saved. A renderer that isn't lost for
   10 s (an idle app's too), or until the app goes to the background, starts the count again.
   Input during a pause is dropped, and what was held down before it is let go, as when the app loses the focus.

In a browser the app waits for its context for as long as the page is open, and the page shows "Reload the page" after
three seconds (`Module.onGraphicsLost`). `native.injectDeviceLoss` simulates a loss.

What this doesn't cover: a Direct3D 12 device removed in the fraction of a millisecond while a frame's commands are recorded
still ends the app inside SDL. Desktop OpenGL only tells that its context is lost when the context was made for it (a robust
one), which imlui's isn't, so there it goes unnoticed.

### Windows without a title bar

`ApplicationWindow { titleBar = false }` ([Elements](elements.md#applicationwindow)) is read with the `renderer`, before
the window opens, and `Window::setTitleBar(false)` makes `Window::open` create it with `SDL_WINDOW_BORDERLESS` on top of
`SDL_WINDOW_RESIZABLE`. On Windows, SDL gives such a window its "borderless windowed" style, which keeps `WS_CAPTION`,
`WS_THICKFRAME` and `WS_MAXIMIZEBOX`, and answers `WM_NCCALCSIZE` with no non-client area: the OS still snaps, maximizes, minimizes and animates it like a framed window, and the app's frame fills
it. DWM draws neither shadow nor rounded corners for a window with no frame, so `open` (`styleBorderless` in
`src/imlui/features/gui/sdl_window.cppm`, the module that already holds the DWM title bar colors; all of it under `_WIN32`) extends the
DWM frame 1px into the client area (`DwmExtendFrameIntoClientArea`, which brings the shadow back; the app draws over
that pixel) and asks for `DWMWA_WINDOW_CORNER_PREFERENCE = DWMWCP_ROUND` (Windows 11; earlier versions fail the call).
Maximized, Windows sizes a window with a resizable frame to the work area plus its invisible frame on every side
(about 8px), and SDL's answer gave all of it to the client area: the app drew past the screen's edges and over the
taskbar, which then took no clicks where the window covered it. And after a restore, Windows maximized it again over
the whole monitor grown by the frame (SDL answers `WM_GETMINMAXINFO` with the screen's size): -7, -7 to 1927, 1087,
the taskbar covered. So `styleBorderless` also subclasses the window (`SetWindowSubclass`, `borderlessProc`),
answering these messages after SDL: `WM_WINDOWPOSCHANGING` places a maximized window on its monitor's work area (the
screen less the taskbar), and `WM_NCCALCSIZE` makes that its client area, as a framed window's is (measured over four
maximizes and restores: the client area 1920 x 1032 at 0, 0 on a 1920 x 1080 monitor with a 48px taskbar each time;
the first maximize keeps Windows' own rect around it, the work area grown by the invisible frame, as for any maximized
window). With an auto-hiding taskbar the work area is the whole monitor, so a pixel
is left free on the taskbar's edge (`SHAppBarMessage(ABM_GETAUTOHIDEBAREX)`), where the mouse brings it out.
SDL sets the styles again whenever the window's state changes, and by then ImGui's backend has turned the borderless
windowed style off (the hint `SDL_BORDERLESS_WINDOWED_STYLE`, read for every window; ImGui wants its own viewports'
windows without it): after a minimize the window had no `WS_CAPTION` and `WS_SYSMENU`. `WM_STYLECHANGING` keeps both.
None touches the renderer, so OpenGL and SDL_GPU (Direct3D 12) both work.

**The hit test.** What moves and resizes the window is `SDL_SetWindowHitTest`: on every pointer move over the window
Windows asks `WM_NCHITTEST`, SDL calls the callback, and its answer (`HTCAPTION`, `HTLEFT`, ..., `HTCLIENT`) makes the
OS do the rest, with its own drag, snap and double-click maximize. The callback runs inside the event pump, also inside
the OS's modal move and size loops, between frames: it can't run ImGui or Lua. So it answers from what the last frame
left, through a pure function, `platform::windowHitTest(x, y, width, height, maximized, border, HitAreas)`
(`imlui.platform.window_hit`, tested without a window):

1. Not maximized, a band `border` wide along each edge resizes (6dp times the content scale; the corners take twice the
   band along each side).
2. A point in a drag area resizes nothing and drags only **at the probe**: where the last frame knew the pointer
   (within a pixel), and only when nothing took the pointer there.
3. Anything else is the app's (`Normal`).

The drag areas are the rects of the elements with `windowDrag = true` and of every `TitleBar`, noted while they render
(`window_drag::note`, from `Renderer::renderElement` after the element's group, clipped to its window) and published
when the frame's tree and overlays are done (`window_drag::publish`, in `Engine::renderPass`, and by the test harness),
with the **probe**: the pointer's position on that frame and whether something took it, an item ImGui reports hovered
(`HoveredId`: a `Button`, a `TextField`, a caption button, a disabled control too), an item held by the pointer, or a
window over the area (a popup, a menu, a later window: the hovered window isn't the area's or a child window inside it).
The renderer doesn't know where the controls inside an area are, and needn't: the OS asks about the point the pointer
is at, and that point's frame is rendered by the time the press comes. A pointer move to a new point gets `Normal`
first, so it reaches the app as a pointer move, the frame it starts probes that point, and the next question there (the
press) gets the drag. A press in the same frame as the move (faster than a frame) reaches the app instead. The frame
that gets it knows whether something took it: when nothing did, `publish` keeps the press (`window_drag::takePress`) and
the Engine hands it to the OS after the frame (`Window::dragFromPress`: a posted `WM_NCLBUTTONDOWN` on `HTCAPTION` at the
pressed point, while the button is still down; Windows only), so the window moves all the same. A frame that doesn't know the pointer keeps the last probe: once the OS takes the pointer into a caption
drag, or the pointer leaves the client area for the caption (`WM_MOUSELEAVE`, which ImGui sees as the mouse leaving),
the question is still about the point it stopped at. A frame drawn again before it is shown (a resize's extra passes)
publishes again, the same areas. Each publish replaces the last: an element that stops rendering is no drag area on the
next frame (the store is `windowDrag.areas`, drained every frame).

**The controls.** `imlui.ui.window_controls` holds the window's state as the frame began (`WindowState`: `maximized`,
`fullscreen`, `normalWidth`/`normalHeight`, `focused`, `titleBar`; the Engine sets it at the start of every pass,
the normal size from `Window::scaledSize()` on the passes where the window is neither maximized, minimized nor
fullscreen) and the actions
(`requestWindowAction`: `Minimize`, `Maximize`, `Restore`, `EnterFullscreen`, `ExitFullscreen`, `Close`). Each
action but `Close` is noted as a request (`WindowRequests`: the state the window is to have after the frame, the last
request of each kind winning), which `requestedMaximized()` / `requestedFullscreen()` read before the state, and which
the Engine takes after the frame (`takeWindowRequests`). Without a handler (no host) nothing is noted. Fullscreen
(`Window::setFullscreen`) is a borderless window over the monitor, no mode change: on Windows one that
`imlui.platform.windowed_fullscreen` makes, of which SDL knows only the size, elsewhere SDL's desktop fullscreen. While
in it the hit test answers `Normal` everywhere: no edges to resize by and no drag areas. The Engine's handler closes at
once (the OS close's path: `Window::requestClose`) and applies the requests after the frame (`applyPendingWindowAction`,
next to the pending window size), from what the window is then: a maximize and a restore in one frame do nothing. So a
click doesn't resize the window under its own frame. The TitleBar's caption buttons and the
[`window` object](#the-window-object) both go through it. A maximize, restore or focus change is a window event, which
renders a frame, so the bindings that read the state follow a double click on the caption or Win+Up as well as a button.

#### The `window` object

`ui.window` is `luaui::WindowObject` (`imlui.lua.window_object`), a C++ singleton of imlui's own: the Engine (and the
test harness) owns one and registers it with `TypeRegistry::registerOwnSingleton("window", ...)`. That is a singleton
like an app's (the same boxes, properties, methods, `on<Name>Changed` signals, `connect`, the read-only and unknown-name
errors), with no global: `install` puts it in `require("imlui.types").own`, where the DSL's `frame` part takes it into
`ui`. So the scripts' lookup ([Names](lua-api.md#names)) finds it as one of imlui's names, after the app's globals: an
app's own singleton `window` hides it for the bare name, and an app's registration under that name doesn't replace it.
It is left out of `singletonTypes()` (the generated definitions); the prelude's definitions declare it (`AppWindow`).

Its properties go through the hooks of the host's `imlui.native` (`NativeHooks::zoom` / `setZoom`, `setWindowSize` /
`pendingWindowSize`, which `HostSettings` keeps, so a failed reload undoes them) and through `window_controls` for the
rest. A write is pending until the host applies it after the frame (the zoom at the start of the next), and reads back
until then. `width`/`height` are the layout's dp (`windowSizeDp()`, the main viewport over `dpiScale()`); the Engine
converts a pending size at the zoom the next frame has (`applyPendingWindowSize`: dp × that zoom, through
`Window::setScaledSize`). At the start of every render pass, after the window's state, the zoom and ImGui's new frame,
the host calls `WindowObject::frameBegan()`: it compares each property with the last pass's and `notify`s the ones that
changed, which calls `on<Name>Changed(value)` and its listeners. Nothing runs between frames.

**Remembering the window.** With `ApplicationWindow { persist = true }` the Engine keeps that state between runs
(`imlui.app.window_memory`). When the script first loads (`reloadNow`, once the load's storage knows the app; not on a
reload), `WindowMemory::restore` reads `imlui-window.lua` from the app's storage folder, and the Engine applies it as
the root's own props would be: the normal size through `setScaledSize` and `keepInWorkArea` (the window is still
hidden), maximized and fullscreen for `openWindow` to apply when it shows, the zoom as a pending zoom. Each pass that
isn't minimized hands `WindowState`'s values and the zoom to `WindowMemory::note`, which saves 1 s after the last
change (a main timer, so an idle app renders nothing for it); `runQuitCallbacks` saves what is left, and its `SaveHook`
does in the background. A window that doesn't change writes nothing. The position isn't kept: the window is centered
as without it. The terminal backend (`Backend::characters`) leaves it off.

What SDL's hit test can't do: Windows 11's **snap layouts** flyout shows when the pointer rests on a window's maximize
button, which Windows knows by `WM_NCHITTEST` answering `HTMAXBUTTON`; SDL's results have no such value, so the
TitleBar's maximize button is the app's own and shows no flyout (Win+Z still opens it; not planned,
see the [roadmap](roadmap.md#kept-as-designed)).

### Toasts on Windows

`imlui.features.notifications.platform` (the [notifications feature](#optional-features)) shows a notification on
Windows as a WinRT toast (`src/imlui/features/notifications/platform/windows.cpp`: the SDK's ABI headers through raw
COM, no C++/WinRT; the feature links `runtimeobject`). An app that isn't packaged has no
AppUserModelID of its own, so `initialize` registers one, the app's `id`, under
`HKCU\Software\Classes\AppUserModelId\<id>`: `DisplayName` (the name the toast and Settings > Notifications show) and
`IconUri`, the app's icon written as `notification-icon.png` into its storage folder (without an icon the value is
removed and Windows shows a generic one). Both are rewritten only when they changed. The process's own AUMID
(`SetCurrentProcessExplicitAppUserModelID`) is not set: the notifier made with `CreateToastNotifierWithId` shows under
the registered id without it, and setting it would move the app's taskbar button into a group of that id, apart from a
pinned shortcut that doesn't carry it. COM: by the time the window is open SDL has made the main thread a
single-threaded apartment; `RoInitialize` then returns `S_FALSE`, a reference `shutdown` gives back, and
`RPC_E_CHANGED_MODE` (a multithreaded thread) is used as it is, without one.

Every toast is ToastGeneric XML (the title and the text, escaped) with the tag as its `Tag` (a hash when longer than
Windows' 64 characters) and `imlui` as its `Group`, so the same tag replaces it and `cancel` removes it from the
notification center (`RemoveGroupedTagWithId`). `availability()` is the notifier's `Setting`: `Blocked` when the user,
a group policy or the app's entry in Settings turned toasts off, and then `show` returns false (an id that has never
shown a toast has no setting yet, `ERROR_NOT_FOUND`, and counts as `Available`). A shown toast stays in
the notification center after its popup times out and after `shutdown`. A tap comes from the toast's `Activated`
event, through an agile handler called on a thread of Windows' pool (the handlers of the last 32 toasts are kept,
`notifications.toasts`; a tapped, cancelled or replaced toast drops its own). A new process has no handler on the
toasts an earlier run showed, so their taps are never reported, and as no COM activator is registered, clicking one
in the notification center does nothing (it doesn't start the app either).

### Docking

Docking is the optional `docking` [feature](#optional-features) (`src/imlui/features/docking/`: `DockSpace`, the
named areas and layouts, the dock look's pass, a Window's docking and the dock looks). ImGui's docking code stays in
every program (it is compiled into `imgui.cpp`); the feature holds imlui's part of it. ImGui's docking (the docking
branch's `ImGuiConfigFlags_DockingEnable`) is off unless the root asks for it: `ApplicationWindow { docking = true }`,
read at every load like `viewports` and applied by `platform::Window` at the next `beginFrame`; without the feature
linked that is an error naming the feature, and docking stays off. Then [`Window`](elements.md#window)s dock onto each other and into
[`DockSpace`](elements.md#dockspace)s. imlui's own top-level windows (the `ApplicationWindow`, the error overlay, the
modal drawer, the snackbars) are `NoDocking`.

- **Names.** A DockSpace's `name` and its `layout`'s area names share one app-wide name space (`imlui.features.docking.docking`).
  The dock space's ImGui ID is hashed from its name alone, not the ID stack. Every frame it renders, a DockSpace
  publishes its names with their dock nodes (its name: the central node); `Window { dock }` looks them up.
  The nodes' IDs don't stay with the areas (a split one's is both halves', a merge ends both areas' and leaves the
  parent's, a new node takes the first free one), so after each `ImGui::DockSpace()` that finds the tree or a window's
  node changed, `followAreas` moves the names, the places and the closed windows' `DockId` along: to the leaf the
  area's windows are in now (the one whose windows were there first, when two areas became one), the central node for
  the central area, else the nearest node it was a part of. An area whose windows all left gets node 0, the central
  one. When a DockSpace dies or takes another name, its nodes and their host window go at the start of the next frames
  (`collectSpaces`), unless another DockSpace has the name by then.
- **Layout.** On its first render (an element made by a reload too) and after `resetLayout()`, a DockSpace builds its
  `layout` with ImGui's DockBuilder: `DockBuilderAddNode` (which removes the old node and undocks its windows; `undockClosed`
  does the closed ones first, which ImGui leaves the node's ID, one it gives out again),
  `DockBuilderSetNodeSize`, one `DockBuilderSplitNode` per split, `DockBuilderFinish`. Each build has a new
  *generation*.
- **Docking a Window.** `Window` is the core's and doesn't import the feature: it asks a `WindowDock`
  (`imlui.ui.window_docking`) for the node to dock into before its `Begin`, for the pane it lies on when docked and to
  install the look; each Window makes its own from a factory the feature sets when it registers its types
  (`imlui.features.docking.window_dock`), and has none without the feature (its `dock` is then warned about once). A
  `Window` with `dock` calls `SetNextWindowDockID` when its area's generation isn't the one it
  last docked at, so it docks once per build and the user may move it afterwards. On that frame it sets no position
  (ImGui undocks a window whose position is set). ImGui undocks a window submitted before its dock space's host
  window, so a `Window` whose DockSpace hasn't rendered yet in the frame (an area found from the last frame only)
  isn't docked; on the next frame, if the DockSpace did render after it, that is reported (the DockSpace must come
  first in the tree), and if it didn't render at all (hidden, culled at the edge of the view) the window just floated.
  A docked window docking elsewhere is taken out of its area first (`docking::leaveArea`): ImGui's own move, inside
  `Begin`, merges an area it leaves empty into its sibling and deletes it, and the root keeps the deleted node as its
  central node until the next `NewFrame`, which docking the window then reads (a use after free; the merge may delete
  the target area too, the one beside: its names then stand for the parent, where the window docks). Before each `Window`'s `Begin`, `imgui::repairDockRoots()`
  points every dock root back at live nodes, for a window that left an area earlier in the frame.
- **Small dock spaces.** ImGui gives the areas of a dock space (or of a share of one) smaller than its separators no
  size, and asserts on it when a window shows in one or the splitter beside them is dragged. `repairDockRoots()` gives
  every split at least a pixel, and holds a splitter (`NoResizeX` / `NoResizeY`) while areas split along its axis
  beside it are squeezed to nothing. Areas with a size are left as they are.
- **Size.** A docked window (`IsWindowDocked`, kept from its last frame) gets no auto-resize and lays its content out
  in its region, like a sized window.
- **Saving.** There is no `imgui.ini` (`IniFilename` is null, and imlui's windows are `NoSavedSettings`): ImGui saves
  nothing, and each start builds `layout` again unless the app saves the arrangement itself, from Lua.
  `DockSpace:saveLayout()` walks the dock node tree into imlui's own form, the `layout` prop's extended with each
  area's windows (`imlui.features.docking.dock_layout`: `{ area, windows, selected }` leaves, a root `floating` list), rather than
  ImGui's ini section: that keys windows and nodes by ImGui IDs (hashes of scope paths, not names an app can read or
  keep stable across versions), stores nothing for `NoSavedSettings` windows, and isn't the form `layout` takes.
  A split with a side nothing is left in (`isLeftover`: ImGui keeps the area of windows that closed) is written as the
  other side alone. Each split is written so the central node stays in `second`, the side `DockBuilderSplitNode` gives it, and its ratio
  is the first child's share of the size less the separator, as the build divides it (while one of the two is hidden,
  its windows closed, the share both get when it shows again, from their `SizeRef`). Windows are named by their
  `layoutName`, else their `title`: every `Window` names itself to `imlui.features.docking.docking` while it lives (`nameWindow`:
  that name, its ImGui window ID, its `dock`; a `layoutName` another window named itself by on the same frame is refused and reported; one that didn't, closed or dropped from the tree and not collected yet, loses it to the new window), and the walk lists the named windows whose `DockId` is a leaf (closed ones keep theirs), ordered by the
  leaf's tab bar, then those the last build placed there that haven't shown since (`Place::shown`: closed so far, their
  names not known yet). A named one closed since before the build is listed where it will dock (`nodeOf`: its place, else
  its `dock`). The text form (`saveLayoutText`) is the same value as a Lua table constructor, read back by a
  parser of literals (no Lua runs). `loadLayout` builds it like `layout`, and the leaves' windows become *places*:
  the DockSpace publishes them by name each frame like its areas (`place`), and a `Window` docks at its place once
  per generation before its `dock`; the tabs are ordered and the selected one chosen on the frames after the build,
  once ImGui has made them. `layout` area names the loaded layout lacks are published at node 0, which `find` resolves
  to the central node. `onLayoutChanged` compares the text each frame with the last one told; a change waits for the
  left mouse button to be up, and a build or a resize of the DockSpace only re-baselines it. So does what the script
  does to the `Window`s: for three frames after one came, went, opened, closed or got another name or `dock`
  (`followScript`), a difference is the user's only when the windows that were left alone are arranged differently, or
  the user moved a border, pressed a tab or closed a window in those frames (`onlyTheScripts`). The frames all this takes
  after a build, a resize, a script's change or a focus are counted down, and the DockSpace asks for the next one (`requestFrame`) until
  they are over.
- **Look.** ImGui lays the areas out, moves the splitters and handles the tabs (clicks, drags, reordering,
  undocking, the drop preview); the look is the skin's dock look (`docking::DockLook`: `chrome`, `tab`,
  `floatingFrame`, a feature look; see [Theming](theming.md#docking)), drawn by `imlui.features.docking.dock_chrome`. ImGui's own drawing of a dock host is made
  transparent: `hostColors` (the tab bar row's `TitleBg*`, the splitters' `Border`, `ResizeGripHovered`/`Active` and
  the `WindowBg` under them, the tab bar's line, `DockingEmptyBg`, `NavCursor`, a close button's `ButtonHovered`/
  `Active`; `TabBarBorderSize` 0) are pushed transparent around `ImGui::DockSpace()`, and swapped into the style
  between the `NewFramePre` and `NewFramePost` context hooks, where ImGui updates the floating groups; each docked
  window's tab colors (the `DockStyle` ImGui keeps per window and applies to its tab on the next frame) are set
  transparent; a docked `Window` pushes a transparent `WindowBg` (docked when `SetNextWindowDockID` docks it now or
  its ImGui window has a `DockNode` before its `Begin`: NewFrame docked or undocked it already) and transparent
  `Button*` (ImGui's triangle in the corner of a hidden tab bar). The pass is an `EndFramePre` context hook, so it
  sees every dock tree of the frame, a DockSpace's or a floating group's, after everything was submitted: for each
  visible root node it draws into the host window's draw list, which ImGui keeps split in two channels until it
  renders: into the background channel a floating group's background (a DockSpace's, when the skin's `dockSpace` is set) and each visible leaf's pane (marking the
  node's background drawn, so ImGui adds none at the end of the frame), into the foreground one a floating group's
  frame, each tab bar's divider, its tabs (`DockLook::tab`, from the tab bar's `Tabs`, `BarRect`, `ScrollingAnim`,
  `VisibleTabContentsId`, and the hovered, active and nav IDs, the close button's ID being ImGui's `#CLOSE` seeded with the
  window's) and the selected tab's indicator (its ends animated relative to the tab bar, so it slides between tabs),
  and a hovered (after ImGui's 0.04 s) or dragged splitter's handle (the splitter's ID is ImGui's: `##Splitter`
  under `PushID(node->ID)` in the host window, whose ID stack is its own ID). A tab is drawn only when its window's
  `DockStyle` was transparent on this frame (the pass keeps the windows it hid on the last one): a window docked by a
  drag on this frame shows ImGui's tab for that frame, and the windows of a floating group being dragged keep their
  colors, which ImGui's docking preview draws their tabs with. Cost: a walk of the dock nodes and a few draw calls
  per area each frame.
- **Whole cells.** ImGui shares a split's room by ratio, to the pixel. For a look with a `cell` (the terminal's), a
  `CellFit` around the update of a dock tree works out the same shares, rounds them to whole cells and gives ImGui those
  (`SizeRef`), then puts the old ones back: so the areas don't drift while the terminal is resized step by step, nor
  does a saved layout. A splitter the user moves keeps what ImGui made of it, whole cells already.
- **The keyboard.** A window moved to another area (`DockSpace:moveWindow()`) waits for the next frame's `NewFramePre`
  hook, which undocks it and queues ImGui's dock request before ImGui works off its requests: it never shows floating.
  The same hook brings a window that was dragged out of its area, and is smaller than it, back under the mouse, as ImGui
  docks a window only while it is held by its title bar.
- **Persisting.** `DockSpace { persist = name }` keeps the text form in the app's storage (`imlui.storage`, the
  Lua state's `Storage`, `luaui::storageOf`): before its first build the DockSpace reads it and, when it parses
  without errors, builds it instead of `layout` (a `loadLayout` before the first frame wins); a missing file is
  `layout`, and an unreadable or malformed one is a `log::warn`, not a script error (the file is the app's, not the
  script). It writes the text before each `onLayoutChanged`, and once a `loadLayout` build has settled; `resetLayout`
  deletes the file on the next frame (where the storage is known). A `persist` name the storage refuses (no
  `ApplicationWindow { app }`) is reported once per reason.

### Lua memory

`lua::newstate()` gives each state its own memory pool (`class Pool` in `src/wrap/lua.cppm`). Small blocks come
from size-class free lists in 64 KiB chunks, which come from the OS (`VirtualAlloc` on Windows, `mmap` elsewhere) and
go back to it when a trim finds them empty (`VirtualFree`'s decommit, `madvise(MADV_DONTNEED)`). Larger ones go to the
C heap.

- **The collector is incremental, tuned: pause 130, step multiplier 400** (`tuneCollector` in `src/wrap/lua.cppm`,
  for every `lua::newstate()` state: the Engine's, the headless harness's, the tests'). A cycle starts when the heap
  reaches 1.3 times what the last one left, and does 4 units of work per word allocated, so it ends before the heap
  grew much past that. A UI makes garbage on every frame (binding values, the subtrees an `If`/`Loader`/delegate
  rebuilds, popups made again), and a dead element's box keeps its table for one more cycle (it is finalized first),
  so each cycle leaves some behind: with Lua's own pause (250) the heap grew from cycle to cycle without end (and with
  a pause of 200), at 130 it levels off at about twice the live heap. *Why not generational* (Lua 5.5's, which imlui
  used before): it kept the heap low only while few elements lived; with thousands alive it grew (a `Loader`
  rebuilding 60 `Text`s a frame beside 10 000 live elements: a 210 MB Lua heap around a 20 MB live one, still there
  after the load stopped; with 100 000 alive, 750 MB → 1 GB in 30 000 frames), and each return from a major collection
  to minor ones swept the whole heap in one go: frames of 100 to 400 ms. Measured over 100 000 frames each (release,
  `ListView` of 100 000 card rows scrolled 3 rows a frame, and that `Loader`, beside 10 and 10 000 other live
  elements): the heap stays in the same band in every 10 000-frame window (fling 13.6-18.0 MB, `Loader` 11.4-14.4 MB
  at 10 000; 0.7-4 MB at 10), the longest frame 1.8 to 7.5 ms (generational: 18 to 317 ms), 100 000 live elements
  138 MB level, longest 25 to 49 ms. Pause 120 and 140, step multiplier 300 and 500 level off too. *What it costs:*
  more collector work for each byte a frame allocates while a large heap lives: building a 100 000-row Lua list
  (`imlui_bench luarows`) 52 → 63 ms, `modelsparse`'s first frame 169 → 286 ms and its steady frame 0.37 → 0.61 ms,
  the `Loader` page's p99 frame 0.65 → 1.32 ms (its mean 0.216 → 0.222 ms); the other bench scenes (builds, first,
  steady and idle frames) and `drop`'s peaks are unchanged. A script may still switch
  (`collectgarbage("generational")`). A state with an allocator of its own (`lua::newstate(allocator, ud)`: the
  resource manifest's sandbox) keeps Lua's default collector; it has `newstate()`'s panic and warning functions
  (`imlui_lua_newstate`: warnings off until `warn("@on")`).

- `lua::trimMemory(state, options)` returns empty chunks to the OS when a lot of memory is free
  (`lua::TrimOptions`). The Engine calls it at the start of every rendered frame, outside every Lua call.
- An element's C++ instance lives in its `__native` userdata, constructed in place (`TypeInfo::Factory`: the
  type's size, alignment and a placement constructor; destroyed in place by the userdata's `__gc`), so it is Lua
  memory too: one allocation per element, from the pool for most types, and counted by the collector. Under ASan the
  destroyed instance's bytes are poisoned until Lua frees the userdata (`lua::poisonUserdata`).
- The C heap (ImGui, layout caches, what instances allocate themselves) is left alone.
- A `Repeater` call that builds 64 delegates or more pauses the collector from the 64th on, until it returns: nearly
  everything it allocates stays alive, and the collector's steps meanwhile would traverse the new elements again
  each time the heap grew. So does `ui.__load` (an app's main script) from the 64th element its script builds. The
  pause ends early once the heap has doubled (and grown by 256 MiB) since it began, checked every 128 delegates (or
  elements) (`beginBulk` in `src/resources/imlui/_dsl/elements.lua`).
- An element's `Box` (the userdata's header before the instance, `src/imlui/types/instance_box.cppm`) keeps only what
  every element needs: what only a singleton's box holds (its owning defaults pointer, its life handle and
  registration flag) is out of line (`Box::SingletonLife`), the defaults are a plain pointer (the `TypeInfo` keeps
  them), and the layout memo is packed: 216 bytes instead of 272.

So leaving a large page gives most of its memory back. When a phone's OS warns that memory runs low, the Engine also
runs a full collection and a forced trim ([App lifecycle](#app-lifecycle)). (Details on chunks, slabs and
thresholds: `src/wrap/lua.cppm`.)

### Memory diagnostics

Every cache and per-ID or per-element store registers with the **cache registry** (`imlui.diag.cache_registry`): a
name, its `Bound` (owned by its element, owned by the script, LRU with a cap, age, a cap, a byte budget, swept when it
doubled, one entry per configuration in use, drained) and a function that tells its size. A store that lives as long
as the program registers from its module's private fragment (`const bool registered = diag::registerCache(...)`:
modules initialize what they import first); one an object owns (`ImageCache`, `Renderer`) keeps a
`diag::CacheRegistration`, which unregisters it with the object. The Lua tables the C++ side keeps in the registry
(`imlui.anchors`, `imlui.parents`, the `LuaFunction` tables) register with `registerLuaTable`, the DSL's own tables
(timers, watchers, connections, tasks, scopes, ...) through `ui.__memory()` as `lua.dsl.<name>`. A size function
changes nothing (it reads, never sweeps).

`imlui.diag.memory_stats` reads them all in one call: `memoryStats(state)` (C++) and `native.memoryStats()` (Lua) give
the process's private bytes, private working set and heap bytes (allocated in every heap), ImGui's windows, tables, tab bars, state storage, popups,
textures and fonts, the live elements and `ScriptObject`s, the Lua heap and live registry references (`lua::liveRefs`:
not the slots `luaL_unref` freed, which Lua 5.5 keeps as a free list of integers), the image caches and every
registered store with its size and bound. Each call walks ImGui's windows, the Lua registry and the stores in
Lua, so it is for a few calls a second.

In dev builds (`EngineConfig::memoryDiagnostics`) the Engine draws the **memory overlay** (`imlui.diag.memory_overlay`)
after the tree: Ctrl+Shift+M toggles a plain ImGui window graphing the key counters over the last minute and listing
every registered store with its bound. It is no element and takes no layout space; closed, it asks for no frame;
open, it samples four times a second and asks for those frames. **Leak warnings** (`imlui.diag.memory_watch`) look at
the stats every few seconds, on frames the app renders anyway, and log `possible leak: ...` once per counter (again when
it doubled): thousands of ImGui windows or tables, tens of thousands of state storage entries, a store over twice its
hard bound, live elements that grew at every sample for five minutes. The leak suite samples every registered store
and fails a scenario where one is over its hard bound ([Development](development.md#the-leak-suite)).

## Property resolution

`luaui::Node` wraps an element table on the Lua stack. Every prop read (`n.string("text")`, `n.number("value")`,
`n.boolean("enabled", true)`, ...) **resolves** the raw field:

| Raw value | Read | Write-back (`Node::set`, when a widget changes it) |
|---|---|---|
| plain value, `text = "Hi"` | the value | stored on the element (`self.text = ...`) |
| function, `text = function(self) ... end` | called as `fn(self)` on **every read**, every frame (a *binding*) | **ignored**: the binding owns the value, so the widget snaps back to what the function returns |
| `bind(t, "k")` | `t.k` | `t.k = v` |
| `bind(getter, setter)` | `getter()` | `setter(v)` |

Bindings are evaluated every rendered frame, so a UI that reads a `state{}` inside a function always shows current
data. No dependency tracking is needed. `watch()` is only for side effects. State changed by input handlers or timers
shows up because those render a frame anyway. Only a binding whose value changes by itself (for example from
`time()`) needs `requestFrame()`.

**Cost.** Within one frame, a binding runs once per element, not once per layout pass. The sync and the
`visible`/size reads share one result until Lua code that may change tables runs (`luaui::changes()`, see
`imlui.types.property_sync` and `imlui.types.props`). Elements that are culled ([Culling](#culling)) aren't synced, so their
bindings don't run. Measured with `imlui_bench` (Release, 2026-11-29): a binding adds about 0.25 µs per rendered
frame to its element, on top of about 0.85 µs to render a `Text`. A grid of 800 visible cells with four bindings each
renders in about 1.6 ms, against 0.7 ms with plain values. Dependency tracking would save only the binding part, and
only for `state{}` reads, so the model stays as it is. Keep expensive work (sorting, filtering a big list) out of
bindings.

A bind object is recognized by a raw `__bind` field, and its fields are read raw. So a value with an `__index`
metamethod (a proxy, an object) is a plain value. The element's own fields are read raw when its metatable is the
one shared by its type (see [Element ids and parent links](#element-ids-and-parent-links)). An element with a
metatable of its own is read through its `__index`.

Type coercion: numbers read as strings are converted. Other values convert like `tostring()`. A `__tostring` that
raises is reported and reads as `""`. Colors accept a role name, `role/alpha`, hex, or `{r, g, b, a}` (see
[Theming](theming.md#color-specs)). A positional string is the element's default property: `Button { "OK" }` is the
same as `Button { text = "OK" }` ([Elements](elements.md)).

### How the common props work

What the renderer does for the [common props](elements.md#common-props) every element takes, and what they cost.

**Visual props** (`opacity`, `offsetX`/`offsetY`, `scale`/`scaleX`/`scaleY`). The renderer rewrites the vertices an
element drew after it drew them (`imlui.runtime.draw_transform`). Unset, they cost nothing per frame: the element's
sync, which checks the table's stamp anyway, tells which of them (and of `enter` and `exit`) the table holds, so the
others aren't looked up, and nothing is done to the drawing. An element with a metatable of its own (made from a
prototype, whose `__index` may answer them) reads all of them, six raw lookups a frame. `opacity = 1` with no offset
or scale costs no draw-list work either. A moved element's clip rects move with it, so its drawing needs draw commands of
its own; when none of those clip rects cuts anything, they join the command before them, so many small moving
elements take one draw call.

**Presses** (`pressed`, a common `onClicked`; the rules a script sees are in
[Presses and clicks](elements.md#presses-and-clicks)). After an element's group, the renderer adds an item over its
rect that takes no layout space (its *press item*, `PointerProps::trackPress`, `imlui.ui.pointer_props`) and runs
ImGui's button logic on it. ImGui gives the pointer to the first item hovered in a frame, and to none while another is
active, and everything inside the element was submitted before its press item, so whatever inside is hovered or active
keeps the pointer. The press item's hover test sees the child windows the element rendered (a `Card`'s) as its own
window, but not a later `Box` layer drawn over it.

**Pointer props' cost.** An element without `pressed`, `onPressedChanged`, `onClicked` (or `hovered`,
`onHoveredChanged`) looks none of them up: its sync tells by the table's stamp that it holds none (like the visual
props; a table with a metatable of its own reads them, five raw lookups). On the frame a press starts, every visual
element makes one C++ test (did an item inside its group just activate), so the innermost one is found. An `onClicked`
on a type that declares its own (a `Button`) doesn't count: the type registry leaves it out of the keys it keeps
(`TypeInfo::declaresOnClicked`, a flag), so such an element looks nothing up either.

**Drag and drop** (`dragValue`, `onDropped` and theirs; the rules a script sees are in
[Drag and drop](elements.md#drag-and-drop)). `DragDrop` (`imlui.ui.drag_drop`), kept by the renderer, runs both kinds:

1. A source gets a press item like an element with `pressed`. While the press under way is its own
   (`PointerProps::holds`), `track()` checks whether the pointer moved far enough, or a finger held long enough. A scroll
   view that takes a finger's drag clears ImGui's active item, so the press isn't the source's any more; a drag that
   starts claims the press (`touch::claimPress`), so no view takes it after that.
2. From then on the drag holds ImGui's active item (nothing else hovers or clicks) and the Escape key (`SetKeyOwner`,
   locked). It needs the source no more: the element, its value and its preview are in the Lua registry. A new Lua state
   has no such entry, which is how a hot reload ends a drag.
3. At the root's render, `beginFrame()` finds the pointer and the window under it, and scrolls a view whose edge it is
   near. What another program drags comes the same way: SDL's drop events (`imlui.platform.drop_events`) or
   `native.injectDrop` set `imlui.input.drop_input`, read once a frame. ImGui gets no mouse events meanwhile, so the
   window is looked up by the position.
4. Each target decides as its render ends, after everything inside it: the first that has the pointer in its rect and
   accepts takes it. A child window the target rendered counts as its own; a later `Box` layer or a popup doesn't.
5. After the tree and the overlays, `Renderer::finishFrame()` draws the preview (an ImGui window without input) and ends
   a dropped drag.

Their cost: `dragKeys` is one more bit of the keys an element's sync keeps by the table's stamp, tested together with the
pointer props' in the one test every visual element made before. Without a drag, a frame checks three flags at the root and
after the tree. `SDL_EVENT_DROP_*` are off, and the window isn't registered with the system as a drop target, until an
element with `onDropped` renders. In a browser SDL ends a drop of files before it has read them, at 0, 0: the page reads
them itself and hands them over (`imlui_web_accept_drops`, `web/imlui.lib.js`).

## Signals

Handlers are `on*` fields called as `handler(self, ...args)` through `safeCall`. Return values are ignored, and
errors go to the error overlay. Which signals exist and their arguments are listed per element in
[Elements](elements.md). A widget that changes a two-way prop writes the value first and then emits the signal, so
the handler already sees the new state.

## Children and inline containers

`Renderer::forEachChild` gets an element's children from one of two places:

- the array part of the table, walked to its largest positive integer index (`lua::lastIndex`, the DSL's
  `native.lastIndex`): a `nil` among the children is skipped, whatever border `#t` picks. One pass over the table's
  hash part and the end of its array part (`imlui_lua_intkeys`); a key past the array part counts while the holes
  are at most the values + 16 (`lua::holeSlack`, the same as for a `std::vector<T>`), else the walk ends at the
  border. Or
- the result of `self.__children(self)` if that function exists. The prelude sets it for `Repeater`, `ListView`,
  `If`, `Loader` and `Responsive`. It runs as a read (`safeRead`). It is called once a frame per element while
  `luaui::changes()` stands still, so a layout's several passes over its children share one call. A handler that
  runs in between makes the next pass call it again. A numeric model `n` is the items `1..n` without a table of them.

The passes over a container's children also share what they learn of each child. `forEachChild` hands every child
over as a `RenderHost::ChildRef`, which answers `shown()`, `kind()`, `identity()`, `width()` and `fillsWidth()`. The
answers are looked up once a frame and reused by later passes, until a handler runs or the child list changes
(details: `imlui.types.render_host`, `RenderHost::ChildRef`, `RenderHost::ChildMemo`). Like the sync skip below, this trusts
`luaui::changes()`: a write that bypassed the count reaches the layout's questions on the next frame. What can't change
while the same table with the same instance is at a place (whether it is an element, an inline container, and its
metatable's class) is kept across frames too (`RenderHost::ChildShape`), see [Culling](#culling). A memo no walk used
for `layout::ageSweepFrames` frames is dropped.

Children whose table has `__inline = true` (`Repeater`, `If`, `Loader`, `Responsive`) are **spliced into the parent**: their
own children are laid out as direct children of the parent. That's why a `Repeater` inside a `Row` flows
horizontally. `visible = false` on an inline container hides all of its children. `ListView` isn't inline. It's
a scrolling `ScrollView` whose children come from `model`/`delegate`, and it doesn't go through `__children`: it's
virtualized (below).

**ListView virtualization.** `imlui.ui.elements.list_view` extends `ScrollView` (its `renderContent` hook). It asks
the Lua side only for the delegates it shows, never for all of them:

- `__count(self, cacheSize)` resolves the model and drops cached delegates the model no longer has.
- `__range(self, first, last)` (a read, like `__children`) returns the delegates of indices `first..last`. They are
  built on demand into a cache (`self.__view`), by index or by key with a `key` function. The least recently shown
  are dropped first; `cacheSize` defaults to 256.

The element keeps a height per index. With `itemHeight` set, that is the step. Otherwise each item is measured when
it renders, and unmeasured items use the average of the measured ones. Each frame it (`renderContent`, in these
steps):

1. matches the heights to the model: its length, a C++ model's moved rows, the DPI scale (`syncModel`), and reads the
   view and whether this render steers the scroll (`measureView`),
2. finds the first item in view (the anchor) from the scroll position (`anchorSpan`),
3. renders a margin of half the view's height above it (`renderAbove`),
4. renders items from the anchor down at the heights they render at, asking for delegates in chunks, until it passes
   the view and the margin (`renderFromAnchor`), then the held items out of that range (`renderHeld`); an
   `ItemRenderer` renders each delegate,
5. places a dummy at the content's total height so ImGui gets the scroll range, and sets the scroll (`settleScroll`).

When new measurements move where the anchor starts, it scrolls by the same amount, so the items in view don't jump.
It reuses the [culling](#culling) rules: the view widens during a nav move, and an item that `cull::held` (the active
item, the nav focus, an open popup, a non-visual element) keeps rendering at its place even out of range.

Item positions come from a **step tree** (`ListView::StepTree`, a Fenwick tree over the measured heights). Finding
the anchor, `positionViewAtIndex` and the scroll correction are O(log n), so a million-row list scrolled to its end
stays cheap. Items are placed on whole pixels, so a measured height doesn't depend on a fractional y. Items that take
no space (a delegate that returned `nil`, a hidden or non-visual element) are stepped over; long runs of them are
probed a few per frame rather than visited in full. Details, including negative `spacing` and the run probe:
`imlui.ui.elements.list_view`.

**Heights by row.** `__count` returns a C++ list model as its second result. When the model's revision moved, the
element reads the model's change log (`ListModel::changesSince`) and moves its known heights with the rows:
insertions, removals, moves, sorts (`rowsRemapped`) and resets. Pinned indices move with their rows. A log that
doesn't reach back far enough leaves the heights per index. A pin also remembers its delegate's identity, and renders
only while the delegate at its index is that one: with a plain Lua table model and a `key`, a held delegate that rows
inserted or removed above moved to another index is looked for up to 32 indices away and followed there. Without a
`key`, delegates are kept by index and those whose item changed are rebuilt, so the held one is gone (an edit in it
ends) and its index renders nothing for it. Without a delegate, `followBottom` and
`positionViewAtIndex` steer the own children's `ScrollView` stack, found by stacking the visible children's cached
sizes as `imlui::renderStack` does.

**List models.** A C++ list model (`imlui.types.list_model`, see [List models](extending.md#list-models)) reaches Lua
as one full userdata per model and state. Key points:

- It is found again by the model's object id, so it never names a newer object at a reused address.
- It holds no strong reference to the model (unless pushed from a `shared_ptr`). A model that dies reads as empty.
  Nothing in C++ points back into the Lua state.
- `__index` converts a row on demand and `__len` counts. `__imlui_model` holds the functions the prelude calls
  (`count`, `revision`, `hasKeys`, `key`, `set`, `listen`). `getmetatable(model)` returns only
  `{ __imlui_model = ... }`.
- Each row has an id that follows it through moves. Converted items are cached by row id with weak values, so an
  unchanged row is the same table while a delegate holds it, wherever the row moved.
- The prelude's `repeaterChildren`, `listCount` and `listRange` use `revision()` to skip work when the model didn't
  change.
- `model:set(i, v)` goes through `ListModel::setFromLua` (`VectorModel` implements it once
  `setScriptWritable(true)`).
- `connect` on a model calls `listen`. Each notification then calls the prelude's dispatch in every listening state,
  with 1-based arguments, right after the change.
- Once asked, a model keeps a **change log** of its last notifications for `changesSince`.

Details: the header comment of `imlui.types.list_model`.

A tree is walked at most `Renderer::maxDepth` (256) levels deep. Each element rendered or asked for its intrinsic
size or fill, and each inline container spliced in, is a level. Deeper is almost surely a cycle (`a[1] = b; b[1] = a`,
a `Loader` that shows its own ancestor), which would overflow the native stack. The levels past it are skipped and
"element tree nested deeper than 256 levels" is reported as a script error. A level is also cut when less than
`Renderer::stackReserve` of the thread's native stack is left (`imlui.platform.stack`): "element tree nested deeper
than the native stack holds (N levels; ...)". So a host that renders on a thread with a small stack gets an error
instead of a crash. Sanitized programs on Windows get a larger stack (see
[Development](development.md#building-and-testing)), so they nest as deep as the others.

### Layout

ImGui lays items out as they are submitted, so a container must decide where a child goes, and how
much width it gets, before the child draws. imlui's layout is built on that: **constraints go down** (layout boxes),
**sizes come up** (intrinsic sizes, else the layout cache), and a stale size **converges** within a frame.

- Each **visual** element is wrapped in an ImGui group, so it counts as exactly one layout item (a label plus a
  field behaves as one item in a `Row`). Its group's size is what the layout measures. An element that submits no
  ImGui item gets an empty item, so it measures zero.
- **Non-visual** elements (`ApplicationWindow`, `Window`, `Dialog`, `ModalNavigationDrawer`, `BottomSheet`, `Snackbar`, `Timer`,
  `ImGuiDemo`, `MenuBar`, any registered with `visual = false`, and typed elements declared `nonVisual()`) take no
  layout space or spacing.
- **Constraints go down through layout boxes** (`imlui.runtime.layout_box`). A container that gives its children less
  than the window's content region pushes a box (`layout::BoxScope`, a right edge): a `Column` with a `width` or
  `padding`, each `Grid` cell, each `Row` child. Containers that open a region (`Card`, `ScrollView`, `Window`,
  `Dialog`, `ApplicationWindow`) push a root box. A layout container's bottom padding ends its children's box there
  (`paddedBottom`), so a fill height inside stops at it; a `Card`'s or `ScrollView`'s padding narrows the window's
  region itself (`widgets::beginWindowPadding`). Rules:
  - Everything that sizes, aligns or wraps by "the available width" reads the box, never
    `ImGui::GetContentRegionAvail()`.
  - The available width is `box right - cursor x`, so `Indent`, `SameLine` and a layout's x positions shrink it.
  - A box also sets ImGui's item width and text wrap position, so raw ImGui widgets in a custom element follow it.
  - A box belongs to the ImGui window it was pushed in. In another window the queries read that window's content
    region. Where ImGui narrows the region (a table cell), the narrower edge wins.
- **The fill policy lives in the type.** Whether an unset `width` fills is declared once, with
  `TypeBuilder::fillsWidth()` / `fillsWidthWhen(pred)`. The element's `Frame` applies it, layouts read it before
  rendering (`Frame::Child::fillsWidth()`), and the skins' controls have no fill default of their own. A container
  also fills by its **content** (`Element::contentFillsWidth`): a `Column` that holds a fill, a `Row` that has fills
  or a `justify`. The rule: an element whose width depends on the available width fills, so a `Row` gives it a share.
- **Sizes come up**, before rendering when they can. An element that can tell its size implements
  `Element::intrinsicSize(frame, maxWidth)`. Every built-in leaf whose size follows from its props, the font and the
  theme does, measured by the same helper its widget draws with (`text::textSize`, `skin().buttonSize`, ...), so the two
  can't drift. Containers **compose** theirs when all their visual children have one (`Column`, `Card`, `Section`
  through `Frame::stackSize`; `Row` through its plan). A child without one makes its container's unknown too.
  Otherwise the size comes from the **layout cache** (`imlui.runtime.layout_cache`): the `Renderer` records every visual
  element's group size under its ImGui ID (`Frame::Child::id()`), and a layout reads it on the next frame.
  `Frame::Child::expectedSize/expectedWidth/expectedHeight` give the intrinsic size, else the cached one.
- **Convergence.** Placing a child by a size tells the cache so. When the child then renders at another size, the
  cache requests another frame. Rendering is on demand, so without this a label a `Timer` made longer would stay
  misplaced until the next input. A size that keeps changing for more than `layout::maxSettleFrames` frames stops
  asking, so a layout that can't settle doesn't render forever. A mismatch on a frame that already asked for the next
  one (`frameRequested()`: an animation moves the size, input) doesn't count towards that: the frame the size stops
  on must still be followed by one that fits it (a `Card` around a child whose height eased stayed a step short).
- **`rectOf`.** `ui.rectOf` walks the layout cache: each visual element's entry also keeps where it was laid out on the
  last frame, which costs three stores per element into the entry the renderer already writes (measured below
  the benchmark's noise). Not on a frame the element is only measured on (rendered unseen, or in a window ImGui hides
  on its first frame, a popup's): it has no rect until it is where it shows, so a click at its rect hits it.
- **Retention.** A hidden page (another `TabBar` tab, an `If` branch, a collapsed `Section`) keeps its sizes, so it
  is in place on the frame it comes back. Entries are dropped when old in both frames and time, or least recently
  used first above a size cap (limits and sweep rules: `imlui.runtime.layout_cache`). Keys are the element's ImGui ID,
  made from its identity (see [Element identity](#element-identity)), stable for as long as the element lives.
  `Repeater`/`ListView` keep a delegate while the item at its index doesn't change (with a `key`, while an item with
  its key is in the model). A new element never finds a dead one's entry. A new ImGui context starts empty.
- **First appearance.** A child with neither an intrinsic nor a cached size, which a layout must place horizontally
  by its width, renders **unseen** for its first frame (`Frame::Child::renderUnseen()`: measured, not drawn or
  hovered) and requests the next frame. A `Row` that only aligns heights (the default `align = "center"`) instead
  shows it at the top for one frame, a vertical shift of a few pixels.
- **Fills under the stack `align`** need no size from anywhere: a child that fills is the box's width.
- **One sync a frame.** A layout's questions about a child (`fillsWidth`, `intrinsicSize`, `as<T>()`) and its
  render share one property sync while `luaui::changes()` stands still, so a `Row` child's bindings run once a frame.
  Lua run through `luaui::safeCall` (signal handlers, `notify` write-backs) counts in `luaui::changes()`; property
  reads (bindings, bind sources, `__children`) run through `luaui::safeRead` and don't count.
  The answers are memoized per element the same way (`TypeRegistry`), so nested containers neither sync nor measure
  an element twice. `visible`, `width` and `height` bindings are memoized too (`imlui.types.props`).
  The skip doesn't trust the count alone: a fingerprint of the element table's declared raw fields catches a write
  that bypassed it on the same frame. The check first compares a stamp of the table (`lua::tableStamp`: one scan of
  its hash part, its `[1]` and its metatable, no lookups) with the one taken with the fingerprint, and fingerprints
  the declared fields only when it moved, so asking an element several times a frame costs one scan per question. A debug build reports such a write as a script error (`Gauge: a declared field
  of the element table changed without luaui::changes() counting it ...`). C++ that writes Lua writes through
  `luaui::Node::set` (or calls `luaui::noteChange()`). Details: `imlui.types.property_sync`.
- **Static properties sync once.** Across frames, a sync converts only the *dynamic* properties (functions,
  `bind()`s, tables, userdata, fields answered by a script's own metatable) while the fingerprint and
  `themeGeneration()` are unchanged. Element tables have no `__newindex`, so any write is a raw store that changes the
  fingerprint and makes the next sync full. `componentComplete()` follows the first sync, which is always full. A
  property the C++ side changed without `notify()` is no longer put back from a plain table value every frame (see
  [Registering C++ types](extending.md#property-sync)).
- **`Row` is a flex row.** Before rendering it asks each child whether it fills, gives the fills equal shares of
  the width the others take (their expected widths), asks the fills' heights with their share, and renders each fill
  in a box of its share. Every other child's box ends where the children after it start.
- **Placed by size.** A parent that places a child by the child's own width (a `Row`'s child that doesn't fill, an
  aligned stack's child, a `NavigationRail`'s `header`) marks its box `Box::placedBySize` (`layout::placedBySizeBox()`;
  boxes made from it keep it, a box with an edge of its own doesn't). An aligned stack without a width aligns its
  children there in its widest child, the width it was placed by (its intrinsic width from `Frame::stackSize`, else
  last frame's widest), not in the box, which is what the parent leaves (the rest of a row): it would take that and
  push what follows. Elsewhere it aligns them in the box. `Frame::stackSize` of an aligned stack without a fill is
  its widest child's width.
- **Auto-sized windows** (a `Window` with `autoResize`, a `Dialog`, menus, anchored popups, the error overlay) take
  their content's width, so nothing inside may size itself by the window's width. Otherwise a fill would keep the
  window as wide as it ever was. Their root box is **shrink-to-fit** (`layout::shrinkToFitBox(min, max)`):
  - A fill resolves to the minimum content width, widened by `layout::claimWidth(natural)` to last frame's widest
    claim (menu rows, a `Dialog` title), never to the window's width.
  - Content may grow up to the maximum, where text wraps.
  - So the window's width follows its content, and it shrinks back when the content gets shorter.
  - Sizes: `Window` fills `width` (240dp when unset); `Dialog` 280–560dp (or its `width`); menus at least 112dp.
    The `Snackbar` doesn't auto-size: it computes its width (`widgets::snackbarWidth`) and a longer message wraps.
- **A `Card` without a `height`** is an ImGui child window that fits its content (`ImGuiChildFlags_AutoResizeY`),
  which ImGui does on the next frame: a new one is laid out empty, and hidden, on its first. So:
  - On its first frame in a window, or after a frame without it, the `Card` element passes the height itself, composed
    from its children's intrinsic sizes (`Frame::stackSize`). It does this only then, so a steady frame measures
    nothing. `ImGui::SetNextWindowContentSize` tells ImGui the content's height too, for a card that is clipped away
    and so doesn't lay its content out.
  - When a child has no intrinsic size, the card stays hidden for that frame. `widgets::endCard` then takes the height
    the content turned out to need, so its siblings and the cards around it are in place, and requests a frame.
  - `widgets::endCard` records the height ImGui will give the card on the next frame, for that frame's shadow, and
    requests the frame when it differs from this one's.
- **What still lags a frame:** only children without an intrinsic size: a custom element that doesn't implement
  it, a container holding one, and containers whose size depends on state outside their props (`ScrollView`,
  `Grid`, `Table`, `TabBar`, `TreeNode`, `NavigationRail`, a titled `Divider`, wrapping `Text` directly in an
  auto-sized window, a fill height). Their placement is one frame behind when their size changes, and settles on the
  requested frame. A `Card` already shown grows on the frame after its content does (above).

### Culling

Only what is in view renders. The stacks (`imlui::renderStack`: `Column`, `ScrollView` and a `ListView` without
`delegate`, `Card`, `Section`, `Tab`, `Window`, `Dialog`, `ApplicationWindow`, ...) **cull** a visible visual child
before rendering it (`Renderer::skipOutOfView`, `imlui.ui.culling`). When the layout cache has a settled size for the
child and that rect is entirely outside the window's clip rect (plus `cull::margin`), the stack lays out an ImGui
`Dummy` of that size and moves on. The cursor, spacing, scrollbar and the positions of children in view are exactly
what they would be with every child rendered. A culled child isn't synced or rendered: its bindings don't run. A
`Row` is culled as a whole, not child by child. A `Table` clips its own rows (`ImGuiListClipper`). Its sorted order is a
list of row indices (`m_order`), so nothing a script sees changes; the elements in its cells are delegates of `ui.Table`
(a `Row` for each table row, never rendered itself: the table renders its children, each in its column).

`Grid` culls **whole rows**. A row whose settled height puts it out of view is reserved at that height
(`cull::reserveTableRow`) and its cells aren't entered. Non-visual children still render. The last row always
renders.

A container walks its children through `Renderer::Culling`, which remembers them by position from the last frame, so
a long list's culled children cost a few table reads and a cache lookup each (details: `imlui.ui.renderer`,
`Renderer::Culling`). The walk itself keeps each child's *shape* across frames (`RenderHost::ChildShape`: whether it is
an element and an inline container, and what its metatable is to property reads), valid while the same table with the
same instance is at its place, so a culled child costs four Lua reads: the child from the list, its `__native` (the
instance's id, which the culling memo takes from the walk), its metatable (no read of the metatable's marker), and its
`visible`. A culled child's cached size is kept but not re-recorded. Sizes depend on width and DPI scale:
on a frame where the stack's width or `dpiScale()` changed, nothing in or above the view is culled until sizes settle
again, and what is below the view is laid out by its last size but has to settle again too (`layout::unsettle`), a few
children a frame: a page made narrower doesn't keep the old width of what is out of view. Turn culling
off with `ui.setCulling(false)` (every container; on again in a new Lua state) or `cull = false` on one container
(its own children), for debugging and comparison.

Not culled:

- **A child without a settled size** in view or above it, so the size the stack lays out is right. **Below the
  view** of a window that scrolls (`cull::belowView`), such children render only up to a per-frame budget
  (`Renderer::convergeRenders`); past it they are laid out at their last size and another frame is requested. A child
  never measured is laid out at its siblings' average height, unless its subtree holds a non-visual element
  (`Renderer::holdsNonVisual`), which renders so a `Dialog` anywhere in the page works from the start. An element
  laid out from estimates records its size as provisional (`Renderer::noteProvisional`), so it isn't culled before
  its content converged. `Grid` rows follow the same rules. Details: `imlui.ui.renderer`.
- **Pinned children.** Around each child it renders, the stack watches ImGui's state (`cull::watch` / `cull::held`):
  whether the child held the active item (a `TextField` being edited, a `Slider` being dragged), the nav focus, an
  open popup, or rendered a **non-visual** element (`Dialog`, `Window`, `Snackbar`, `ModalNavigationDrawer`,
  `Timer`, ...; not a `Shortcut`, which takes it back with `cull::forgoNonVisual`: it is active only while what holds
  it renders). Such a child is pinned (`cull::pin`) and renders on the next frame too, wherever it is. So a field
  being edited keeps its edit after being scrolled out of view, and a dialog declared inside a long page opens. Pins
  are per stack level, so only the path to the held item stays and its siblings are still culled.
- **Keyboard and gamepad navigation.** While a nav move request scores items (arrow keys, Page Up / Down, Tab), the
  view is widened by its own height above and below, so the target item is submitted and ImGui scrolls to it.
- Non-visual children of a stack are rendered where they are, never culled. Ticking elements (`Timer`) tick whether
  or not they render at all.

Limits:

- A culled child's bindings don't run, so a change that would resize it (a longer text) shows, and shifts what
  follows, only when it scrolls back into view.
- What a culled subtree would *start* to hold isn't seen: a `Dialog` behind an `If` that is off when the subtree is
  culled, an element that would call `SetKeyboardFocusHere` or open a popup from a binding. Those act when the
  subtree is back in view. A `Dialog` that is in the subtree all along is pinned, so opening it works anywhere.
- Nav: Tab from the last item wrapping to the first, or a move that skips more than a page, can miss culled items
  (they aren't submitted); ImGui then stays or picks the best item submitted.
- `visible` is still read for every child (a hidden one takes no space), so a `visible` binding runs.
- `self.parent` links, ids and element lifetimes are kept by the Lua side and don't depend on rendering.
  `Repeater` still builds every delegate (`__children` runs over the whole model). The stack still walks every
  child, which is the cost left for a very long list. It can't jump over a run of culled children by their summed
  heights: a handler (or any Lua) may write a culled child's `visible`, or put another table at a place in the list,
  with nothing to see it by but the child itself (a raw write leaves no trace, and `luaui::changes()` moves on every
  frame), so each child is still read. A long list that needs that is a `ListView`.

### Element identity

Every `ScriptObject` gets an id when it's constructed (`objectId()`): a 64-bit count, unique for the process's
lifetime and never reused. Lua may allocate a new table at a collected one's address, so an address isn't an
identity across time; the id is. It identifies an element wherever something outlives a frame:

- **ImGui ID scope and layout cache key.** The renderer asks the registry for the element's id
  (`RenderHost::Types::elementId`, which creates the instance of a table built without the constructor) and pushes it
  as the element's ImGui ID scope. `Frame::Child::id()` is the same ID seen from the parent, and the layout cache
  key. So a new element never inherits a dead one's cached size or ImGui state (an open tree, a scroll position, a
  text edit), with one exception: over a hot reload, an element with an `id` that keeps its UI state (`keepUiState`) is
  *given* its predecessor's scroll position, open state or tab as values (below, and [Hot reload](#hot-reload)); its
  IDs are still its own. A container that renders a child's children itself pushes the child's scope with
  `Frame::Child::pushId()` (`TabBar`'s pages). An element without an instance (its constructor threw, which is
  reported) isn't rendered.
- **Culling's memo.** `Renderer::Culling` remembers a container's children by position from the last frame, by
  table address and the instance's id together (read without creating an instance), so a new element at a dead
  one's address and position isn't taken for it (its kind, key and size). Whether a child's subtree holds a
  non-visual element is remembered while `luaui::changes()` stands still.
- **Ticking.** The ticking list holds `(id, Element*)`. `Element::findTicking(id)` returns the element only while
  that very element lives and ticks, so a `tick()` that destroys an element and creates another at its address
  can't make the loop tick the newcomer. An element that starts ticking mid-loop ticks from the next frame on.
- **What ImGui keeps for an element.** ImGui never deletes a window, a table or a state storage entry, and a dead
  element's IDs are never made again, so what an element made in ImGui would stay for the rest of the run: its child
  windows (a `Card`, a `ScrollView`, a `Box`'s later layers, the `NavigationRail`'s destinations, a `TextArea`'s input,
  a scrolling `Table` or one with a `border`), its top-level windows (a `Window`, a `Dialog`, a snackbar, a modal drawer, every
  menu, combo box list, flyout or color picker popup it ever opened), its tables (`Table`, `Grid`: an `ImGuiTable`
  each) and its entries in its window's state storage (a text field's focus flag, a spin box's, an anchored popup's
  size, a `TreeNode`'s open state). A view that builds its elements again (a `ListView` whose rows are regrouped as
  the window is resized, a `Repeater` over a new model) grew them without bound: a grid of 36 cards resized back and
  forth left ~330 windows per sweep; each dead `Window` left ~9 KB of draw buffers. Every element has a
  `windows::Owner` (`Element::ownedState()`, `imlui.runtime.owned_windows`), current while it renders (`windows::Scope`,
  set by `TypeRegistry::renderElement`); the code that opens a window, begins a table or writes the state storage under
  the element's ID notes it (`windows::note()`, `noteTable()`, `noteStorage(key)`, `noteChildWindowsSince(n)`; nothing
  outside an element's render). Destroyed with the element, the Owner hands them over, and the Engine's
  `windows::collect()` after each frame deletes them: the storage entries at once, the tables (`TableRemove`, then
  `imgui::compactPoolMaps()`: ImGui's pool keeps a removed table's ID in its map otherwise) and the
  windows with the child windows under them (`imgui::discardWindows`) once none is in use (drawn in the current or the
  previous frame, focused, hovered, active, holding an open popup, docked or a dock node's host, a viewport's window),
  trying again on later frames until then. A live element's state is never touched: a hidden page keeps its scroll
  position and fitted sizes, a hidden field its state. New code that opens a window or writes ImGui state keyed by an
  element-scoped ID must note it the same way (`owned_windows_test`'s `DeadElementStateTest` builds each such element
  again 40 times and checks that ImGui's windows, tables and storage entries stay put).

A hot reload builds new elements, so they start fresh too: no cached sizes and no ImGui state from the old tree. (The
script's `state {}` values carry over: [Hot reload](#hot-reload).) The exception is narrow: an element with an `id`
that keeps its UI state (a `ScrollView`, `ListView`, `TreeNode` or `TabBar` unless built with `keepUiState = false`,
another type with `keepUiState = true`) takes what its predecessor (same key, same type) saved
(`Element::saveUiState`): a `ScrollView`'s scroll offset, a `ListView`'s first item in view, a `TreeNode`'s open
state, a `TabBar`'s tab. It applies them on its first render, through the same calls a script's own request makes
(`SetNextWindowScroll`, `SetNextItemOpen`, `currentIndex`), so nothing ImGui made for the old element (its windows,
storage entries, tables) is handed over or reused: those go with it as every dead element's do, and the new one makes
its own IDs from its own instance (`DeadElementStateCarveOutTest` reloads such elements 40 times and checks ImGui
stays put). Its layout cache entries start empty like any new element's: the state is applied before it first
measures itself (a `TabBar`'s in `intrinsicSize` too), so its first size is the restored one's.

### Element ids and parent links

Both are kept by the DSL (`src/resources/imlui/_dsl/elements.lua`). C++ calls element functions in their scope and reads
`parent` through the types' shared metatables.

- **Id scopes.** A stack of scopes, each `{ ids, what }`. `ui.component(fn)` pushes a new scope around
  `fn(props, ids)`, and `repeaterChildren` one around each `delegate(item, index, ids)`. Every element built while
  the stack isn't empty is recorded in `scopeOf[element] = scope` (weak keys). A module's top level runs with an
  empty stack. Async functions and script coroutines each keep a scope stack of their own (the DSL wraps
  `coroutine.create`, `resume`, `wrap` and `close`), so a coroutine that yields inside a scope doesn't leave it on
  the resumer's stack.
- **Functions in their element's scope.** Every C++ call of an element's function runs inside a
  `luaui::ElementScope`, which pushes the element's scope for the call and pops it after. The callers are bindings
  (`Node::push`), `Node::emit`, `ScriptObject::emit` and `notify`, and `Canvas`'s `onPaint`. On the Lua side,
  `resolve` (`model`, `condition`, `Loader.item`, `Responsive` class functions) does the same, and `setTimeout`,
  `setInterval`, `watch`, `onFrame` and `connect` run their callback in the scope active when they are called.
  Details: `imlui.lua.element_scope`.
- **Callbacks owned by a scope.** Watcher lists, frame callbacks, timers and signal listeners hold a record
  (`newRecord`), not the function. In a scope, the function is held weakly through the scope, which only its
  elements keep alive. Once they are collected the callback goes too, without pinning the elements it refers to.
  Dead records are pruned, so a delegate rebuilt over and over leaves nothing behind. The timers of `sleep` and
  `timeout` always get an app-level record, so an awaiting async function still resumes when its scope goes away.
  Removing a callback (`stop()`, `clearTimer`, a fired timeout, `disconnect`) empties its record.
  `ui.registerId` registers into the innermost scope, or into `ui.ids` (app level, checked with `ui.checkId`) when
  the stack is empty. Only `ui.ids` is behind the free names (`ui.env`). Pushes pop through a to-be-closed
  variable (`local _ <close> = POP_SCOPE`), so a component or delegate that raises leaves the stack as it found it.
- **Weak ids.** `ui.ids` and every scope's `ids` are weak-valued. An element registered under an id is also kept in
  a strong `pinned` list until the next `ui.__tick`, which covers the window in which a script has built an
  element but not yet put it in the tree. After that only the tree (or the script's own references) keeps it.
- **Duplicates.** The first element registered under an id in a scope keeps it; another one is reported with the
  scope's description (`the app scope`, `component (file:line)`, `Repeater delegate (file:line)`). `ui.__load`
  starts with an empty `ui.ids`, and a hot reload has a new state anyway.
- **Parent links.** One side table, `parents[element] = parent` (weak keys and values; `imlui.types.parents`,
  in the registry). Rules:
  - Every element shares its type's metatable (`TypeRegistry`'s `pushTypeMeta`; `types.meta(name)` for the Lua-side
    containers). Its `__index` is a C function: `parent` from `parents`, anything else from the methods table.
    Elements of an unregistered type share the DSL's `PLAIN_META`.
  - No element has a metatable or proxy of its own, and writes go straight to the table. C++ property reads
    (`Node::pushRaw`) read the table raw and skip these shared metatables (marked `__imlui_shared`).
  - A raw `parent` field would shadow the side table, so `syncInstance` drops it (and reports it in debug builds).
  - The weak side tables in the registry (`imlui.parents`, `imlui.anchors`, `imlui.objects`) are compacted once per
    collector cycle (`compactSideTables`, from `imlui.types.tick`; a weak sentinel tells when a cycle ended): Lua
    shrinks a hash part only when an insertion finds it full, so elements made faster than the collector runs left
    each one with the room of its biggest crowd of dead entries, and that room grew with the heap (`imlui.anchors` at
    4096 slots holding 4). A table below a quarter full is resized to what it holds (`lua::compactHash`,
    `imlui_lua_compacthash`).
  - The constructor (`finishElement`) links its children (positional, `menu` / `menuBar` / `header` / `content` /
    `otherwise`, the elements of a list-valued `actions` (`LIST_CHILD_KEYS`, a `Dialog`'s), a `Responsive`'s classes) to
    its *holder*: itself, or for an inline container its own parent, so inline containers are skipped. When an inline
    container gets a parent, its children are re-linked.
  - Most elements skip `finishElement`: a constructor of a registered type called with a fresh table (no
    metatable, none of `parent`, `__list`, `__box`, `__inline` or the element-valued keys above: `PLAIN_PATH_KEYS`)
    makes one C++ call, `types.build(props, name, linkChild)` (`libBuild` in `src/imlui/types/registry.cppm`). It reads
    `id` and `lastIndex`, attaches the instance (`__type` set raw in a hash part sized once for it and `__native`,
    the type's metatable), and links the positional children that are elements: their type's metatable when they
    have none, `parents[child] = props`. A child it can't link without running Lua (an inline container, an
    unregistered type, a metatable of its own, another parent already: `==` could call an `__eq`) goes to the DSL's
    `linkChild`. The DSL then records the scope and registers the id. For any other table `build` returns false
    having changed nothing, and the constructor takes the general path.
  - `types.build` checks those keys in C++ (`notPlainKeys`), the general path's walk reads the DSL's `CHILD_KEYS` and
    `LIST_CHILD_KEYS`:
    the DSL loads only when the two lists are the same keys (`ui.__checkPlainPathKeys(types.plainPathKeys())` at the
    load of `src/resources/imlui/_dsl/elements.lua`, which raises naming the keys missing and extra), so a child key
    added on one side only fails every test instead of leaving children without their parent.
  - In a dev build and in a UI test run (`native.checkProps`) the constructors also check
    the keys of their table (`src/imlui/types/prop_check.cppm`): the short path calls `types.checkedBuild` in
    `types.build`'s place, which checks before it attaches, and `finishElement` calls `types.checkProps(props, extra)`
    once the constructor's own `__*` fields are set (`extra`: a Lua-side container's own props). A walk of the table in
    C++ (`lua::next`), one hash lookup per string key that isn't `__*`, in the set of the names the type takes (its
    members, its properties' `on<Name>Changed`, the common props), made at the type's first check in a Lua state and
    kept in that state's registry (`imlui.propNames`). A key not in it goes to the DSL's `reportProp` (`types.setPropReporter`),
    with the closest name (an edit distance, case ignored), which finds the script's frame (the first outside imlui's
    own Lua: the constructors and their wrappers return without a tail call, so a tail call below that frame is the
    script's) and logs a warning once per line, type and prop. A shipped build calls `types.build` and never the check.
  - Delegates and `Loader` / `Responsive` items are linked when built or shown.

## Hot reload

`Engine::reloadNow()` runs a load as a transaction:

0. **Save the old script's saved states** (`luaui::saveStates`, `imlui.lua.carried_states`): the registry's
   `"imlui.saveStates"` (the DSL's `scripts` part) writes every [`savedState`](lua-api.md#savedstatefile-defaults---proxy)
   whose text differs from its file's, fresh reload or not, so the new script reads what the old one held. Then
   **take the old script's states** (`luaui::CarriedStates::take`, `imlui.lua.carried_states`), unless
   `EngineConfig::keepState` is off. It calls the old state's snapshot function (the registry's
   `"imlui.stateSnapshot"`, set by the DSL's `state` part), which returns the plain data of the states the old script
   made while it loaded, by script and by order or name, and copies the result out of the old Lua heap into C++
   (booleans, numbers, strings and tables of those). It only reads the old state, so a failed load leaves it as it
   was. `ui.reload{ fresh = true }` makes the snapshots empty until a load succeeds (closing the state that asked); a
   fresh reload the host asks for (`Engine::requestFreshReload`: Ctrl+Shift+R, the error overlay's **Reload fresh**)
   takes none, and stays asked for until a load succeeds too: a fresh reload that fails leaves the next one fresh. The copy lives in a
   local of `reloadNow`: it is
   freed when the reload ends, whatever the outcome. Then the UI states of the elements that keep theirs
   (`CarriedUiStates::take`, below), unless the snapshot said fresh; they are given (`give()`) before the load, as
   its elements take them while they are built.
1. **Save the host settings.** It clears recorded errors. Through `HostSettings::reload` it remembers what a script
   can change: the theme, culling, the date locale (`dateLocale`, which `registerNative` clears for the new state), the
   window title, a pending zoom or window size. Then it resets
   the theme to `Theme{}` (seed `#6750A4`, dark) and clears the window title, so
   whatever the script's top level sets wins.
2. **Create a new `lua_State`.** It opens the standard libraries, puts the carried states in its registry
   (`"imlui.carriedStates"`, `CarriedStates::give`), registers `imlui.native` (a `package.preload`
   entry) and the Canvas painter metatable, and installs the registered C++ types and singletons
   (`TypeRegistry::install`). Before relinking a singleton, `install` calls its `scriptReloading()` while it is still
   linked to the old state, so it can stop work started for the old script.
3. **Register the resource loader** (`luaui::registerResources`): the `imlui.resource` library and a
   `package.searchers` entry for `imlui:/`. `require` is locked to the resources. Only `package.preload` and the
   resource searchers remain, `package.path` and `package.cpath` are `""` (environment variables are ignored), and
   `package.loadlib` is nil. A host is path-free, so a mistyped module name can't load a stray `.lua` or a planted
   DLL. A plain Lua library an app wants goes into its resources.
4. **Run the boot chunk.** `require("imlui")` (`imlui:/imlui.lua`), then `ui.__load(entry)` (`app:/main.lua`, run in
   its own environment over `ui.env`, see [Resources](#resources)). It returns the root, `ui.__tick` and
   `ui.__overlays`.
5. **On failure** (syntax error, runtime error, non-table return), it closes the new state, points the singletons
   back at the old one, restores the settings from step 1 and keeps the old UI. **On success**, it replaces the old
   state and applies the window title (the root's `title`, else `EngineConfig::window.title`, so a script that dropped its title doesn't keep the last one), the size (only if it
   changed since the last load) and the icon (the root's raw `icon`, else `imlui:/icon/icon.png`; the file is watched
   too).

**Carrying the states.** The DSL's `state` part (`src/resources/imlui/_dsl/state.lua`, "States across a hot reload")
takes `"imlui.carriedStates"` out of the registry when it runs. Every `state` (and `themeState`) made from then until
the first `ui.__tick` (the load) is recorded by its script (the calling chunk's source) and its order among the
script's unnamed states, or its name, in weak tables (`loadStates`; the memory stats' `lua.dsl.reloadStates`), and
takes its predecessor's values: the keys of its `init` whose type didn't change, and those the old state gained at
runtime (not in its `init`); keys dropped from `init` and values that weren't plain data (filtered when the snapshot
was taken) start fresh. The first `ui.__tick` drops the snapshot and stops recording: states made later aren't matched
(their order depends on what the user did). The rules as a script sees them:
[State across a hot reload](lua-api.md#state-across-a-hot-reload).

**Carrying the UI states.** An element with an `id` keeps its UI state, by default when its type has one (the DSL's
`KEEPS_UI_STATE`: `ScrollView`, `ListView`, `TreeNode`, `TabBar`) and else with `keepUiState = true`;
`keepUiState = false` opts out. Other elements with an id get no key, so they cost nothing here
(`imlui.types.carried_ui_states`; the DSL's "UI state across a hot reload" in `src/resources/imlui/_dsl/elements.lua`).
Its constructor gives it a *stable key*: its id and the path of id scopes it was built in, outermost first, each
scope as its kind, its function's script (`debug.getinfo(fn).source`, not the line, which an edit above it moves)
and its slot (a component instance's `id`; a delegate's item key, else its index, with the container's `id`). Each
scope keeps that path (`newScope`: `{ kind, fn, slot, container id, up }`, which holds nothing of the enclosing scope
but its path), and the key is only built for an element that opts in. The DSL records `key -> element` in the
registry's `"imlui.uiStateKeys"` (weak values; `lua.dsl.uiStateKeys`): during the load, a second element of a key
is logged and left out (two instances of a component without an id), later a key's newest element replaces the last
(a rebuilt delegate). Then `imlui.types.keepUiState(element, key)` gives the new element the pending state of the key
when it was saved from an element of the same type (`CarriedUiStates::restore`; taken either way). `take` reads each
element's `Element::saveUiState()` with no Lua run; the pending states live in a static store
(`uistate.pending`, drained) until the new load's third frame (`imlui.types.tick`), and a failed load drops them
(`drop()`), leaving the old elements as they were. `restoreUiState` only stores the values, before the element's
first sync; the element applies them on its first render, and drops what no longer fits: a `TabBar` whose tabs'
titles changed, a key whose element changed type. Only the values travel: no ImGui ID is derived differently, and
docking (whose dock nodes and windows are keyed by names) isn't involved.

Consequences to keep in mind:

- Closing a state destroys the C++ instances of its elements and detaches the singletons.
- Handlers and listeners (`connect`) live in the state. They go with it, and come back with the old state after a
  failure.
- A failed reload has already run the `scriptReloading()` hooks, so the old script keeps running without the work
  they stopped.

**The `debug` library.** The DSL keeps the whole `debug` library for itself. Scripts get only `debug.traceback`,
unless `EngineConfig::fullDebugLibrary` is set. `defaultConfig()` sets it only in a dev build of the library's files
(the build tree's `imlui` with `IMLUI_DEV_PATHS=ON`), never in an installed imlui. The decision is compiled into
`default_config.cpp` per variant (`IMLUI_FULL_DEBUG_LIBRARY`), not into the shared `imlui_core`. It reaches the DSL as
`NativeHooks::fullDebug`. Without it, a script can't reach the registry, upvalues or hidden metatables. An app that
wants the whole library with an installed imlui sets the field itself. Without it the prelude also wraps `load`,
`loadfile` and `dofile` to load text chunks only (mode `"t"`, whatever the caller asks for): Lua 5.5 doesn't verify
bytecode, so a crafted binary chunk (`string.dump`) could read and write memory past the hidden `debug`. The wrappers'
upvalues (the original functions) are out of a script's reach without `debug`. `require` loads text only in every
build (`imlui.lua.resources`).

**The watcher.** It polls `Resources::modified` for:

- every `.lua` file in the mounted prefixes, except those in `EngineConfig::unscannedPrefixes`,
- every resource the current Lua state read or loaded, and every name it looked for and didn't find (the candidates
  of a `require`, `ui.resource.exists`, a `ui.resource.read` that failed), so creating such a file reloads,
- the current theme's fonts.

`defaultConfig` puts `app` in `unscannedPrefixes` for a script given on the command line: its folder may be any folder
(a home folder, a repository with `.git` and `node_modules`), which a walk every 400 ms would cost too much for, and
where an unrelated `.lua` file would reload the script. There only the names above are watched.

The scan (`scanResources`, `imlui.app.file_snapshot`) runs on a thread of the engine's own, 400 ms after the previous
one returned, and wakes the main loop with its result. It doesn't use the background pool, where an app's
long-running `runAsync` tasks would hold it up. The first scan runs on the main thread before the first load, so
edits made during startup are seen. When no mount can change (`Mount::mayChange` is false for embedded data and
`.pak` archives), nothing is polled.

Each load records its own reads. On success they replace the watched names, so a file the new script no longer reads
stops triggering reloads. After a failure they are added to the running script's names, so fixing the failing file
reloads. `resourcesChanged` (`imlui.app.file_snapshot`) compares two scans: a changed time, a removed `.lua` file or a
new one is a change. In an unscanned prefix a `.lua` file is in a scan only while watched (a watched name is timed,
found or not, so deleting one is a changed time), so one gone from the next scan was dropped from the watched names (a
`require` the script no longer makes), not removed: no second reload. A name read for the first time since the last scan counts as changed if its time is at or after
that scan's start, so an edit right after a read isn't missed (details: `imlui.app.file_snapshot`).

The same scan times the cached images. `ImageCache::refresh(times)` drops the changed ones, which decode again at
their next use, without a reload.

## Resources

`Resources` (module `imlui.resources`) maps names to files. A name is `prefix:/path`:

- The prefix is a namespace: `app` for the application, `imlui` for the library, others for libraries and plugins.
  Prefixes are lowercase and at least two characters long, so OS paths such as `C:/x` or `/etc/x` are never names.
- The path is `/`-separated and normalized (`app:/a/./b//c.lua` is `app:/a/b/c.lua`).
- A `..` leaving the prefix's root, a backslash, a `:` in the path or a malformed prefix makes a name invalid
  (`imlui.resources.name`).

Each prefix has a stack of **mounts** (`Mount`), each at a mount point: the prefix root (`app:/`) or a folder in it
(`imlui:/fonts/`). The newest mount that has a name serves it, so a later mount overrides single files of an earlier
one. If that mount has the name but can't read it, `read` finds nothing rather than an earlier mount's copy.

`read` returns a `ResourceData` (module `imlui.resources.data`): the bytes plus a shared handle that keeps them alive.
`readText` returns a string copy. `exists`, `list`, `listRecursive`, `modified` and `origin` complete the API, and
`diskFile`: the path of the file on disk that `read` would serve, when its mount is a folder, for what reads a large
file piece by piece (a [video](#video-feature-srcimluifeaturesvideo-target-imluifeature_video)).

**Lifetime of the bytes.** They stay valid while the `ResourceData` (or a copy) exists **and** its mount does.
Whoever keeps pointing into the bytes keeps the handle. The font library holds one per atlas font. Images and Lua
copy what they read and drop theirs at once. Hot-reloading a large file therefore holds at most the bytes in use plus
the latest version.

| Mount | Notes |
|---|---|
| `DirectoryMount` | A folder on disk. Reports modification times. Caches reads per file while time and size are unchanged, keeping only the most recently read buffers alive (details: `imlui.resources.directory_mount`). A changed file that is briefly unreadable (an editor saving it) is served from its previous buffer, never from a lower mount. Never throws: what can't be read is missing. Names are case-sensitive on every OS: a name spelled differently on disk isn't found, with a warning, so a misspelling fails in development, not once shipped. Links to folders are walked, with protection against loops. An optional `ResourceSelection` (a dev source folder's manifest group, below) limits it to the files the manifest selects, so it serves exactly what the build embeds. |
| `EmbeddedMount` | Files compiled into the executable by `imlui_add_resources` (see [Embedding and archives](#embedding-and-archives)). Immutable (`mayChange()` is false). |
| `PakMount` | A `.pak` archive, read into memory once when opened from a file (no memory mapping: archives are small, and a plain read is portable), or used in place from an Android app's assets (`openAppAsset`: the asset manager maps an asset stored uncompressed from the APK). Immutable. The archive names its own mount point. |

`EmbeddedMount` and `PakMount` share `PackedMount`: a sorted table of files, each stored as is or as one zstd frame.
Stored files are served zero-copy. Compressed ones are decompressed on read into a buffer the handles share, and
only the most recent buffers are kept (details: `imlui.resources.packed_mount`). Corrupt data or a file too large to
allocate reads as missing and is logged, without an exception.

`defaultConfig` builds the stack from the bottom (overridden) to the top (wins):

1. **Embedded:** the files of every `ResourcePackage` (module `imlui.resources.package`: a mount point, the files, a
   dev source folder and its selection). The library's come first: `imlui:/` (`src/resources/`; no fonts). Then the
   packages of the add-on skins the program links (`linkedSkinPackages()`, [Add-on skins](#add-on-skins): Material's
   Roboto and Fluent's Selawik and Noto Sans, and the arrows of both, each with its license, at `imlui:/fonts/`), and those of the icon packs it links
   (`linkedIconPackPackages()`, [Icon packs](#icon-packs): each pack's font, codepoints and license, at
   `imlui:/fonts/`). Then the host's packages, the `app` argument, such as
   `imlui::embedded::my_app::packages()`. A package built with `IMLUI_EMBED_RESOURCES=OFF` has no files here.
2. **Archives:** every `*.pak` next to the executable (extension in any case), in file name order (`mountPaks`), each
   at the mount point stored in it. An archive whose prefix is skipped isn't read whole. One that can't be read is
   logged and skipped, so junk named `*.pak` can't stop the app (details: `imlui.resources.pak_mount`). Then, on
   Android, every `*.pak` at the root of the APK's assets, the same way (`mountAssetPaks`, through
   `imlui.platform.app_assets`): there the executable is the system's app process, with nothing of the app next to
   it.
3. **Override folders** next to the executable, named after a prefix, where they exist: `<exe folder>/app/` at
   `app:/`, `<exe folder>/imlui/` at `imlui:/` (so `imlui/fonts/` overrides fonts), and the same for any other
   package's prefix.
4. **Dev source folders:** each package's `sourceDir` at its mount point, where it exists.
   - Only dev builds have them: `IMLUI_DEV_PATHS=ON` makes `imlui_add_resources` bake each group's absolute `base`
     folder into the generated module. `IMLUI_DEV_PATHS=0` in the environment skips them at runtime.
   - A package without embedded files (`IMLUI_EMBED_RESOURCES=OFF`, the dev default) has only this folder. It is
     mounted even with `IMLUI_DEV_PATHS=0`, and if it doesn't exist (the executable moved to another machine) an
     error names it.
   - The folder is mounted with the package's `selection` (module `imlui.resources.selection`), so it serves exactly
     what the build would embed. A file the manifest doesn't select isn't found in development either. A new file
     matching a pattern is served at once. The manifest itself isn't served unless it lists itself in `files`.

The executable's folder is where the OS says the executable is (`imlui.platform.process`), not `argv[0]`, when `argv`
is the process's own command line. A list the host makes up (tests) is taken as given. On Windows the script argument
comes from the UTF-16 command line.

The entry is `app:/main.lua` (`EngineConfig::entry`, which a host can change). A script on the command line replaces
the app:

- Nothing else is mounted at `app:/`. The script's folder is mounted there instead (on top, even if missing, so the
  error names it).
- The entry becomes `app:/<file name>`.
- A relative path is resolved against the current directory, then the executable's folder.

So a dev build reads `src/resources/`, the fonts and the app from the source tree (hot reload, nothing embedded). A
release build runs from its embedded data alone, while a `.pak` or loose files next to it still override single files.
Hosts name no file paths.

**Fonts and the atlas.** Fonts go to the ImGui atlas without a copy (`FontDataOwnedByAtlas = false`), pointing into
the bytes `Resources::read` returned. The font library keeps each atlas font's `ResourceData` and drops it when the
font leaves the atlas. So the `Resources` in `EngineConfig` must outlive the atlas. The Engine keeps it for its whole
lifetime, and the atlas dies with the window in `run()`.

**Font size.** ImGui scales a font so that its height (ascender to descender) is the size asked for; the specs, CSS and
Android mean the em. `addFont` (`imlui.theme.font_library`) gives every text font, each merged fallback by its own
ratio, `ImFontConfig::ExtraSizeScale = (ascender - descender) / unitsPerEm` (`fontMetrics(bytes).emScale`): the glyphs
and advances grow, while ImGui's line and baseline stay (`baked->Ascent` is divided by it). A `TextArea`'s lines are
`lineAdvance(style)` apart, each one's letters in its middle (`widgets::textAreaEditor`, `TextEditorOptions::lineAdvance`).
Letters reach outside a line that is as high as their em: what clips a line leaves
`lineOverhang(style)` around it (`widgets::field::inputMargin`, `text::textIn`, and `text::text` at the edge of its
window's clip rect).

**Color glyphs and emoji.** ImGui's stb_truetype loader draws every glyph as coverage tinted with the text color. A
font with color glyphs (COLR version 0 records and CPAL: each glyph a stack of ordinary glyphs, each in a palette color,
`imlui.theme.color_tables`) is loaded instead by imlui's own `ImFontLoader`, `colorFontLoader()` in
`imlui.theme.color_font`. It hands everything but the color glyphs to ImGui's loader (its data swapped into the source
for the call), so ordinary glyphs look the same; a color glyph's layers are rasterized by the `stb_truetype` wrapper and
laid over each other into one RGBA bitmap marked `ImFontGlyph::Colored`, which ImGui draws untinted but with the text's
alpha. The bitmap is at most 1024 pixels a side and its layers may cover 16 M pixels together: past that it is drawn at
a lower resolution and stretched, so neither memory nor time grows with the size (`checkFont` bounds the layers by
the font size as well, below). Its transparent pixels take their neighbours' color, so a glyph drawn between pixels
has no dark rim, and none is pure white, which an ordinary glyph's pixels always are. That tells a color glyph's quad
from the rest in a draw list: a disabled element's are faded to ImGui's disabled alpha at most after it drew
(`draw::fadeColorGlyphs`, `imlui.runtime.draw_transform`), since a disabled text color without alpha (Fluent's gray)
would leave them in full color. No exception leaves the loader's callbacks. The font library merges the **emoji fonts** into every text face as its last sources, in order (`setEmojiFonts()`:
the linked features' `LinkedFeature::emojiFont`, Twemoji with `FEATURES twemoji`, added at static initialization by
`imlui.features.linked`, then Segoe UI Emoji), each as a *deferred* source (`deferColorFont`, `makeDeferredSource`): no font data, so adding it reads
nothing. It is named for the source by an id, not a pointer (`DeferredColorFont::find`): a source ImGui sets up again
after the font is gone draws only the empty glyphs below. `clearFontLibrary` stops the font being read
(`stopReading`), as the faces still in the atlas outlive the resources it would be read through. ImGui asks a face's sources for a missing character in order; a deferred source answers only for emoji
code points (`isEmoji`), and the first such question reads the file through the library (`readFont`: the resource,
then `checkFont`), once for all faces, which share it. A second emoji font is asked only for what the first lacks, so
it is read only for such an emoji: Segoe UI Emoji behind Twemoji for Emoji 15 and later. With no emoji font one
deferred source without a file is still added, for the empty glyphs below. The other characters never reach the file, so whether one
shows doesn't depend on an emoji drawn before. The deferred source also answers for the variation selectors, joiners
and tag characters (`isInvisibleJoiner`) with an empty glyph of no width, file or not; the faces and fallbacks before
it exclude those (`ImFontConfig::GlyphExcludeRanges`), since some text fonts draw a mark for them (Roboto's zero width
joiner). An empty glyph is one ImGui measures, wraps and draws alike. In a terminal the atlas has the cells' loader,
which the color loader can't stand in for: no deferred source and no color loader then. It is set before any font
loads, in the terminal's window and in the UI test runner's terminal frames (`HeadlessFrame::Options::useFonts`). The
cost, measured in a Release build: startup and memory are the same with and without the emoji font (it isn't read);
the first emoji takes 13 to 15 ms, most of a 60 Hz frame (reading the 13 MB file about 8 ms, `checkFont` 5 to 7 ms,
the color tables 0.05 ms; a Debug build 55 ms) and keeps about 13 MB, the file, for the rest of the run; a later new
emoji takes about 0.1 ms. With Twemoji (1.47 MB) the first emoji takes 3 to 5 ms (the first in a run 5 ms) and keeps about 1 to 2 MB; an emoji Twemoji lacks still reads Segoe. The worst color glyph `checkFont` accepts takes about 1 ms at 64 pixels and 25 ms at 512.

**Font validation.** ImGui parses fonts with stb_truetype, which trusts the data and aborts on what it doesn't expect.
So before a font goes to the atlas, `checkFont` (module `imlui.theme.font_check`) checks it:

- the tables stb_truetype reads (TrueType or CFF), whole;
- the outlines and boxes of the glyphs ImGui can actually draw (every code point the font's character map has, and their composite parts).
  Unreachable glyphs aren't checked, so a flaw there doesn't cost the app the font;
- what ImGui does with the result: a positive font height, glyph boxes that fit the atlas at the largest text size, no outline above the baseline
  when the box ends below it;
- CFF charstrings, run through a private copy of stb_truetype (the `stb_truetype` wrapper) whose asserts are recorded
  instead of aborting, once their work was counted: nested subroutines can make a few bytes run for hours. Their
  coordinates must fit the 16 bits stb_truetype keeps of them;
- a font's color tables (COLR and CPAL, `ColorTables::read`) whole: every offset and count inside its table, every
  glyph in the font, every palette index in the palette, base glyphs in order, at most `maxColorLayers` layers
  each and `maxColorLayersTogether` in all (glyphs may share them). The
  layers of the color glyphs ImGui can draw count as drawn glyphs (their outlines are checked like the others'), and
  each color glyph's layers together must fit the atlas, take no more work than a few large glyphs and cover at most 32
  font sizes squared, their boxes' areas added (Segoe UI Emoji's busiest glyph covers 4.8): drawing them costs that.

The verdict is cached per font data. A damaged font is reported like a missing one and the built-in face is used.
Details, including why it mirrors stb_truetype's parser rather than sandboxing it, are in `imlui.theme.font_check`.

Lua sees resources in several ways (`imlui.lua.resources`):

- **Module search.** `require("imlui")` and `require("a.b")` look in `imlui:/` (`a/b.lua`, then `a/b/init.lua`)
  through a `package.searchers` entry. The DSL (`src/resources/imlui/_dsl/scripts.lua`) puts its own searcher in
  front, for components next to the entry script (`ui.__dir`). Chunks are named `@app:/main.lua`, so errors read
  `app:/main.lua:12: ...`.
- **Module files.** A candidate counts only when it reads as a file (a folder named `x.lua` doesn't hide
  `x/init.lua`). The script-folder searcher uses `resource.loadModule(module, folder)`, then sets the chunk's `_ENV`
  to its `chunkEnv`.
- **Script environments.** Every UI script loaded as a resource runs in its own environment (`chunkEnv`), a proxy
  over `ui.env`. Its `ui` and the free names `Image`, `theme`, `themeState` and `resource` are bound to the script's
  name. Its `ui` is imlui's namespace without the DSL's internals: `publicUi`, a plain table. The members named `__...`
  are in the table the parts and `require("imlui")` have, which reads the others from `publicUi` (its `__index`, a
  table) and puts a write of anything but an internal there (its `__newindex`), so scripts' reads of `ui.x` stay
  table reads; the engine and the testing kit read the internals from `require("imlui")`. Free names look at the app's names (the
  globals that aren't Lua's own, and `dsl.appTypes`) before `ui` ([Names](lua-api.md#names)). So relative names (`ui.resource.*`, `Image { source }`, theme fonts) resolve against the folder of the script
  whose code makes the call, also in tail calls. Everything else reads and writes the shared `ui.env` and `ui`. Code
  using the plain `ui` table finds the calling script from the stack, falls back to the main script, and raises a
  clear error for a relative `ui.resource` name in a tail call.
- **Free-name lookup cost.** Bindings look free names up every frame, so the lookup is kept short with a per-script
  cache. The precedence is the same as without it (details: `chunkEnv` in `src/resources/imlui/_dsl/scripts.lua`).
  The app's names cost one raw read of `_G` per lookup that isn't cached (a miss for `ui`'s names).
- **`ui.resource.read`, `exists`, `url` and `ui.theme { fonts = ... }`** resolve relative names as above (fonts in
  C++, `readFonts(state, idx, fonts, script)`, the script passed as `native.setTheme`'s second argument).

### Images

`Image` elements draw from the `ImageCache` (module `imlui.image.image_cache`) that the Engine owns and hands to the
`Renderer` (`Frame::images()`).

- The `Image` constructor in `src/resources/imlui/_dsl/scripts.lua` stores the creating script's name as `__base`. The
  element resolves `source` against it at every render.
- The cache keys images by normalized name and decodes each once with stb_image (PNG and JPEG).
- Pixels become an `ImTextureData` registered with `ImGui::RegisterUserTexture`. The renderer's ImGui backend
  (OpenGL or SDL_GPU) creates the texture before the first frame that draws it, so no graphics call happens outside
  the backend, and images work the same on both renderers.
- Once uploaded, `collect()` frees the CPU copy, so an image costs its pixels once, on the GPU.
- Small images share textures, in the atlas (below).

**The atlas.** With Direct3D 12, SDL_GPU makes every texture a committed resource of its own, at least 64 KiB, so a
48 x 48 icon (9 KiB of pixels) costs 64 KiB of GPU memory plus its commit. Measured with 330 icons on an RTX 5070 Ti:
about 22 MB as separate 48 and 64 px textures, 6.5 to 10 MB packed in pages. The cache therefore packs small images
into shared textures:

- **Which images.** Both sides under `ImageCache::atlasMaxSide` (128 px). A 128 x 128 texture is exactly 64 KiB, so a
  larger image keeps a texture of its own, as before: packing it would save nothing.
- **Pages.** `atlasPageSize` x `atlasPageSize` RGBA8 (512 x 512, 1 MiB), made only when an image needs one, packed in
  shelves (rows as high as their first image; a free slot of a freed image is used first, then a shelf about as high,
  a new shelf, any shelf, any free slot). A page that no longer holds an image is released through the backend, like a
  texture. 1 MiB keeps pages at most 2 MiB, the size up to which SDL's Vulkan allocator packs resources into shared
  16 MiB blocks (anything larger gets a 64 MiB block of its own).
- **Gutter.** Each image has `atlasGutter` (1) pixel around it that repeats its edge pixels (corners too), so linear
  filtering at a scaled size reads the image's own edge, as clamp-to-edge does for a texture of its own, never a
  neighbour; nearest sampling (`smooth = false`) reads inside the image anyway. `Image::uvMin()`/`uvMax()` give the
  image's rect in the page, and the `Image` element maps its quads' texture coordinates (stretch, fit, crop, tile,
  rounded: `AddImageRounded` maps them linearly over the rect and clamps them to the range given) into it.
- **Threshold.** The atlas starts once `atlasThreshold` (16) small images are loaded at the same time, the image
  that reaches it included: below that a 1 MiB page costs more than their textures. From then on new small images
  go into pages for as long as a page holds an image, so the count going below 16 for a while changes nothing (no
  switching back and forth); the atlas stops when its last page is released, and starts again at the threshold. The
  15 images loaded before it started keep their own textures until they are evicted or dropped: their CPU pixels are
  gone after the upload, so moving them would mean decoding them again.
- **CPU pixels.** A page keeps no CPU copy. The backends read what they create or update from
  `ImTextureData::Pixels`, by the page's width (the SDL_GPU uploader and the OpenGL backend upload the whole texture
  on `WantCreate` and the `Updates` rects on `WantUpdates`), so a page has a zeroed buffer of its size (`calloc`) only
  while an upload waits: an image put into it writes its slot and gutter there and queues the slot's rect
  (`ImTextureDataQueueUpload`; on a page not created yet, the creation uploads it). `collect()` frees the buffer once
  the backend's status is OK, as it frees an image's own pixels. So 1 MiB is held for a frame per page that got new
  images, and none after (the headless harness's `keepTextures` copy applies the update rects to what it kept). This
  relies on the renderer uploading the `Updates` rects, not their bounding box (`UpdateRect`): the buffer is zero
  between two slots queued in the same frame. imlui's two renderers do; several stock ImGui backends
  (`imgui_impl_sdlgpu3`, `imgui_impl_dx12`, `imgui_impl_vulkan`) upload the bounding box, so a new renderer must
  upload the rects, or the atlas must be turned off for it.
- **Slot reuse.** A slot freed by an image that goes (evicted, idle, trimmed, refreshed) is used again only two frames
  after the frame it was freed in: draw lists of that frame and the one before may still sample it, the rule a
  released texture follows (it is destroyed after the next frame).
- **Compaction.** A page is released when its last image goes, so without more, one image keeps a whole page:
  measured with the cache (`ImageCache` alone, 15 images of their own first), dropping 90% of 300 icons at random
  left 3, 7 and 12 pages held for 48, 64 and 96 px where 1, 1 and 2 were needed (2, 6 and 10 MiB kept for nothing);
  of 1000 icons, 9, 17 and 34 MiB; keeping one icon a page, every page stayed. A window of 60 scrolling over a long
  list wasted a page or two (freed slots are reused). So `compactAtlas()`, after `evict()` in `collect()`.
  - **When.** Once an image left a page that still holds others (and there are two pages at least), and only after
    the atlas has been quiet for `atlasQuietSeconds` (1 s of the app clock: no image went into a page or left one)
    and two frames have passed since the last change (so the slots freed can be used). Images leave pages mostly
    while a list scrolls or a filter is typed in, when a frame must not hitch, and those images may come back moments
    later; there is little to win then (a page or two, above). Frames are on demand, so the wait is one frame request
    timed for the period's end (`requestFrameAfter`), made again only once that frame came (`sweepIdle()` and
    `trim()` make it too): an app that renders no frames compacts a second after its images went.
  - **What.** It takes the page with the fewest images and tries them on a copy of the other pages' room, in the
    order `placeInAtlas()` takes pages. When they all fit, it moves them, `atlasMovesPerFrame` (8) a frame, and the
    page is released with its last one; then it looks again in the next frame, while the atlas stays quiet. When they
    don't fit nothing moves, and nothing runs again until another image leaves a page. An image that goes into a page
    or leaves one during a compaction stops it after the move in hand until the next quiet period (the next look
    starts from the pages as they are then).
  - **Pixels.** A page keeps no CPU copy, and copying between textures isn't in ImGui's texture protocol (a GPU copy
    would be code in every renderer), so a moved image is decoded again from its file. With `setAsync(true)` (the
    engine's) on the background pool, as a new image is: the `collect()` that finds the page starts the decodes,
    their results come back as a new image's do (a frame requested for them), and a later quiet `collect()` moves
    them; a result whose image went meanwhile is dropped with it. Measured in a release build (icon-like PNGs with
    alpha of 48 to 96 px, a 96 px JPEG, from a directory mount): a move costs the main thread 15 to 20 us (writing the
    slot, a frame's 8 about 0.15 ms, at worst 0.3 ms), the collect() that starts the decodes 20 to 35 us. Decoded on
    the main thread (without async: tests, tools) a move is 150 to 300 us (at worst 0.7 ms), most of it the file's read and
    time (about 100 us, up to 0.5 ms; the decode is 17 to 56 us), 8 of them 1.2 to 2.5 ms (at worst 6 ms), which is why the engine's are decoded on the pool.
  - The moved image is written into its new slot like a new image (an update rect of the new page) and its old slot
    freed with the two-frame rule. Elements look their image up every frame (`texture()`, `uvMin()`, `uvMax()`), so
    the next frame draws from the new place, and the frames before drew from the old one, which stays until they are
    drawn. An image whose file changed (another size, another time, gone) isn't moved, and its page is no longer
    looked at (`stuck`) until it goes. After the moves, the cases above held the pages needed (one page of 96 px
    icons left over in the scrolling case, whose images didn't fit the others' room). `atlasMoveCount()` counts the
    moves; they aren't decodes in `decodeCount()`.
- **Budget.** `bytes()` and the budget count an image's pixels whether it is in a page or not; a page's empty space
  isn't counted. `textureCount()` counts pages as textures; `atlasPageCount()` and `atlasImageCount()` say how many
  pages and images there are.
- **Off.** `ImageCache::setAtlas(false)`, the root `ApplicationWindow`'s `imageAtlas = false`: new images get
  textures of their own; images already in pages stay in pages (compaction still moves them) until they go, and a
  page with its last one.
- **Device loss.** The backend's restart path calls `clear()` before its first frame, which drops every image and so
  every page (a page made again by ImGui after the backend destroyed it has nothing to upload, and is never given new
  images).
- `image_atlas_test` covers it, including a rasterized comparison (an image in a page draws as with its own texture,
  scaled up and down; without the gutter, neighbours bleed in), 330 icons of 48 and 64 px taking 20 textures (15 of
  their own, 5 pages) instead of 330, and compaction: 7 pages left with an image each end as one, two pages that
  don't fit in one move nothing, an image whose file changed isn't moved, and a moved image's rasterized frame is the
  same as before its move; nothing moves while images keep coming and going (a scroll), and it compacts a quiet
  period after; one frame is asked for at the period's end; an image that arrives mid-compaction pauses it; moves
  decoded on the background pool, and an image that goes while its move decodes.
- **A user's file** (`imlui.platform.file_address`: a full path, a `content://` address; the one place that tells them from a
  resource's name, for `Video` and the audio feature too) is an image as any, under its address, in the atlas when it is small,
  within the budget. What differs, as it is large and not the app's own:
  - **Its size here.** `get(name, shown)` says how large it is drawn. `imageReduction()` makes of it a power of 2, the
    largest that leaves a pixel for each on screen (between 1 and 2 of them a side, the GPU's filter does the rest), or more when a side is longer than the
    device's textures. `decodeImage()` averages each square of pixels on the worker,
    turning the picture upright in the same pass (EXIF, `reduceUpright`), then frees the whole one. stb_image has no scaled
    decode of JPEGs, so the peak is the whole picture's: its pixels and the decoder's planes.
  - **Another size.** Shown larger than it is kept, it is decoded again; shown smaller by every place for the idle time, too.
    Powers of 2, so a size that animates decodes a few times, not at every frame. The largest place counts, the frame before's too.
  - **In place.** Such a decode, and one for a changed file, comes back beside the image there is; `replaceReloaded()` puts it in its
    place in `collect()`, between frames, as this frame's draw lists refer to the old texture. So nothing flickers. When
    a decode for another size fails, the old one stays, and it is tried again after 25 s.
  - **Its changes.** `readFileAddress()` gives a stamp (time and size; on Android from the descriptor, `fstat`), and reads
    nothing when it is the known one. An `Image` asks for that check when it starts to show a source; `Image:reload()`
    is `ImageCache::reload()`, which reads in any case. The hot-reload scan leaves such files alone (`refresh()`), so a dev
    build behaves as a shipped one.
  - **What is read.** A regular file (a pipe could block a decode worker for good), whole, once its first 64 bytes are a PNG's or a JPEG's.
    An app's icons share the two decode workers with it: files on a drive that doesn't answer hold them up.
- A failure (missing file, not an image) is cached too and reported once. One that may pass (reading or decoding threw,
  such as for want of memory) is tried again when the image is drawn 1, 5 and 25 s later (`ImageCache::retryDelays`),
  then kept.

**Async decoding.** `ImageCache::setAsync(true)` moves decoding to the background pool's decode lane
(`BackgroundLane::Decodes`, newest request first). `get()` then returns an image that is `loading()` at once. The main
thread makes the textures when results arrive and a frame is requested. `waitForPending()` blocks until in-flight
decodes are done, for tests and tools without a frame loop. The default is synchronous.

**Refresh and budget.**

- `refresh()` drops changed images. An uploaded texture is destroyed by the backend after the next frame. An image
  still loading is left alone: its decode reads the file's time (on the worker, not the main thread) before its
  bytes, so a change made during the decode is caught by the next refresh.
- Decoded pixels are kept within a byte budget (`ImageCache::setBudget`, default `defaultBudget` = 64 MiB, `0` for
  no limit). The root `ApplicationWindow`'s `imageCacheBudget` prop sets it. `collect()` evicts the least recently
  drawn images, never one drawn in the current or previous frame. 64 MiB is about 8 full-HD images or 13 heroes of
  1920 x 620 (a game library's details pane), enough for a page and what the user goes back to. It was 256 MiB, then
  128: the CPU copy is freed once the texture is uploaded, but the texture still costs the process memory, about
  twice its pixels with Direct3D 12 and 1.3 times with OpenGL (measured on an app with many images, an NVIDIA driver: 11 MB of
  images took 25 MB and 14 MB). Released images give it back with Direct3D 12; OpenGL's driver keeps it.
- Images not drawn for an idle time are released within the budget too (`ImageCache::setIdleSeconds`, default
  `defaultIdleSeconds` = 30 s, `0` for never; the `ApplicationWindow`'s `imageCacheIdleSeconds` prop). `collect()`
  does it after each frame; while the app renders no frames, the Engine's wait also ends at
  `secondsUntilIdleSweep()` and calls `sweepIdle()`, which asks for the one frame in which the backend destroys the
  textures. Sweeps are at least a quarter of the idle time apart (images running out one after another go
  together), and images drawn in the last two frames (on screen in an idle app) don't count, so an idle app showing
  images never wakes for them.
- Memory goes back: an evicted, cleared or refreshed image's texture is released through ImGui's texture list
  (`WantDestroyNextFrame` -> `WantDestroy` at the next `NewFrame` -> the OpenGL or SDL_GPU backend destroys it in
  that frame's draw, `UnusedFrames > 0` -> `Destroyed` -> `collect()` unregisters and deletes it); the CPU pixels go
  right after the upload, or with the texture when it was never uploaded. `image_test`'s
  `EvictionGivesTheMemoryBack` measures it: 30 decoded 1920 x 620 images (+136 MiB private bytes) released by the
  idle time bring the process back within a few MiB of where it was.
- `decodeImage` rejects an image too large to decode safely (`maxImageBytes`, half that for progressive JPEGs,
  16-bit and interlaced PNGs) from its header, before decoding, and limits stb_image's allocations to what the size
  in the header takes: a PNG's image data may inflate to any size, whatever the header says (details:
  `imlui.image.decode`).
- An image with a side longer than the device's textures can be fails with an error too (`setMaxTextureSize`, which the
  Engine connects to `Window::maxTextureSize()`). OpenGL says how long that is. SDL_GPU doesn't: 16384 for Direct3D 12 and
  Metal, and `GpuBackend` asks Vulkan itself the first time an image is longer than 2048.
- Failures are capped (`ImageCache::maxFailures`), so a script making up missing names can't grow the cache.
- An evicted image is decoded again by its next `get()`.
- A resource's decode isn't scaled to the drawn size: one texture (or atlas slot) per name is shared by every element
  showing it.
- A reference from `get()` is valid until the end of the frame, or until `refresh()` or `clear()`.
- `smooth = false` uses the backend's `DrawCallback_SetSamplerNearest`/`Linear` draw callbacks.

Lifecycle details (tickets, cancellation, shutdown order) are in `imlui.image.image_cache`.

**A picture that changes all the time** (a video's frames, a camera's preview) is a `StreamTexture`
(`imlui.image.stream_texture`), which has nothing to do with the cache, its budget or its atlas.

- `setFrame(pixels, width, height)` takes the caller's RGBA buffer as the texture's pixels, queues one upload of the
  whole (however many frames came since the last) and returns the buffer it replaces, so a running stream allocates
  nothing and imlui copies nothing but into the renderer's upload memory. It asks for no frame.
- The pixels stay while they are shown, unlike an image's: a lost device gets its texture again from them, and the
  headless rasterizer reads them.
- Another size is another texture. One let go (then, or with the stream) follows the images' rule:
  `WantDestroyNextFrame`, destroyed by the renderer in the next frame, deleted before the one after, two frames it asks
  for itself. The module looks after it in hooks of the ImGui context (before a frame, and when the context goes), so the
  Engine doesn't know of streams and a program without one has none of this code. `StreamTexture::retiredCount()` and
  the cache registry's `image.streams.released` say how many wait.
- `setMaxTextureSize` is `ImageCache`'s: a frame longer on a side is an error, and the one before stays.

### Resource manifests

What a resource package holds is described in Lua, like Qt's `.qrc` files. A **manifest**, by convention named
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

- `files`, `include` and `exclude` take a string or a list. A group needs `files`, `include` or both. The result is
  their union, sorted. `exclude` filters only what `include` matched; explicit `files` are always kept.
- Patterns: `*` matches any characters but `/`, `?` one character but `/`, `**` any characters including `/`. As a
  whole segment, `**/` also matches no folder (`**/*.lua` matches `main.lua` and `ui/Card.lua`).
- Files added later that match a pattern are picked up on the next build. Only the folders a pattern can match under
  are scanned (`ui/icons/*.png` scans `ui/icons/`).
- The scan doesn't descend into links to folders, and a linked file must lead to a file under `base`. A dev build's
  folder mount applies the same rule.
- The manifest itself is never matched by a pattern. List it in `files` to embed it.
- Listed files and an `include` pattern's leading folder must be spelled as on disk, case included (`Main.lua` for
  `main.lua` is an error). Otherwise a case-insensitive file system would embed a name the dev folder mount doesn't
  serve. Win32 aliases (a trailing `.` or space, 8.3 short names) are errors too.
- Every path stays under `base`. Errors include a `..` segment, an absolute path, a `\` or `:`, a missing listed
  file, an unknown field, a wrong type, invalid UTF-8, a missing or malformed `prefix`, a group that selects nothing,
  and a `compress` entry that isn't one of the group's files. Errors name the manifest and, in a list, the group
  (`resources.lua: group 2: 'prefix' is required`).
- The manifest runs in a sandbox: the base library only, no `io`, `os`, `require`, `string`, `debug`, `load` and the
  like, and no bytecode. It is limited in instructions and memory, so an endless loop fails the build instead of
  hanging it (details: `imlui.tools.resource_manifest`).

The tools evaluate manifests at build time (`imlui.tools.resource_manifest`, with `imlui.resources.glob`) through the
`lua` wrapper module. That wrapper is its own library (`imlui_lua`) because `imlui_rc` can't link the `imlui` library
it embeds files into.

The library's manifest is `src/resources/resources.lua`:

its own folder (`base = "."`) at `imlui:/`, excluding the manifest, the icon's source art `icon/icon.jpg` and the
executable icon `icon/icon.ico`. It has no fonts: every text face is a skin's, every icon font an icon pack's.

Each add-on skin has a manifest of its own, embedded into the skin's target, so a program that doesn't link the skin
carries none of its files ([Add-on skins](#add-on-skins)). Material's is `src/imlui/skin/material/resources.lua`:
Roboto Regular and Medium, their arrows and the licenses; Fluent's is `src/imlui/skin/fluent/resources.lua`: Selawik Regular and
Semibold, their companions (Noto Sans, arrows) and the licenses. Both come from `external/fonts/` and go to `imlui:/fonts/`, the names their designs use (two
packages at one mount point are two mounts: each serves its own files). Material Icons and Fluent UI System Icons are
the icon packs `material`'s and `fluent`'s, in manifests of their own ([Icon packs](#icon-packs)). A skin's manifest
lists its files (`files`, no pattern), so the modules next to it are never picked up.

`src/resources/` holds resources only, so no pattern can pick up a `.cpp` or `.cppm`. There are two test manifests:

- `tests/data/smoke_app/resources.lua`: the smoke app. Embedded into `imlui_smoke_host`, into the tests twice (forced
  embedded and forced not embedded), and packed into `smoke_app.pak` for the dev/shipped parity test `smoke.modes`.
- `tests/data/smoke_pak.lua`: the test archive.

An app has its own manifest the same way, in `src/resources/` next to its scripts (see
[Getting started](getting-started.md#using-imlui-in-your-app)).

### Embedding and archives

`imlui_add_resources(<target> <manifest> [NAME <name>] [EMBED ON|OFF])` (`cmake/ImluiResources.cmake`) embeds a
manifest's files into a target, when the build embeds (see [Embedding or not](#embedding-or-not) below). `NAME`
defaults to the manifest's folder name (lowercased, other characters as `_`).

At build time the `imlui_rc` tool (`tools/`) writes into the build tree:

- `<name>.bin`: the stored bytes of every group, back to back;
- the module `imlui.embedded.<name>`, which pulls the blob in with `#embed` (a clang extension; its warning is
  silenced only around that line) and holds one table of `EmbeddedMount::Record`s per group.

The module exports:

- `imlui::embedded::<name>::packages()`: a `std::vector<ResourcePackage>`, one per group in manifest order. Each has
  its mount point, its `EmbeddedMount` (created on first use and shared) and its `selection`. With
  `IMLUI_DEV_PATHS=ON` (`imlui_rc --dev-paths`) it also has the group's absolute `base` folder as dev source folder;
  with `OFF` that is `""`, so a release binary holds no source paths. Hosts pass it to `defaultConfig`.
- `mount(Resources&)`: mounts every group's files at its mount point.

A mount's origin is `embedded '<name>'`, or `embedded '<name> (<mount point>)'` when the manifest has several groups.

**Dependencies** come from the tools, not configure-time globbing. `imlui_rc` writes a dependency file (`<name>.d`)
listing the manifest, every embedded file and every scanned folder, so editing the manifest or a file re-embeds. Ninja
on Windows can miss a file added to a scanned folder (NTFS updates folder times lazily), so the custom target
`imlui_resources_<target>_<name>_list` runs `imlui_rc --list` on every build. It rewrites the file list only when the
set of files changed. Outputs are rewritten only when they change, so touching a file rebuilds nothing. Each output is
replaced atomically, so an interrupted run never leaves a truncated blob (details: `imlui.tools.source_files`,
`replaceFile`).

#### Embedding or not

The CMake option `IMLUI_EMBED_RESOURCES` decides whether `imlui_add_resources` embeds. Its default is the opposite of
`IMLUI_DEV_PATHS`: dev builds don't embed, release builds (`-DIMLUI_DEV_PATHS=OFF`) do. A dev build reads every file
from the source folders anyway, so embedding would only make each edit re-embed, recompile and relink.

Without embedding, `imlui_rc --source-dirs` generates the same module with the same `packages()` and `mount()`, but no
blob. Each package has its mount point, `base` folder and selection, and `files` is null. The module depends on the
manifest only, so editing, adding or removing a resource file needs no build at all (`ninja: no work to do`), and hot
reload picks it up. Changing the manifest regenerates the module.

- `EMBED ON|OFF` overrides the option for one call. The library's `imlui_smoke_host` always embeds, so its smoke test
  runs it alone in every configuration.
- Not embedding needs `IMLUI_DEV_PATHS=ON` or `IMLUI_PACK_RESOURCES=ON`, since the source folders or the archives are
  then the only copy. `IMLUI_EMBED_RESOURCES=OFF` with both `OFF` is a configure error, and so is `EMBED OFF` with
  `DEV_PATHS OFF` and `PACK OFF` (which default to the options). `IMLUI_EMBED_RESOURCES` and `IMLUI_PACK_RESOURCES`
  both `ON` is a configure error too.
- `imlui_add_pak` always packs.

#### Packed builds

With `IMLUI_PACK_RESOURCES=ON` (the `clang-pak` preset: Release, `IMLUI_DEV_PATHS=OFF`, `IMLUI_EMBED_RESOURCES=OFF`),
each `imlui_add_resources` call that doesn't embed also writes the manifest's files to `<name>.pak` next to the
executables (`imlui_add_pak` with that output; the target depends on it), and `imlui_rc --packed` generates a module
with the mount points alone: `files` null, no source folder, no selection, so no absolute path. The executable carries
no files, and its archives can be replaced without relinking it.

- `defaultConfig()` mounts the archives with every other `*.pak` next to the executable (`mountPaks`, which reports
  the mount points it mounted). A package without files and without a source folder must be under one of them;
  otherwise an error names it, as for a missing source folder.
- The module's `mount()` opens `<name>.pak` in the executable's folder (`platform::executablePath()`), on Android in
  the APK's assets (`PakMount::openAppAsset`), and mounts it at the mount point it stores, logging an error when it
  can't.
- On Android `imlui_add_app` puts the archives into the APK's `assets/`, stored uncompressed: each
  `imlui_add_resources` call that packs adds its archive to the target's `IMLUI_PAKS` property, and the APK takes the
  app target's and the library's (read at generate time, so the order of the calls doesn't matter).
- Several targets may pack one manifest under one name (one archive serves them all); another manifest under a name
  already packed is a configure error. An explicit `EMBED ON` (`imlui_files_install`, the test host) still embeds.
- With `IMLUI_DEV_PATHS=ON` too, the module names the source folders (`--source-dirs`) and the archive is written as
  well: the folders win, the archive is what would ship.
- Shipping means copying the executable with its `*.pak`: the smoke and package tests copy the `.pak` files with the
  executable, so in this preset they check that the archives are enough.
- Generated files go to `imlui_resources/<target>/` in the current binary folder, so two targets may generate a
  module of the same name (as the library's two variants below do).

**Compression** (`imlui.tools.resource_encoding`, shared by both tools). A file is stored as one zstd frame (level 19)
when it is at least 64 bytes, its extension isn't an already-compressed format (PNG, JPEG, zstd, zip, ...), and
compression saves at least 10 %. Otherwise it's stored as is. `compress = { [path] = true|false }` overrides the rule
per file. `imlui.lua` shrinks to about a third, the fonts to about half. Level 19 is slow, so the tools cache each
file's encoded form between runs (`<name>.cache/` for `imlui_rc`, `<depfile>.cache/` for `imlui_pack`). A rerun
encodes only changed files and writes the same bytes as a run without the cache (details:
`imlui.tools.encoding_cache`).

The library embeds its own files this way (`src/resources/resources.lua`, module `imlui.embedded.imlui` with two
packages), and so does every app (its `src/resources/resources.lua`, as `app:/`) and the test host `imlui_smoke_host`
(`imlui.embedded.smoke_app`).

The library's files live in their own targets, not in `imlui_core`, so they come in two variants that share one
compiled `imlui_core` (`src/CMakeLists.txt`). `imlui_core` declares `defaultConfig()`, the only function that uses
them. `src/imlui/app/default_config.cpp`, an implementation unit of `imlui.app.config`, defines it next to the
generated module in each variant:

| Target | Embeds | Linked by |
|---|---|---|
| `imlui` (alias `imlui::imlui`) | as `IMLUI_EMBED_RESOURCES` says, with source folders as `IMLUI_DEV_PATHS` says; the module is public (the tests import it) | everything in the build tree: the tests, the tools that need the library, an app that adds imlui as a subproject |
| `imlui_files_install` (with `IMLUI_INSTALL=ON`) | always, without source folders; the module is private | nothing in the build: installed as `imlui::imlui_files`, which the installed `imlui::imlui` links |
| `imlui_skin_fluent` (alias `imlui::skin_fluent`) | Fluent's files (`imlui.embedded.imlui_skin_fluent`, private), as `IMLUI_EMBED_RESOURCES` and `IMLUI_DEV_PATHS` say | the programs that choose Fluent ([Add-on skins](#add-on-skins)) |
| `imlui_skin_fluent_files_install` (with `IMLUI_INSTALL=ON`) | Fluent's files, always, without source folders | nothing in the build: installed as `imlui::skin_fluent_files`, which the installed `imlui::skin_fluent` links |
| `imlui_icons_material`, `imlui_icons_fluent` (aliases `imlui::icons_material`, `imlui::icons_fluent`) | the pack's font, codepoints and license (`imlui.embedded.imlui_icons_<name>`, private), as `IMLUI_EMBED_RESOURCES` and `IMLUI_DEV_PATHS` say | the programs that link the pack ([Icon packs](#icon-packs)) |
| `imlui_icons_<name>_files_install` (with `IMLUI_INSTALL=ON`) | the pack's files, always, without source folders | nothing in the build: installed as `imlui::icons_<name>_files`, which the installed `imlui::icons_<name>` links |

So in a dev build, editing the DSL (`src/resources/imlui.lua`, its parts) re-embeds `imlui_files_install` only. `imlui`,
the tests and the tools have nothing to rebuild. `imlui_core` never refers to the files (an app calls `defaultConfig()`
in the files' target, which calls `defaultConfigWith()` in `imlui_core`), so a single-pass linker gets the libraries in
a working order.

**`.pak` archives** (`imlui.resources.pak_format`) use the same encoding. The layout, with little-endian integers:

| Part | Contents |
|---|---|
| Header | `IMLUIPAK`, u32 version (1), u32 file count, u32 length + the mount point (`app:/`) |
| Index | per file: u32 length + path, u64 offset (from the start of the archive), u64 stored size, u64 size, u32 flags (bit 0: zstd) |
| Blobs | each file's stored bytes |

`parsePak` validates everything before use: the magic and version, a canonical folder mount point, normalized unique
paths, blobs inside the archive and not overlapping, and caps on path and mount point length and total sizes. A
truncated, corrupt or hostile archive is rejected with a reason instead of being read out of bounds (details:
`imlui.resources.pak_format`).

Building archives:

- `imlui_pack [--depfile <file>] <out.pak> <manifest>` builds one from a manifest.
- `imlui_add_pak(<name> <manifest> [OUTPUT <file>])` does it from CMake. The default output is `bin/<name>.pak`, next
  to the executables (`bin/<config>/<name>.pak` with a multi-config generator). It is tracked like
  `imlui_add_resources`: a dependency file and the list target `<name>_list`.
- `writePak` refuses what the reader would reject, and `imlui_pack` replaces its output atomically, so a failed run
  never leaves a partial archive.
- `imlui_pack <out.pak> <mount point> <base folder> [file...]` still builds one by hand.

An archive has a single mount point, so **the groups of a manifest packed into one archive must share their prefix**.
The archive is mounted at the deepest folder holding every group's mount point, and each group's files are stored
under their folder below it (`tools::mergeGroups`). For example, a manifest with groups at `imlui:/` and
`imlui:/fonts/` packs into one archive at `imlui:/` holding `imlui.lua` and `fonts/Roboto-Regular.ttf`. Groups with
different prefixes, or two groups putting a file at the same name, are an error: use one manifest per prefix. A
per-entry mount point wasn't worth a format change, since a prefix-wide archive already covers every folder.

## Skins

Elements don't draw their controls themselves. They call the **active skin**: `skin().button(...)` draws a
`Button`, `skin().buttonSize(...)` is its intrinsic size.

- `Skin` (`imlui.skin.base`) has one pure virtual draw function and one pure virtual size function per control
  (begin/end pairs for containers), the chrome hooks, `scrollFocus(dl, a, b)` (a focused scroll view's mark, where
  ImGui's own frame doesn't show) and `focusRing(dl, a, b, radius)` (the ring the renderer draws
  around a focused element with a pointer prop, `imlui.ui.pointer_props`). Only `tokens()` has a default
  (`designTokens(theme())`). The base class draws nothing: the library has no look of its own.
- Every skin is an add-on ([Add-on skins](#add-on-skins)): `MaterialSkin` (`imlui.skin.material.material_skin`, in
  `imlui_skin_material`) implements every control with the Material controls (the `md::` widgets,
  `src/imlui/skin/material/`), `FluentSkin` (`imlui_skin_fluent`) with Fluent's. Neither is final: a skin that keeps
  most of one look derives from that skin and overrides what it draws differently (the tests' `"flat"` skin derives
  from `MaterialSkin`), linking its target. **A design's data has no fallback** either and lives in its folder
  (Material's in `src/imlui/skin/material/`, Fluent's in `src/imlui/skin/fluent/`; see Designs below).
- The registry makes `"material"` (when the build chose it) from `MaterialSkin` with `material::design()`
  (`imlui.skin.material.design`), the peer of `FluentSkin` and `fluent::design()`: each design has its own folder,
  target, class and design module. A factory that makes no skin gets the default design's skin instead, and when that
  fails too, a `NullSkin` (in the registry's private part) that draws and measures nothing, with an error logged.
- Apps add skins with `registerSkin(name, factory)`, or a whole design with `registerSkin(name, design, factory)`
  ([Skins](extending.md#skins)).

**What goes through the skin** is every call that decides a look (shape, colors, metrics, natural size):

| Group | Skin functions (all done) |
|---|---|
| Buttons | `button`/`buttonSize`, `iconButton`/`iconButtonSize` |
| Selection | `checkbox`/`checkboxSize`, `radio`/`radioSize`, `switchToggle`/`switchSize`, `chip`/`chipSize`, `segmented`/`segmentedSize` |
| Ranges | `slider`/`sliderSize`, `progress`/`progressSize`, `circularProgress`/`circularProgressSize`, `refreshIndicator`/`refreshIndicatorSize` (a ScrollView's pull to refresh) |
| Inputs | `textField`/`textFieldSize` (with an `opener`: a date or time field, whose calendar and time list are the `calendar` feature's look), `spinBox`/`spinBoxSize`, `dropdown`/`dropdownSize` (the color field is the `colorpicker` feature's look) |
| Lists and menus | `listItem`/`listItemSize`, `expander`/`expanderSize`, `menuItem` (`MenuItemOptions`), `beginMenu`/`endMenu` (menu-bar menus and submenus), `beginSplitMenu` (a `split` submenu's row, `SplitMenuResult`; `endMenu` after it), `beginAnchoredMenu`/`endAnchoredMenu` (a `menu` prop's dropdown) |
| Navigation | `tabs`, `navigationItem`, `navigationBarItem`, `navigationRailItem` (each with its size; the rail item's also by its label, `navigationRailItemSize(width, label)`: a long one wraps to two lines, which a skin of its own may leave to the one-argument size), `navigationBarSize` (the NavigationBar's container), `beginModalDrawer`/`endModalDrawer` |
| Containers, messages | `beginCard`/`endCard`/`cardSize`, `beginDialog`/`endDialog`, `beginBottomSheet`/`endBottomSheet`, `snackbar`, `tooltip` (the renderer's `tooltip` prop) |
| Others | `divider`/`dividerSize`, `verticalDivider`/`verticalDividerSize` (a `Divider` with `vertical`), `brokenImage` (an `Image`'s placeholder for a missing or undecodable file) |
| Tokens | `tokens()`: the skin's metrics (`SkinTokens`); `MaterialSkin`'s forwards make them the `md::` widgets' tokens for the call |
| Focus | `focusRing(dl, a, b, radius)`: the focus indicator the renderer draws around an element with a pointer prop (Material's ring, Fluent's `drawFocusRect`) |
| Element chrome | `applicationBackground`, `windowChrome`, `windowShadow`, `scrollViewRounding`, `navigationBarColor`, `navigationRailColor`, `topAppBarChrome`, `titleBarChrome` and `captionButton` (a TitleBar's), `separatorTextColor`, `linkColor`, `snackbarTiming`, `dialogActionsChrome` ([Element chrome](extending.md#element-chrome)) |

The engine's error overlay draws its buttons through the skin too.

**What stays a direct call into the core** decides no look. The core's control toolkit has no Material in it, each
part in a namespace of its own:

- the drawing helpers, `imlui::draw` (`imlui.draw.primitives`: `fillRoundRect`, `strokeRoundRect`, `fillCircle`,
  `strokeCircle`, `hLine`, `vLine`, `fillAreaBelow`, `drawIcon`, `drawShadow`, `drawText`, `measure`; the Canvas
  painter uses them, and `imlui.draw.gradient` and `imlui.draw.curves` for its polygons, gradients and curves);
- the `Text` and `Icon` items and rich text, `imlui::text` (`imlui.text.*`: `text::text`/`textSize`,
  `text::icon`/`iconSize`, `RichText`, `TextLayout`, `TextSpan`, `markdownSpans`, `fitRowText`);
- motion, `imlui::motion` (`imlui.runtime.animation`: `animate`, `tween`, `spring`, `animateColor`, `jumpTo`,
  `forget`, `CubicBezier`, `Easing`);
- placement, `imlui::layout` (`imlui.runtime.placement`: `itemWidth`, `windowWorkArea`, `bleedIntoSafeArea`,
  `reserveBottomEdge`, `overlayBottom`);
- the behaviour every skin's controls share, `imlui::widgets` (`imlui.widgets.*`: a field's frame and input
  (`widgets::field::FieldFrame`, `textFieldInput`, `spinBoxInput`), a slider's keys (`sliderKeys`, `sliderRange`), a
  card's, dialog's, drawer's and bottom sheet's window (`widgets::beginCard(id, CardStyle, ...)`, `beginModal`,
  `beginModalDrawerWindow`, `beginBottomSheetWindow`), the menu box, anchored popups, the color picker's body
  (`colorPickerBody`, imlui's picker `colorPicker`), the calendar's days, a chip's dismiss keys (`dismissKeyPressed`), `navButton` and
  `focusVisible`, `scopedWindowName`, the constants (`draw::hugeExtent`, `maxIconPixels`) and the widgets' own
  stacks: the surface stack (`pushSurface`/`popSurface`/`surfaceColor`), and `cardDepth`/`surfaceDepth` with their
  restores).

The vocabulary types (`ButtonVariant`, `TextFieldOptions`, `BottomSheetOptions`, ...) are the skin functions'
parameter types. They belong to no skin: `imlui.controls` declares them in namespace `imlui`, below the widgets and
the skins, which both import it. Types that come with a shared behaviour (`widgets::SliderRange`,
`widgets::HexField`, `widgets::AnchoredPopup`, `widgets::ModalDrawerFrame`) stay with their
functions in `widgets::`.

**Controls inside a composite are the skin's too.** A Material composite draws other controls inside: the
snackbar's close button and the spin box's steppers (`iconButton`), the dropdown's menu and rows (`beginAnchoredMenu`/
`endAnchoredMenu`, `menuItem`), the color field's hex box (`textField`). The `md::` widgets can't ask `skin()` (the skin
imports them), so they ask `md::NestedControls::current()` (`imlui.skin.material.nested_controls`), an interface of
those controls whose own bodies are the `md::` widgets. `MaterialSkin`'s forwards to the composites push the skin
behind it for the call (a `NestedScope` in its private part, calling its virtual functions), as they push its
tokens. So a skin that overrides `iconButton` restyles the spin box's steppers too, with the same IDs (`##dec`,
`##inc`, `##snack_close`, `##it`, `##hex`), and under Material nothing changes. An `md::` composite called outside a
skin's forward nests Material's controls. A skin can still override a composite whole: `FluentSkin` draws its own
`snackbar`, `spinBox` and `dropdown`, which call its controls directly. The features' Material looks push the same
scopes for the `md::` composites they call (a date popup's actions, a color field's hex box), with the active skin.

**Modules.** `imlui.skin.base` holds the class, `imlui.skin.registry` the active skin and the registry (it registers the
add-on skins the program links), `imlui.skin.linked` the list of those add-ons; `imlui.skin` exports the three. The
Material skin, its controls and its design (`imlui.skin.material.*`, umbrella `imlui.skin.material`;
`imlui.skin.material.common` is what its controls share) and the Fluent skin and its design (`imlui.skin.fluent.*`,
umbrella `imlui.skin.fluent`) are add-ons with targets of their own, which `imlui_core` never imports ([Add-on
skins](#add-on-skins)). The tokens (`imlui.theme.skin_tokens`) live in the theme layer, which maps them onto
`ImGuiStyle`. `Theme` keeps the token overrides (`Theme::tokens`) like the `style` ones.

**Skin tokens.** Besides the shared `SkinTokens`, a skin declares tokens of its own as data the theme layer can read
without knowing the skin: a `TokenSchema` (`imlui.theme.theme`: the skin's name, its `TokenSpec`s, and its defaults
under a theme as `TokenResolved` values) that its `Design` points to (`Design::skinTokens`). The skin keeps a struct of
the values and a `TokenField<T>` per member (`imlui.theme.skin_tokens`: the spec, a getter and a setter) and reads the
resolved values back into it (`applyResolved`). A token override is `{name, TokenValue}` whatever skin it is for; the
theme table and the design table look a name up in the shared specs, then the design's schema (`findToken(design,
name)`), and check the value against its spec (`tokenValueProblem`). `resolveSkinTokens(theme)` gives the values: the
schema's defaults, the design's both-mode and mode overrides (`DesignSection::tokens`), the theme's; colors are
resolved against the theme's final scheme there (`imlui.theme.scheme_color`, split from `color_spec` so the theme
layer can resolve a spec against a scheme that isn't in effect). `applyPendingTheme()` keeps the result for the theme
it applies (`skinTokenValues()`, with its schema and `themeGeneration()`), before the skin is told: Material's
`themeLook()` and Fluent's `colorsFor(theme())` copy it into their structs once per theme, so drawing does no lookup
and no Lua. The schemas are listed for `tokensOf()` (`imlui.lua.theme_table`'s `pushTokenList`) and the generated
`skin_tokens.lua` (`luaSkinTokenDefinitions(tokenSchemas())`); the skin test kit's DeclaredTokens and TokenDefaults
check every one.

**Designs.** What the theme layer draws with besides the skin is a `Design` (`imlui.theme.theme`), registered by name
(`registerDesign`, or with its skin through `registerSkin(name, design, factory)`):

| `Design` member | Used by | Material's (`material::design()`) | A default `Design{}` (neutral) |
|---|---|---|---|
| `base`, `label` | `designNames()` (Lua's `designs()`): what a design was built on, the name a settings page shows | none, `"Material"` | none, the name |
| `both`, `light`, `dark` (`DesignSection`: seed, roles, ImGui colors as color specs, token overrides) | `imlui.theme.theme_for` (`themeFor`, `designSeed`, `applyDesignColors`), which `theme_table` calls: a theme made from the design starts from them, the mode's over both, specs resolved against the scheme it generates; the tokens through `designTokens` and `resolveSkinTokens` | `both.seed` `#6750A4` (`material::seed`) | none: the `Theme`'s own |
| `mode`, `shape`, `spacing` | `theme_for` (`designDark`, `applyDesignMetrics`): the default mode, shape scale and spacing of a theme made from the design | none | none |
| `tokens(theme)` | `designTokens(theme)` (with the design's `both` and mode tokens and `Theme::tokens` over it): `Skin::tokens()`'s default, the designs' ImGui styles | `material::tokens()`, `overlayRadius` = `shape.extraLarge` | `SkinTokens{}` |
| `skinTokens` (`TokenSchema*`) | `resolveSkinTokens(theme)`, `skinTokenValues()`: the skin's own tokens ([Skin tokens](#skins)) | `material::tokenSchema()` (`MaterialLook`) | none |
| `typeScale` | `applyPendingTheme()` → `useTypeScale` (`imlui.theme.typography`; `TypeScale` is the array of `TextStyleInfo`) | `material::typeScale()` | `baseTypeScale()`: every style 16dp Regular |
| `fonts` (`FontSet`) | `designFonts(theme)`: the design's fonts under the theme's, key by key; the default design's faces are the font library's built-in faces | `material::regularFont`, `mediumFont`: `imlui:/fonts/Roboto-Regular.ttf`, `Roboto-Medium.ttf` (the skin's files) | empty: the built-in faces |
| `iconPack` | `applyPendingTheme()` → `useIconPack` (`imlui.theme.icons`): the pack a plain icon name tries first | `"material"` | empty: the linked packs in their order |
| `icons` | `applyPendingTheme()` → `useIconAliases` with the design's aliases, then the theme's | none | none |
| `imguiStyle(theme, style)` | `applyNow()` under the `"design"` preset | `material::applyImGuiStyle`: `applySchemeStyle` + the tokens | `applySchemeStyle` |
| `style` | `applyNow()`, after the preset's style and before the theme's `style` | none | none |

**Designs from Lua.** `registerDesign(name, t)` (`imlui.lua.design_table`, `native.registerDesign`, the DSL's
`ui.registerDesign`) copies its base's `Design` (`designFor(base)`), sets the table's values over it (maps per key;
both modes' colors also remove the base's mode-section values of the same key, so they win over them as the
precedence says; `tokens` wraps the base's function with the overrides) and registers it with `registerDesign()`,
and its name with the registry as an alias of the base's skin (`registerSkinAlias(name, base)`: the skin is resolved
at registration, so the alias of an alias names the first skin). The skin resolution looks the theme's design up in
the aliases first, so `Active` remembers the skin it made, and switching between `"fluent"` and a design built on
it keeps the instance. `theme_table` accepts a design that `skinOf()` resolves (a skin or an alias). The Lua designs
belong to the script: `HostSettings::reload` saves them (`saveLuaDesigns()`), clears them (`unregisterDesign`,
`removeSkinAlias`) before the script runs, and puts them back when it fails. `registerSkin` of a Lua design's name
drops its alias (and, without a design of its own, its `Design`), and `design_table` forgets as the script's any name
that has become a skin (`luaDesignOrder()` prunes them), so a reload never unregisters a C++ design. A base whose
chain of `Design::base` names the design is refused, so `designs()`' bases never loop. The DSL's wrapper makes the theme in
effect again (`ui.__theme`) when it names the design registered, since its seed and roles were baked into that
`Theme`.

Every design sets its data; none is "empty means Material". What stays in the theme layer is design-neutral
machinery: the types (`Design`, `SkinTokens` and its token table, `TypeScale`/`TextStyleInfo`, `IconPack`), the
scheme's ImGui mapping (`applySchemeStyle`), the font library and the icon pack registry, which knows no pack by
name: the packs come from the program's `linkedIconPacks()` ([Icon packs](#icon-packs)). Material's and Fluent's
designs name their faces (Roboto, Selawik) and their packs (`"material"`, `"fluent"`).

**The built-in faces.** The library names no font. The font library's built-in faces (what a theme's unset `regular`
or `medium` draws with, and what a face that fails to load falls back to) are the default design's:
`setDefaultDesign()` and `registerDesign()` of the default design pass its `regularFont`/`mediumFont` to
`setBuiltinFaces(regular, medium)` (`imlui.theme.font_library`). Their failures are logged, not reported as the
theme's. With none (no design registered yet, a default design that names no faces) or when they fail too, text draws
with ImGui's own default font (`ImFontAtlas::AddFontDefault()`, compiled into ImGui), the last resort.

`designFor(name)` gives the default design's (`defaultDesign()`: the first skin the program's build chose) for a name
with no design, so a skin registered with `registerSkin(name, factory)` alone draws everything else as that design. The
theme layer knows no design's name nor its data: each design's data lives with its skin, Material's in
`imlui.skin.material.design`, Fluent's in `imlui.skin.fluent.design` (and `.colors`). The registry sets the default
design and registers each linked skin at static initialization (`material::addSkin()`: `MaterialSkin` with
`material::design()`; `fluent::addSkin()`: `FluentSkin` with `fluent::design()`), through the same `registerSkin(name,
design, factory)` an app calls, so a theme applied before the first `skin()` call finds them. `design_isolation_test`
checks that no source file outside `src/imlui/skin/fluent/` imports a `imlui.skin.fluent.*` module, names `fluent::` or
`FluentSkin`, or compares a design with `"fluent"`, and that none outside `src/imlui/skin/material/` imports a
`imlui.skin.material.*` module, names `material::`, `md::` or `MaterialSkin`, or says `"material"`: the library reaches
both only through `linkedSkins()`. The exceptions are the icon packs' own `linked.cppm`/`linked.cpp`
(`src/imlui/icons/<pack>/`, which say the pack's name) and the terminal skin, which is built on Material's.
Registering the design of the theme in effect applies the theme
again at the next `applyPendingTheme()`. `imlui.lua.design_table` and `imlui.theme.theme_for` name no design either
(`DesignIsolation.LuaDesignsNameNoDesign`).

**Before the designs are registered.** The registry registers the linked skins' designs before `main()`, and every entry
point of it registers them first. The theme layer still works without them (during static initialization, or in a
program that links the theme without the skins): `designFor()` gives a neutral `Design{}`, whose every part the theme
layer applies on its own (the tokens' defaults, `baseTypeScale()`, the built-in faces, no icon set, `applySchemeStyle`).
That was chosen over a copy of Material's data in the theme layer (the inconsistency this removes) and over the theme
importing the skins (the layering forbids it). Text measured before the first theme applies uses the type scale in use,
so `registerDesign()` of the default theme's design before any theme was applied makes its type scale the one in use:
from static initialization on, that is the default design's.

**Tokens under Material.** The `md::` widgets read their metrics from `md::tokens()` (`imlui.skin.material.tokens`):
the tokens of the innermost `md::pushTokens()`, else `material::tokens()` (the controls and the design are one add-on).
They can't ask `skin()` (the skin imports them), so `MaterialSkin` pushes its `tokens()` (`designTokens(theme())`,
cached per theme generation) around every forward, with a scope object in its private part. A subclass overriding
`tokens()` thus restyles the Material controls; an `md::` call outside a skin's forward draws with Material's
defaults. Other skins don't call the `md::` widgets: what they share with Material is the core's toolkit (a card's
window, a field's frame, the menu box). The pixel metrics
(`controlHeight(extra)`, `compactHeight`, `controlPadding(materialDp)`, `controlGap`, `controlIconSize`, `strokeWidth`,
`controlRounding(h)`, `overlayRadius`, `focusRingWidth`/`focusRingOffset`, `focusedIndicatorWidth`) express Material 3's
sizes relative to their token, so the defaults reproduce them exactly.

**The active skin.** The theme holds only the design's name (`Theme::design`, `theme { design = ... }`), since
`imlui.theme` can't import `imlui.skin`. `skin()` resolves the name itself, again after each `themeGeneration()` change.
An unknown name (possible from C++) logs a warning and uses the default design's skin. The generation moves only in
`applyPendingTheme()`, between frames, so a design switches at a frame's start, never mid-frame. Nothing that applies a
theme has to tell the skin. `theme_table` checks a Lua `design` against `skinOf()` (a skin, or a Lua design's alias of
one) and reports an unknown one, keeping the default design. Main thread only, like the theme.

**The Fluent skin.** `FluentSkin` (`imlui.skin.fluent.fluent_skin`, registered as `"fluent"`) draws from `look()`: a
`fluent::Look` of its `tokens()` (`designTokens(theme())`: `fluent::tokensFor(theme())` under `"fluent"`, a Fluent-based
design's own tokens under that design) and `colors()` (`fluent::colorsFor(theme())`: Fluent 2's
alias tokens over the brand ramp of the theme's seed or `primary`), both cached per `themeGeneration()`. Its overrides are one-line forwards to free functions, one module per control
family under `src/imlui/skin/fluent/` (`fluent::button(look, ...)`), drawn with the shared primitives of
`imlui.skin.fluent.common`. Under design `"fluent"` the theme draws text with the bundled Selawik and Fluent 2's
type ramp, and icons with the bundled Fluent UI System Icons (see [Fluent fonts and icons](#fluent-fonts-and-icons)).

**Keyboard navigation.**

- Every skin's clickable controls are `widgets::navButton`s (`fluent::invisibleButton` is the same). Tab and the arrow
  keys reach them, Space or Enter activates them.
- Tab always lands on a control (`imlui.runtime.tab_focus`, run by the `Renderer` around the tree). ImGui's Tab counts
  from the item with the focus, so without one (`NavId` 0 after an Escape, or of an item that isn't submitted any more or
  is disabled) it went nowhere. Before the tree, a Tab without a `NavId` gets the window's last one, and one in a child
  window with no item left moves to the window around it; after it, a Tab that found nothing is made ImGui's first Tab.
- Each draws its own focus indicator while `focusVisible()` (keyboard focus, not after a click): Material's
  `md::focusRing` (M3's focus indicator), Fluent's `drawFocusRect`.
- Inputs that are ImGui items of their own (imlui's text editor, `InputText`, menu `Selectable`s) keep ImGui's nav cursor in the theme's
  `NavCursor` color.
- A focused control and a `Shortcut` on the same key ([the rule](elements.md#shortcut)): `imlui.runtime.focus_keys`. The
  keys a control reads itself it takes with `focus_keys::take()` (`widgets::sliderKeys`: Left/Right, Home/End,
  PageUp/PageDown, while Up/Down and Tab still move the focus; `dismissKeyPressed`; the calendar's days), which makes it
  the key's owner in ImGui while the ring shows, or while no Shortcut has the key. Space and Enter ImGui's nav reads, and
  only while nobody owns them: `imlui.ui.shortcuts` doesn't ask for their routes while the ring shows on a control
  (`focus_keys::activates()`). A slider does nothing with them and says so (`focus_keys::leaveActivation()`); a row of a
  multi-select `Table` takes them with Ctrl and Shift too (`activateWith()`). A key with modifiers (the table's Ctrl+A, a
  `contextMenu`'s Shift+F10) is asked for with `focus_keys::takeChord()`: a route of ImGui's before the Shortcuts' while
  the ring shows, so the key alone stays free. After the tree `takenFromShortcuts()` tells what the Shortcuts won't get,
  which `ui.shortcuts()` leaves out (`Entry::taken`; the same while a mouse button is held, so a hint pressed stays under
  the mouse as the press hides the ring).
- A `ListItem`'s trailing button is `widgets::trailingButton()`, an item after the row's in the same group; each skin
  draws it.
- `element:focus()` (`imlui.runtime.focus_request`, `Element::focus`): the registry's element metatable has the method
  for every type. The last element asked for is kept by its id. When it renders, the `Renderer` calls
  `ImGui::SetKeyboardFocusHere()` before it, and again before an element inside it that renders in another window (a
  `Card`'s), until an item took it; when none did, the request is dropped, so it doesn't go to the next sibling. A text
  field takes it itself (`focus::take()`); so does a `SpinBox`'s number while it is edited, and one being edited does
  nothing with it. Behind a modal it waits. For the frames around a request nothing is culled
  (`focus::searching()`), as the element may be out of view. A `ListView` still builds only its range
  (`cull::outOfReach`), or a request would build every delegate of its model: an item that isn't built has to be
  brought into view first.
- A keyboard activation of a slider leaves its value alone. Only a mouse press drags.

#### Fluent motion, shadows and colors

The code behind what [The Fluent design](theming.md#the-fluent-design) and [Fluent colors](theming.md#fluent-colors)
describe.

- **Motion.** Fluent 2's duration tokens and curves are `fluent::motion` (`imlui.skin.fluent.motion`), run by
  `motion::tween(id, target, seconds, motion::CubicBezier)`. The buttons', icon buttons', tags' and segments' state
  colors fade through `fluent::fadedColors`. A surface's enter motion (a menu, a flyout, a dialog) moves the vertices
  its window drew with `fluent::beginSurfaceMotion` / `endSurfaceMotion`, on top of `imlui.runtime.draw_transform`.
- **Shadows.** `imlui.skin.fluent.shadow` draws a token's two box shadows (ambient and key) as one mesh of ten soft
  rings around the element's rounded outline (`fluent::drawShadow`, and `fluent::drawWindowShadow` for a window's own):
  each vertex takes the two layers' Gaussian blur (sigma = blur / 2) where it lies, the rings are denser near the edge,
  and nothing is drawn inside the element, which its opaque fill covers. A mesh is 280 vertices, built once per size,
  radius and token and then copied: about a microsecond a shadow (200 elevated cards in view, 0.75ms a frame before and
  0.77ms after; 1000, about 740 in view, about 0.8ms more; Material's elevation shadow has about three times the
  vertices).
- **Colors.** The alias tokens are `imlui::fluent::Colors` (module `imlui.skin.fluent.colors`):
  `fluent::colorsFor(theme)` (`imlui.skin.fluent.design`) is `fluent::colorsFor(keyColor(theme), theme.dark)` with
  the theme's Fluent tokens over it (every alias color is a token: `fluent::tokenSchema()`, the theme in effect's
  values from `skinTokenValues()`), its shadows then made from the two shadow colors (`withShadowColors`). The
  brand ramp is a `fluent::BrandRamp`, made by `fluent::brandRamp(key)` from the key `keyColor` (`imlui.theme`) picks
  (the `seed`, or a `primary` override).
- **Per-control colors.** Some colors the controls need are picked by `imlui.skin.fluent.control_colors`: the three
  button appearances (`controlColors`: accent = Fluent 2's primary button, standard = secondary, subtle = subtle; Fluent
  UI React v9's Button styles) and their checked ToggleButton fills (`toggleColors`: `brandBackgroundSelected`,
  `neutralBackground1Selected`, `subtleBackgroundSelected` at rest), a checked checkbox's or switch's fill
  (`accentToggleFill`: `compoundBrandBackground`, whatever `buttonFill` says) and glyph (`accentToggleGlyph`:
  `neutralForegroundInverted`), an unchecked toggle's outline (`strongStroke`: `neutralStrokeAccessible`) over no fill,
  and a slider thumb's ring is `neutralBackground1`. Tags pick theirs in `imlui.skin.fluent.chip` (`tagColors`).
- **Short filled fields.** The label and text positions of a Material filled field are computed by
  `md::field::filledLayout` (`imlui.skin.material.field`).

#### Fluent fonts and icons

The Fluent design looks the same on every OS: its text font is bundled with the skin, at `imlui:/fonts/` as Material's
Roboto is (`external/fonts`, listed in the skin's own manifest, `src/imlui/skin/fluent/resources.lua`, and embedded into
its target, so only a program that links Fluent carries it; [Add-on skins](#add-on-skins)). Its icons are the icon pack
`fluent`, an add-on of its own that the skin names ([Icon packs](#icon-packs)).

All three are parts of the Fluent `Design` (`fluent::design()`, `imlui.skin.fluent.design`); the theme layer applies
them as it does any design's ([Designs](#skins)).

- `designFonts(theme)` (`imlui.theme`) is the font set `applyPendingTheme()` uses: the theme's `fonts`, and the
  design's faces for those it leaves unset, under `"fluent"` `imlui:/fonts/Selawik-Regular.ttf` and
  `Selawik-Semibold.ttf` (`fluent::regularFont`, `fluent::mediumFont`). Selawik is Microsoft's open-source (SIL OFL
  1.1) font with Segoe UI's metrics.
- Selawik's file gives two glyphs made of others, `…` and `„`, the box of one part, and ImGui draws no more of a glyph
  than its box. The font library gives the atlas a copy with such boxes corrected, for any TrueType text font that has
  them (`withWholeBoxes()`, `imlui.theme.glyph_boxes`); a font without is used as it is, uncopied.
- Selawik has Latin alone (and its license reserves its name, so it ships unmodified). The letters it lacks come from a
  companion per weight, `NotoSans-Regular.ttf` and `NotoSans-Semibold.ttf` (`fluent::regularLetters`,
  `fluent::mediumLetters`): `fluent::addSkin()` gives each face its own with `setFaceCompanions(face, companions)`
  (`imlui.theme.font_library`), which merges it wherever the face is loaded, after the theme's `fallback`s, so those win.
  A `FontSet`'s fallbacks are shared by every face, so they can't give a bold face bold letters. Each companion holds
  only characters its face lacks (about 1400: the rest of Latin, Vietnamese, Greek, Cyrillic, currency signs), at the
  weight whose stems match the face's, scaled to its letter heights; `tools/fonts/subset_noto_sans.py` makes them
  ([Fonts made for the skins](development.md#fonts-made-for-the-skins)).
- The arrows are a second companion of each face, 4 KB of Inter at its weight and letter heights
  (`fluent::regularArrows`, `mediumArrows`; `tools/fonts/subset_inter_arrows.py`). Material's faces have one of their own
  (`material::regularArrows`, `mediumArrows`). Roboto has up and down alone, half as wide, so Material's companion draws
  the whole range in Roboto's place (`FaceCompanion::replacesFrom`, ImGui's `GlyphExcludeRanges` on the face): `↑↓←→`, as
  key hints write them, look alike. A theme's `fallback` that has an arrow still goes before a companion.
- `applyPendingTheme()` also switches the type scale (`useTypeScale`, `imlui.theme.typography`): Fluent 2's ramp
  (`fluent::typeScale()`) on the same `TextStyle`s under Fluent, Material 3's otherwise.
- The Fluent design's `iconPack` is `"fluent"`: Fluent UI System Icons (`imlui:/fonts/FluentSystemIcons-Regular.ttf`
  and its `.codepoints`), by Fluent's own names, at the design sizes 16, 20 and 24px: a name draws the glyph of the
  design size nearest the pixels drawn (`iconGlyph(name, pixels)`, `centered` on its ink box). The Fluent skin's
  controls draw Fluent's names (`dismiss`, `checkmark`, `chevron_down`, ...), which `FluentSkin::iconNames()` lists;
  where it calls a core helper that picks an icon (the reveal toggle, the sort arrows, the hex field), it passes its
  own names.
- The bundled icon font is a subset (the skin's names and the common icons in `tools/fonts/fluent_icons.txt`, at 16, 20
  and 24px, re-encoded from U+E000) that `tools/fonts/subset_fluent_icons.py`
  makes from Microsoft's font and those two lists.

#### System fonts

A theme may still name a font installed with the OS (no design does by itself).

- `imlui.platform.system_fonts` (`src/wrap/`) asks Windows for the font folder (none elsewhere).
- `imlui.theme.system_fonts` serves its files as `system:/fonts/<file>` through a `DirectoryMount` of its own. That
  mount isn't in the app's `Resources`: scripts don't list system fonts, and hot reload doesn't watch them.
- The font library reads `system:/` names from there, so a theme may name one in `fonts`. `systemFont(file)` tells
  whether the system has a file, `systemFontExists(name)` whether a full name is one this run can read: what
  `ui.resource.exists` answers for a `system:/` name (`imlui.lua.resources` asks it rather than the app's Resources,
  and doesn't watch the name for hot reload).
- The test harness turns system fonts off (`setSystemFontsEnabled(false)`, `HeadlessFrame::Options::systemFonts`), so
  text measures the same on every machine.
- A system font that `systemFontExists()` says no to is left out of a font set without an error (`readFont()` returns
  none and no message; the callers report only a message): a face falls back to the built-in one, a named font stays
  declared (`declaresFont()`, so no "unknown font" warning), a fallback is skipped. With system fonts on it is logged
  once at info level, with them off (tests) not at all. A design's font check (`registerDesign`) doesn't report one
  either. So a theme that names a system font runs the same, without errors, in an app on another OS and in UI tests.

**Sizes after a switch.** A design change is a theme change, so it triggers the same updates. Static properties are
synced again, intrinsic sizes come from the new skin (they are asked per frame), and sizes taken from the layout cache
are corrected by convergence. A `Row` lays out at the new sizes on the first frame after the switch.

### Add-on skins

A program registers only the skins its build names, Material included, and the first one it names is its default
design (`defaultDesign()`, `imlui.theme.theme`: `Theme::design`'s default, and what an unknown name draws with); there
is no built-in skin and no default choice. Every skin is an **add-on**, Material's as much as Fluent's: a CMake
target with the skin's modules and files that a program links only when its build chooses it, so a program carries
neither the code nor the fonts of a skin it doesn't use, however many skins there are. imlui ships two, Material and
Fluent; an app or a third party adds its own the same way ([Adding a design](extending.md#adding-a-design)).

**Found by folder.** `src/CMakeLists.txt` adds every folder under `src/imlui/skin/` and `src/imlui/icons/` that has a
`CMakeLists.txt` (icon packs first, then skins, each in name order: `_imlui_addon_folders`) and keeps their `.cppm`
out of `imlui_core`'s glob. Each folder's `CMakeLists.txt` is one line: `imlui_skin(material ICONS material)`,
`imlui_skin(fluent ICONS fluent)`, `imlui_icon_pack(material)`, `imlui_icon_pack(fluent)`. `imlui_skin(<name>)`
(`cmake/ImluiSkins.cmake`) builds the skin from its folder by convention and declares it:

| Target (for `<name>`) | Holds |
|---|---|
| `imlui_skin_<name>_core` | the modules (every `.cppm` of the folder: `imlui.skin.<name>.*`), linking `imlui_core` (an app's: `imlui::imlui`) and its `LINKS` |
| `imlui_skin_<name>` (alias `imlui::skin_<name>`) | what a program that chooses the skin links: its files (`resources.lua`, module `imlui.embedded.imlui_skin_<name>`, private) and its `.cpp` files (`linked.cpp`, an implementation unit of `imlui.skin.<name>.linked`: `<name>::addSkin()`, `packages()`, `mount()`), linking `imlui_skin_<name>_core` |
| `imlui_skin_<name>_files_install` | with `IMLUI_INSTALL=ON`: the same files, always embedded, without source folders (`imlui::skin_<name>_files`) |

These mirror the library's own `imlui_core` / `imlui` / `imlui_files_install`: one compiled set of modules, two
variants of the files. A skin with no `.cpp` and no `resources.lua` is the one target `imlui_skin_<name>`. The
declaration's defaults are `MODULE imlui.skin.<name>.linked` and `ENTRY imlui::<name>::linkedSkin` for imlui's own
skins, `MODULE <name>.skin` and `ENTRY ::<name>::linkedSkin` for an app's (an icon pack's: `imlui.icons.<name>.linked`
and `imlui::<name>_icons::linkedIconPack`, an app's `<name>.icons` and `::<name>::linkedIconPack`); `TARGET`,
`MODULE`, `ENTRY`, `RESOURCES` and `BASE_DIR` (the folder the module file set is relative to: `src/` for imlui's own,
as installed; the skin's folder for an app's) override them. An app names its folder: `imlui_skin(plain DIR src/skin
ICONS material LINKS imlui::skin_material)` (the package test's consumer, `tests/package/consumer/`), a skin deriving
from `MaterialSkin`. Only imlui's own folders get the `imlui::skin_<name>` alias and an installed copy.

`imlui_add_skin(<name> TARGET <target> MODULE <module> ENTRY <expression> [ICONS <pack>])` is the lower-level
declaration `imlui_skin` makes once the targets exist; a skin built some other way (its own CMake, a prebuilt
library) is declared with it directly. The installed package's declarations are generated, not written by hand:
`_imlui_write_addons_declarations` writes `imluiAddons.cmake` (an `imlui_add_icon_pack` / `imlui_add_skin` line for
each of imlui's own add-ons, naming the installed `imlui::skin_<name>` / `imlui::icons_<name>`), which
`imluiConfig.cmake` includes.

**Registration without static-initialization tricks.** A static library's self-registering global is dropped by the
linker when nothing refers to its object, so the core can't learn about a skin that way, and `imlui_core` is compiled
once per build tree while the tree holds programs with different skins (the tests, several apps). Instead:

- `imlui.skin.linked` (in `imlui_core`) declares `linkedSkins()`, a `std::span<const LinkedSkin>`: each chosen skin's
  name, its `add` function (which calls `registerSkin(name, design, factory)`), and its `packages` and `mount`
  functions (its files). `linkedBaseSkins()` lists the declared skins those link without being chosen (an app's
  `MaterialSkin` subclass whose target links `imlui::skin_material`: the build walks each chosen skin's target's
  links), whose files a chosen skin draws with but whose designs aren't registered. `linkedSkinPackages()` and
  `mountLinkedSkins()` go over both, each skin's files once; the bases' targets are linked and their `.pak` archives
  go into an APK too.
- The build generates `linkedSkins()`'s definition for each program, an implementation unit of `imlui.skin.linked`
  that imports each chosen skin's module and lists its entry (`material::linkedSkin`, `fluent::linkedSkin`), compiled
  into the program (`imlui_set_skins`, `cmake/ImluiSkins.cmake`: `imlui_app/<target>/imlui_skins.cpp` in the target's
  binary folder), as `default_config.cpp` defines `defaultConfig()` outside `imlui_core`. The registry calls
  `linkedSkins()` at static initialization: it makes the first entry the default design (`setDefaultDesign()`, before
  anything is registered), then calls each entry's `add`. A theme made earlier, the one in effect or a pending one,
  takes the new default when it names no design or (before any theme was applied) the old default; `setTheme()` and
  `applyPendingTheme()` give a theme with an empty `design` the default, so `theme().design` is never empty once the
  registry ran, and `skin()` treats an empty name as the default without a warning. The call is a real reference, so the definition and the skins it
  names are linked, and only those. Static initialization across modules runs in link order, not import order (the
  program's own objects first), so the registration may come before the globals of the modules it reaches are
  initialized: what it touches keeps its state in constants and function-local statics (the registry, the theme's
  design table, the theme in effect and the type scale), and so must a skin's `add`.
- A program that links imlui and chooses none has no definition, so it is stopped at configure time, before it can
  fail to link on an undefined `linkedSkins()`. `ImluiSkins.cmake` defers a check to the end of the top-level
  directory's configure (`cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} ...)`): it walks every directory's
  `BUILDSYSTEM_TARGETS`, and for each executable, shared or module library without `IMLUI_SKINS_CHOSEN` follows its
  `LINK_LIBRARIES` and then the linked targets' `INTERFACE_LINK_LIBRARIES` (aliases resolved, `$<LINK_ONLY:...>`
  unwrapped) looking for imlui's library (`imlui` in the build tree, `imlui::imlui` in an install). One error names
  every such program, with its directory, and the line that fixes it. A program linked to imlui through a generator
  expression is invisible to that walk, so imlui's link interface checks too:
  `$<$<AND:<program>,$<NOT:$<BOOL:$<TARGET_PROPERTY:IMLUI_SKINS_CHOSEN>>>>:$<TARGET_PROPERTY:imlui_no_skins_chosen_see_imlui_set_skins,TYPE>>`
  (in a link interface, `$<TARGET_PROPERTY:prop>` is the property of the program being linked) names a target that
  doesn't exist, so generating fails with that name. The installed `imlui::imlui` carries the same expression.
- `imlui_set_skins(<target> none)` is a choice too (`IMLUI_SKINS_CHOSEN` set, `IMLUI_SKINS` `none`), for a program
  that links imlui and draws no UI: its generated `linkedSkins()`, `linkedBaseSkins()` and `linkedIconPacks()` are
  empty arrays, and it links no skin's or pack's target, so neither their code nor their files (nor their archives,
  in an APK). Nothing is registered, `defaultDesign()` stays `""` and `hasAnySkin()` is false. What needs a skin then
  says so rather than draw with none: the `Renderer`'s root `render()` reports `noSkinsError("a frame")` ("this
  program was built with SKINS none ...") once per renderer and draws nothing, `theme {}` (native `setTheme`) reports
  it instead of an unknown design (`schemeFor`, which sets no theme, doesn't), `Engine::run()` logs it, ends what the
  host started (background pool, posted work, C++ timers) and returns 1 before opening a window, and `skin()` logs it
  once and gives the `NullSkin`. `none` with a skin or with `ICONS` is a configure error, `imlui_add_app` and
  `imlui_add_ui_tests` don't take it, and no skin may be declared as `none` (nor `all`).
- `defaultConfig()` adds `linkedSkinPackages()` after the library's own packages, and the test harnesses mount them
  (`mountLinkedSkins()`), so the skin's fonts are at their usual names (`imlui:/fonts/Selawik-Regular.ttf`) in every
  mode: embedded, from the source folder in a dev build, or from `imlui_skin_fluent.pak` in a packed one (which
  `imlui_add_app` puts into an Android app's APK when the app chose Fluent). A packed package names its archive
  (`ResourcePackage::archive`), and `defaultConfig()` reports a missing one by that name: `imlui.pak` at `imlui:/`
  doesn't provide a skin's files at `imlui:/fonts/`.
- Files are opt-in too. `defaultConfig()` (`mountPaks()`) mounts an add-on skin's archive, `imlui_skin_*.pak`, only when
  a linked skin's package names it: in a build tree whose programs differ (imlui's tests, an app and its tools),
  `imlui_skin_fluent.pak` lies next to all of them, and a Material-only program leaves it alone (and a Fluent-only one
  `imlui_skin_material.pak`). A skin's target, its archive and (without `IMLUI_INSTALL`) its `_core` target aren't built
  by `all`: only when a program links them, so a build whose programs are all Material-only compiles no Fluent and
  writes no `imlui_skin_fluent.pak`, and one whose programs are all Fluent-only compiles no Material control. The
  archive goes where `imlui.pak` goes (the runtime output folder, else `src/`'s binary folder).

**Choosing.** `imlui_add_app(<target> ... SKINS <skin>...)` passes its list to `imlui_set_skins`: one or more names
declared with `imlui_skin` or `imlui_add_skin` (`material`, `fluent`, an app's own), in order. Without `SKINS` it takes
the cache variable `IMLUI_SKINS` (default empty); no skin at all is an error. A plain `add_executable` calls
`imlui_set_skins(<target> ...)` itself. imlui declares `material` (`imlui_skin_material`, `imlui.skin.material.linked`,
`imlui::material::linkedSkin`, `ICONS material`) and `fluent` (`imlui_skin_fluent`, `imlui.skin.fluent.linked`,
`imlui::fluent::linkedSkin`, `ICONS fluent`), the installed package's generated `imluiAddons.cmake` the same with
`imlui::skin_material` and `imlui::skin_fluent`. An app's UI test executable is a program of its own:
`imlui_add_ui_tests(<target> APP <app>)` gives it the app's choice, the app target's `IMLUI_SKINS` and `IMLUI_ICONS`
(the pack list keeps its order: the skins' packs come first in both), else it takes `SKINS` and `ICONS` (else the
target's own choice, else `IMLUI_SKINS`). When the app hasn't chosen at the call (made later, in a directory added
later, or choosing with `imlui_set_skins` after it), the test target is put on a global list, and `_imlui_set_skins`
of the app gives it the app's choice when the app chooses: in the app's directory, which sees the skins' and packs'
targets (the top-level directory doesn't see the imported ones of an imlui found by a `find_package()` in a
subdirectory; `target_link_libraries` from another directory looks its names up in the calling one). The generated
sources still go to the test target's own binary folder. A UI test target that is another's `APP` passes its choice
on the same way, so chains resolve in order. The checks for programs without skins skip the targets still waiting;
the top-level one reports a target still waiting at the end of the configure, following its chain of `APP`s to the
cause (no such target, no skins chosen, a cycle). imlui's own test programs name `material
fluent`, except `imlui_material_only_tests` (`material`), `imlui_fluent_only_tests` (`fluent`) and
`imlui_no_skins_tests` (`none`). `tests/cmake_skins/` checks the choices at configure time on stand-in targets
(`cmake_skins.*`, label `cmake`).

**What a program shows of the skins it left out.** Built with `SKINS material`: `hasSkin("fluent")` is false,
`skinNames()` and `ui.designs()` list `"material"` (and the app's own), `theme { design = "fluent" }` reports
`unknown design 'fluent' (registered: 'material'; ...): using 'material'` and keeps the default, and `imlui:/fonts/`
holds no Selawik. Built with `SKINS fluent`: no `"material"` skin or design, Fluent is the default design (a theme
with no `design` draws Fluent), no Roboto and no Material Icons, and no `md::` control nor `MaterialSkin` in the
executable. Built with `none`: no skin, design or icon pack at all, and a frame or theme is the SKINS none error.
`imlui_material_only_tests`, `imlui_fluent_only_tests` and `imlui_no_skins_tests` check them.

### Icon packs

An icon pack is an icon font and its codepoints, by the font's own names (`IconPack`, `imlui.theme.icon_pack`); no
pack translates another's names. Every pack is an add-on, Material Icons included, so a program carries only
the icon fonts it links. imlui ships two, `material` (Material Icons Round) and `fluent` (the Fluent UI System Icons
subset), in `src/imlui/icons/<name>/`:

| Target (`imlui_icon_pack(<name>)` in `src/imlui/icons/<name>/CMakeLists.txt`) | Holds |
|---|---|
| `imlui_icons_<name>_core` | the module `imlui.icons.<name>.linked` (the entry, `imlui::<name>_icons::linkedIconPack`), linking `imlui_core` |
| `imlui_icons_<name>` (alias `imlui::icons_<name>`) | what a program that links the pack links: its files (`resources.lua`, module `imlui.embedded.imlui_icons_<name>`, private) and `linked.cpp` (`pack()`, `packages()`, `mount()`) |
| `imlui_icons_<name>_files_install` | with `IMLUI_INSTALL=ON`: the same files, always embedded, without source folders (`imlui::icons_<name>_files`) |

**Linking.** It works like the skins' list. `imlui.theme.linked_icons` (in `imlui_core`) declares `linkedIconPacks()`, a
span of `LinkedIconPack` (name, `pack`, `packages`, `mount`), and `linkedIconPackPackages()` and
`mountLinkedIconPacks()`. `imlui_set_skins` generates its definition for each program
(`imlui_app/<target>/imlui_icons.cpp`) next to `linkedSkins()`'s. Which packs a program gets (`_imlui_resolve_icons`,
`cmake/ImluiSkins.cmake`):

1. each chosen skin's pack (`imlui_skin`'s and `imlui_add_skin`'s `ICONS`: Material's is `material`, Fluent's
   `fluent`), in the order of the skins;
2. the `ICONS` extras (names, or `all`: the other declared packs, in declaration order: imlui's own in folder name
   order, `fluent` before `material`, then an app's in the order it declared them);
3. none at all (a skin declared without `ICONS`, chosen alone, and no `ICONS`) is a configure error: every icon would
   draw as a placeholder.

The list is in that order, each pack once: `SKINS material fluent` gives `material`, `fluent`; `SKINS fluent
material` gives `fluent`, `material`. A plain icon name tries the packs after the design's own in that order.
`defaultConfig()` adds `linkedIconPackPackages()`, the harnesses mount them (`mountLinkedIconPacks()`), and
`mountPaks()` mounts an `imlui_icons_*.pak` only when a linked pack's package names it.

**Drawing.** `loadIcons(resources)` (Engine start, every harness, after the atlas is cleared) loads every linked pack's
font and codepoints; `addIconPack(pack)` adds or replaces one at run time (a host's own font) after the linked ones, and
`removeIconPack(name)` takes one away. `clearIcons()` (the Engine's shutdown and every harness's end, with
`clearFontLibrary()`) forgets the packs' fonts and the resources before the atlas and the resources go: a pack added
after is loaded by the next `loadIcons`.
`useIconPack(name)` (the theme, from `Design::iconPack`) sets the pack a plain name tries first, and
`useIconAliases(aliases)` (the theme, from `Theme::icons`, the Lua theme's `icons` map, read and checked by
`imlui.lua.theme_table`) the app's aliases. The aliases are for the app's names only: `appIcon(name)` gives an alias's
target (never looked up again) or the name, and the elements pass their icon props through it before the skin draws
them (as do the painter's `p:icon` and `hasIcon`); the names a skin draws for its controls don't go through it.
`iconGlyph(name, px)` then resolves, without the map:

- a plain name (`"close"`): the active pack's own glyph of that name at the nearest design size, else every other
  pack's in order;
- a qualified name (`"fluent:dismiss"`): that pack's own glyph only.

`hasIcon(name)` is whether `appIcon(name)` resolves; `showsIcon(name)` (`!name.empty()`) is what the widgets lay out by,
so an icon that doesn't resolve keeps its room. `draw::drawIcon` draws a missing one as a small outlined box (a quarter
of the size on each side of the center) and calls `reportMissingIcon(name)`, which logs one warning per name (a
registered cache, `icons.reportedMissing`, cleared at `maxReportedIcons`, 256) when `setMissingIconWarnings(true)` (the
Engine sets it from `EngineConfig::missingIconWarnings`, on in a full-debug build). Each skin lists the names its
controls draw (`Skin::iconNames()`: `MaterialSkin`'s are Material Icons', the `md::` widgets'; `FluentSkin`'s are
Fluent's). The skin test kit checks that each skin's own pack has every one, and records every name
`draw::drawIcon` draws while it runs the skin's controls (`setIconDrawRecorder`, `noteIconDrawn`): each must be one the
skin lists, from its pack.

### Adding a Fluent control

How a Fluent control is added to `FluentSkin`, written so that several can be added at once without conflicts. The
Button is the reference: read `src/imlui/skin/fluent/button.cppm` and its tests in `tests/fluent_skin_test.cpp`
first. Every `Skin` function has its Fluent override now; a new control follows the same steps.

**The groups.** `FluentSkin`'s declaration (`src/imlui/skin/fluent/fluent_skin.cppm`) has three sections, each in
three places:

- its imports (`// ---- (A) ...: imports` to `// ---- end (A) imports`);
- its override declarations (`// ======== (A) ... ========` to `// ======== end (A) ========` in the class);
- its forwards (the same markers after `module :private;`).

A group adds its lines **just above its own `end` markers** and touches no other line of the file, so groups merge
cleanly:

| Group | Skin functions |
|---|---|
| (A) buttons, toggles and ranges | `button`/`buttonSize`, `iconButton`/`iconButtonSize`, `checkbox`/`checkboxSize`, `radio`/`radioSize`, `switchToggle`/`switchSize`, `chip`/`chipSize`, `segmented`/`segmentedSize`, `slider`/`sliderSize`, `progress`/`progressSize`, `circularProgress`/`circularProgressSize`, `refreshIndicator`/`refreshIndicatorSize` (the modules `button`, `icon_button`, `toggles` (checkbox, radio, switch), `chip`, `segmented`, `slider`, `progress`) |
| (B) inputs | `textField`/`textFieldSize`, `spinBox`/`spinBoxSize`, `dropdown`/`dropdownSize` (the module `inputs`; its `fluent::colorField` and the module `calendar` are drawn by the `colorpicker` and `calendar` features' Fluent looks) |
| (C) lists, menus, navigation, containers, messages, chrome | `listItem`/`listItemSize`, `expander`/`expanderSize`, `menuItem`, `beginMenu`/`beginSplitMenu`/`endMenu`, `beginAnchoredMenu`/`endAnchoredMenu`, `tabs`, `navigationItem`, `navigationBarItem`, `navigationRailItem` (each with its size), `beginModalDrawer`/`endModalDrawer`, `beginCard`/`endCard`/`cardSize`, `beginDialog`/`endDialog`, `beginBottomSheet`/`endBottomSheet`, `snackbar`, `tooltip`, `divider`/`dividerSize`, `verticalDivider`/`verticalDividerSize`; the chrome hooks `navigationBarColor`, `navigationRailColor`, `topAppBarChrome`, `titleBarChrome`/`captionButton`, `separatorTextColor`, `linkColor` (C1: the modules `list` (list item, expander), `menu`, `tabs`, `navigation`, `navigation_drawer`; C2: `card`, `dialog`, `bottom_sheet`, `snackbar`, `tooltip`, `divider`, `caption_buttons` (the TitleBar's), and `chrome` with the hooks and `applicationBackground`, `windowChrome`, `scrollViewRounding`) |

**Steps for one control family** (say the checkbox and radio, in group A):

1. **A module of free functions**: `src/imlui/skin/fluent/<family>.cppm` (module `imlui.skin.fluent.<family>`,
   namespace `imlui::fluent`; the CMake globs pick it up).
   - It exports the draw and size functions with the `Skin` function's parameters after a leading `const Look& look`
     (`bool checkbox(const Look& look, const char* label, bool* v, bool mixed)`,
     `ImVec2 checkboxSize(const Look& look, const char* label)`), plus any option structs of its own.
   - It imports `imlui.skin.fluent.common`, `imlui.controls` for the vocabulary types when it needs more than
     `common` brings, and `imlui.widgets.common` / `imlui.theme.dpi` for the core's helpers.
   - It never imports `imlui.skin`, nor another family's module for shared code (that goes to `common`, step 6). Only
     a composite imports the families it draws (step 4).
2. **One layout function** in the private part, used by both the draw and the size function, so layouts measure
   exactly what is drawn (the Button's `buttonLayout`).
   - Sizes come from the tokens: `controlHeight(look)`, `compactHeight`, `paddingX`, `gap`, `controlRadius`,
     `overlayRadius`, `strokeWidth`, `iconSize`.
   - Widths resolve with `layout::itemWidth(requested, natural)` (0 natural, -1 fill, > 0 fixed).
   - No hard-coded dp where a token exists. A Fluent constant without a token (a checkbox's 20dp box) is a named
     `constexpr` in the module.
3. **The draw function.**
   - Start with `fluent::invisibleButton(id, size)` (keyboard-navigable) or the ImGui item the control needs, then
     `const ItemState item = itemState();` and `stateOf(item)`.
   - Colors come from `controlColors(look, Fill::..., state)` or `look.colors` (the
     [Fluent colors](theming.md#fluent-colors) table says which brush is for what).
   - Draw the background with `drawControl`, an input's underline with `drawUnderline` (when
     `look.tokens.inputUnderline`), icon + label with `content`/`drawContent` in `bodyStyle`, and
     `if (item.focused) drawFocusRect(dl, a, b, radius, look);` last.
   - Use the core's helpers (`draw::fillRoundRect`, `strokeRoundRect`, `fillCircle`, `strokeCircle`, `strokeArc`,
     `hLine`, `vLine`, `drawText`, `textTop`, `drawIcon`, `measure`; `motion::animate` for a moving part such as a
     switch knob), never ImDrawList's own shapes.
   - Return what the `Skin` function returns (clicked, changed).
   - Keep per-control state in ImGui (keyed by the item ID), not in statics.
4. **Composites** (`spinBox`, `dropdown`, `snackbar`, menus with their items, a dialog's buttons) are
   drawn whole by the Fluent function.
   - Call the other Fluent functions (`fluent::button(look, ...)`, `fluent::iconButton`, `fluent::textField`),
     importing their family modules (`imlui.skin.fluent.button`, `imlui.skin.fluent.icon_button`). Not another
     skin's controls, not `skin()`.
   - The family graph stays acyclic: a family a composite imports never imports it back.
   - A popup anchored to a control (a menu, a combo box's list, a color field's picker) is a flyout from `common`
     (`beginFlyout` / `endFlyout`, or `placeFlyout`, `pushFlyoutStyle` and `beginFlyoutSurface` / `endFlyoutSurface`
     for the steps), which also gives it v9's enter motion.
   - State changes move as v9's component does (`imlui.skin.fluent.motion`): a button-like control's colors through
     `fadedColors(item.id, state, colorsOf)` (100ms, `curveEasyEase`), other transitions through `motion::tween` with
     the `fluent::motion` tokens; none where v9 has none.
5. **Declare and forward** in `fluent_skin.cppm`, inside the group's markers:
   - the import above `// ---- end (X) imports`;
   - the overrides above `// ======== end (X) ========` in the class (`bool radio(const char* label, bool selected)
     const override;`, `[[nodiscard]]` on the size function, exactly the base signature);
   - the forwards above the second `end (X)` marker, one line each:
     `bool FluentSkin::radio(const char* label, bool selected) const { return fluent::radio(look(), label, selected); }`.

   Override every draw function together with its size function (and begin with end).
6. **Shared primitives.** Something two families need goes to the `imlui.skin.fluent.common` module it belongs to
   (`look`, `state`, `control_colors`, `draw`, `rows`, `flyout`). Append it at the end of that module's exported part
   and of its implementation, with a `///` comment. Don't change an existing primitive's behavior; add a new one.
7. **Tests**: `tests/fluent_<family>_test.cpp` (globbed), modeled on `tests/fluent_skin_test.cpp` (a `HeadlessFrame`
   with built-ins, `theme { design = "fluent" }` applied between frames, `Spot`s around the element to measure the
   laid-out size). At least:
   - the natural size follows the tokens, and a `tokens = { ... }` override changes it (`density` included);
   - a fixed `width`/`height` and `"fill"` resolve;
   - the interaction works (`click` changes the value or signal; disabled doesn't react);
   - the Material variants map as documented;
   - no Lua errors (`luaui::errors()` empty).

   The full suite must still pass unchanged under Material.
8. **Docs**, same change: the control's row in "Fluent-drawn so far" in
   [The Fluent design](theming.md#the-fluent-design) (variant mapping, sizes, states); a new Fluent color or
   primitive in the tables of [Fluent colors](theming.md#fluent-colors) and of this section.

**The primitives** (`imlui.skin.fluent.common`, namespace `imlui::fluent`, an umbrella of these modules):

| Module | Primitives |
|---|---|
| `imlui.skin.fluent.look` | `Look` (`tokens`, `colors`); `themeTokens()`, `themeColors()` (the cached defaults); the metrics `controlHeight`, `compactHeight`, `paddingX`, `gap` (with density), `controlRadius`, `overlayRadius`, `strokeWidth` and `submenuGap` (whole pixels), `iconSize` (dp, for `draw::drawIcon`); `bodyStyle`, `captionStyle` (12dp: supporting and trailing text), `strongStyle` (body1Strong, 14dp Semibold: button, toggle button and segment labels) |
| `imlui.skin.fluent.state` | `State` (`Rest`, `Hover`, `Pressed`, `Disabled`), `ItemState` (`id`, `hovered`, `pressed`, `disabled`, `focused`), `itemState()`, `stateOf()`, `focusVisible()`, `invisibleButton()` (`widgets::focusVisible`, `widgets::navButton`) |
| `imlui.skin.fluent.control_colors` | `Fill` (`Accent`, `Standard`, `Subtle`), `ControlColors` (`fill`, `stroke`, `bottomStroke`, `text`), `controlColors(look, fill, state)` (accent follows `buttonFill`), `toggleColors(look, fill, state)` (a checked v9 ToggleButton of that family); for group A: `accentToggleFill(look, state)` and `accentToggleGlyph(look, state)` (a checked checkbox or switch, a slider's value), `strongStroke(look, state)` (an unchecked checkbox, radio or switch, over no fill) |
| `imlui.skin.fluent.draw` | `drawControl(dl, a, b, radius, colors, stroke)`, `drawUnderline(dl, a, b, radius, color, width)`, `drawFocusRect(dl, a, b, radius, look)`; `Content` and `content(look, text, icon, style, iconDp)`, `drawContent(dl, content, x, cy, color, style)` |
| `imlui.skin.fluent.rows` | For row-like items (list rows, menu rows, navigation items, tabs): `plateInsetX`, `plateInsetY` (the highlight's inset, dp), `indicatorThickness`, `indicatorLength`, `indicatorPressedLength` (the selection indicator, dp), `selectedColors(look, state)`, `rowColors(look, state, selected)` (animated 0..1 from unselected to selected), `drawIndicator(dl, center, length, vertical, disabled, look)` (the accent pill) |
| `imlui.skin.fluent.flyout` | Floating surfaces (Fluent 2's popover surfaces: `neutralBackground1`, the control radius, no visible border, a shadow). `drawFlyout(dl, a, b, radius, look)`: a small surface drawn in its own window or over everything (the snackbar's toast, a chart's readout, a slider's value tip), `shadow8` and the fill. For a popup anchored to a control (menus, combo box, color field): `beginFlyout(look, popupId, a, b, minWidth, gap, padding, maxHeight)` (then `ImGui::EndPopup()`), made of `placeFlyout(look, popupId, a, b, minWidth, gap)` (placement, without md's shadow), `pushFlyoutStyle(look, padding)`/`popFlyoutStyle()` (fill, no border, radius, padding; also for a menu-bar `BeginMenu`) and `beginFlyoutSurface(look, a, b)`/`endFlyoutSurface()` (`shadow16`, from inside the popup, and the enter motion: a fade and a 10dp slide from the anchor's side); `endFlyout()` ends a `beginFlyout`; `flyoutPaddingY` (2dp, a list flyout's vertical padding) |
| `imlui.skin.fluent.shadow` | Fluent 2's shadows: `drawShadow(dl, a, b, radius, shadow)` (`shadow2`..`shadow64` around a rounded rect, outside it: both layers in one mesh of `shadowRings` rings, the Gaussian of each layer per vertex, kept per size, radius and token, at most `shadowCacheLimit`, and dropped once not drawn for `shadowKeepFrames` frames), `drawWindowShadow(shadow, radius)` (around the current window, from inside it, the clip rect lifted), `shadowLayers` (+ `ShadowLayers`, `ShadowLayer`: the layers in pixels), `shadowReach` (+ `ShadowReach`), `shadowVertices`, `shadowIndices`, `shadowCacheSize` |

## Optional features

A **feature** is one of imlui's larger parts that a program links only when it names it: `FEATURES notifications` in
`imlui_add_app`, or `imlui_set_features(<target> notifications)`. Features are explicit: a program with no
`FEATURES` has the core alone, which is not an error. It is the add-on pattern of the skins and icon packs ([Add-on
skins](#add-on-skins)), with Lua functions on top. imlui has `notifications`, `charts` (the `Plot` element and its looks),
`audio`, `filedialogs` (the file dialogs and the user's files), `markdown` (a `Text`'s `format = "markdown"`),
`calendar` (`Calendar`, `DatePicker`, `TimePicker` and their looks), `colorpicker` (`ColorPicker` and its looks),
`table` (`Table`, `TreeNode`, their looks), `docking` (`DockSpace`, a Window's docking, the dock looks), `keyhints`
(`KeyHints` and its looks), `twemoji` (an emoji font), `textshaping` (shaped text: HarfBuzz and SheenBidi), `video`
(the `Video` element, moving pictures from C++; it depends on another, `audio`), `camera` (the `Camera` element, on `video`), `microphone` (the `Microphone`
element, on `audio`) `recording` (a `Camera` that records, on `camera`) and `gallery` (`saveToGallery`); the [roadmap](roadmap.md) lists the next.

**Targets.** Each feature is a folder `src/imlui/features/<name>/` with a one-line `CMakeLists.txt`,
`imlui_feature(<name> [DEPENDS <feature>...] [CONTROLS])` (`cmake/ImluiFeatures.cmake`), which `src/CMakeLists.txt`
adds by folder after the skins (in the folders' order: a feature comes after those it depends on). Like a skin it builds two targets, both excluded from `all`:

| Target | Holds |
|---|---|
| `imlui_feature_<name>_core` | the folder's modules (`*.cppm`, not in subfolders; the entry `imlui.features.<name>.linked`, declaring `imlui::<name>::linkedFeature`), linking `imlui_core` and the features it depends on; platform units and libraries are added to it by the folder's `CMakeLists.txt` |
| `imlui_feature_<name>` (alias `imlui::feature_<name>`) | what a program that links the feature links: its files (`resources.lua`, module `imlui.embedded.imlui_feature_<name>`, or `imlui_feature_<name>.pak`) and `linked.cpp` |

**Linking.** `imlui.features.linked` (in `imlui_core`) declares `linkedFeatures()`, a span of `LinkedFeature`.
`imlui_set_features` records the program's list (with dependencies, depth first) and the build generates its
definition, `imlui_app/<target>/imlui_features.cpp`, next to `linkedSkins()`'s: an array of the features'
`linkedFeature` constants, no static initializers. The meeting point is `_imlui_update_program(<target>)`
(`cmake/ImluiSkins.cmake`), which `imlui_set_skins`, `imlui_set_features` and `imlui_set_feature_option` call, so the
order of the calls doesn't matter: once the skins are chosen (which sets the program's folder) it writes every unit of
the program from its choice (`imlui_skins.cpp`, `imlui_icons.cpp`, `imlui_features.cpp`, one per option of a linked
feature, `_imlui_feature_units`), each with one helper (`_imlui_write_unit`, rewritten only when its text changes), and
links what isn't linked yet. A program that never calls `imlui_set_features` gets an empty list. UI
tests with `APP` follow the app's choice even when the app makes it later.

**What a feature hooks into.** The core calls a feature only through its `LinkedFeature`: `functions` are added to
every Lua state's `imlui.native` (`openNative`, each a closure over the feature's and the function's index);
`newState` runs when `registerNative` starts a state (clearing injected platforms); `shutdown` and `appIcon` from the
Engine; `foreground` from the app's lifecycle (`featuresForeground`); `permissionBlocked` from `imlui.app.permissions`; `packages` and `mount` with the library's own files (embedded,
`.pak` or dev folders); `emojiFont`, a font in those files, goes before the system's emoji font (`setEmojiFonts()`, at
static initialization). Its Lua part, `imlui:/imlui/_features/<name>.lua`, runs after the DSL's parts with `(ui, dsl)`
(only for a feature with `packages`: `native.features()` also returns which; `markdown` is C++ alone; files without a
part, as `twemoji`'s, are no error),
and uses the DSL's extension points: `dsl.tickHooks` (run at the start of each frame) and `dsl.callbackLists` (handler
lists that a reload clears); `dsl.isLinked(feature)` and `dsl.notLinked(name, feature, level)` for what it has only with a
feature it doesn't depend on (a `Camera`'s `record()`). Its editor definitions, `imlui:/definitions/features/<name>.lua`, are written as
`feature_<name>.lua` by `--lua-defs`, and a stale one of an unlinked feature is removed.

**An unlinked feature.** A feature declares its Lua functions (`imlui_feature(... NAMES notify cancelNotification
onNotification)`, the charts' `NAMES Plot`) and its permissions (`imlui_feature_permission`). At the end of the configure the build writes
`imlui_app/imlui_feature_names.cpp` in the top build folder, one unit for every program of the build:
`declaredFeatureNames()` (`imlui.features.linked`), every declared feature's names, linked or not, imlui's and the
app's (an installed package declares imlui's through `imluiAddons.cmake`), and `declaredFeatures()`, each feature
with its `DESCRIPTION`. The Lua definitions step writes `unlinked_features.lua` from them
(`luaUnlinkedFeatureDefinitions`): the features the program doesn't link and their names, deprecated, each with the
`FEATURES` line to add; `types.lua` says which feature an element type of a feature needs
([Editor support](extending.md#editor-support-lua-definitions)). The configure tells the same to the app's developer:
`imlui_set_features` prints the program's features and, the first time, the others with their descriptions (a STATUS
line for an app's program, VERBOSE for imlui's own and for test programs), and a name that isn't declared stops it
with that list and the declared name nearest to it ([Optional features](features.md)). `native.featureNames()` hands the Lua ones
to `imlui.lua`, which, for each name whose feature this program doesn't link, sets a stub that raises "`<fn>`: the
`<feature>` feature isn't linked in this program: add it to the program's FEATURES (...)" at the caller's line (a
check is `features()`, the linked names). A stub is a callable table: calling it, or reading or setting a field of it,
raises, so a feature's table (`audio`, for `audio.volume`) gets the same error as its functions. `permission()` and `requestPermission()` with a
name of an unlinked feature raise "permission '`<name>`' is the `<feature>` feature's, which isn't linked ...".
Every unlinked name has its stub in `ui`, imlui's namespace; a name the app made its own (a global, as its singletons
are, or an element type it registered under an unlinked feature's name: `dsl.appTypes`) is found before `ui` by the
scripts' free names ([Names](lua-api.md#names)), so the stub stands only for `ui.<name>`. A linked feature's element
names can't be the app's types: `registerLinkedFeatureTypes` registers the features' types, then reserves their names
in the `TypeRegistry` (`reserveName`), whose `registerType` then throws for them, naming the feature (one type per
name). A singleton may take a linked feature's name: the bare name is the app's, `ui.<name>` the feature's, and a
dev build logs the shadowing once (`noteShadow` in `scripts.lua`). The build checks an app's scripts the same way before they
run: `imlui_add_resources` schedules, for an app's program (not its UI tests, and not when cross-compiling), a build
step on each manifest (target `<program>_check_<name>`, after the program is linked), with the names of the features
the program doesn't link, written at the end of its directory to `<name>.features` next to the generated module. The
step (`cmake/ImluiFeatureCheck.cmake`) runs the program with `--lua-defs <name>.own`, which writes, with the Lua
definitions, `own_names.txt`: the features' names the program registered itself (`luaOwnFeatureNames`, a singleton or
an element type); then `imlui_rc --check-features --own` leaves those out. Its dependency file lists the scripts, so
it runs again when one changes, and when the program does ([The build checks the
scripts](features.md#the-build-checks-the-scripts)).

**Permissions.** The core's names are `camera`, `microphone`, `location`, `photos`, `contacts`, `bluetooth` and
`internet` (`imlui.runtime.permissions`; `camera` and `microphone` stay there, as an app may ask for them without the
feature of that name, for a device of its own). A feature adds its own: at run time its `LinkedFeature::permissions` (a
`FeaturePermission`: the Android permissions from an SDK level on, the Windows privacy key and settings page), which
`isKnown`, `androidMapping`, `windowsConsentStore` and `windowsSettingsUri` consult after the core's; at build time
`imlui_feature_permission(<feature> <name> MANIFEST <lines>)`, the manifest lines `imlui_add_app`'s `PERMISSIONS`
adds, which requires `FEATURES <feature>` (a configure error otherwise). `notifications` is the notifications
feature's.

**Android.** A feature's Java side is the feature's too: `imlui_feature_android(<feature> JAVA <dir> CLASS <class>)`.
`imlui_add_app` compiles the Java of the features the app links into its APK, and generates
`org.imlui.ImluiFeatures` (in the APK's work folder), which makes one `<class>` of each: an
`ImluiActivity.Feature`, made before `SDLActivity`'s `onCreate` and told of the activity's creation and new intents.
The C++ side gets it by name through JNI (`ImluiActivity.feature(name)`) and calls its methods with the activity. An
app without the feature has none of its Java: a notification from a build that had it just opens the app. The
version script keeps `Java_org_imlui_*`, so a feature's native methods are found by name. An install copies the Java
to `android/features/<feature>/java<i>` in the package.

**Isolation.** The core never imports a feature, and a feature imports another only when it `DEPENDS` on it: the test
`FeatureIsolation` checks every source's imports. A core-only program (`imlui_core_only_tests`) is linked with a map,
and `feature_isolation.link_map.<feature>` checks that none of the feature's symbols is in it (and that the feature
tests' map has them; for audio, SDL's `SDL_OpenAudioDeviceStream` too).

**Core hooks.** A feature that changes what a core element does, rather than adding one, sets a hook the core reads
from its `registerTypes`: `markdown` sets `imlui.text.markdown_format`'s parser (`setMarkdownParser`), which the core's
`Text` calls for `format = "markdown"`; with no parser set the prop reports `markdownNotLinked()` once and the text is
drawn as typed. `textshaping` sets `imlui.text.shaping`'s `Shaper` (`text::setShaper`) and the font library's
`setFontRemovedHook`: the core measures, wraps and draws its text through `text::textExtent`, `calcTextSize`,
`wordWrapPosition`, `addText`, `textUnformatted` and `clusterStart`, which are ImGui's own calls while no shaper is set
(one null check), and the shaper's for a string it takes. `filedialogs` needs none: its functions, its `newState` (clearing the injected dialogs and closing the
picker) and its `shutdown` (closing an open dialog) are `LinkedFeature` fields, and its browser side, `web/filedialogs.lib.js`, is a
`--js-library` its `_core` target links on the web (`target_link_options(... INTERFACE ...)` in its `CMakeLists.txt`):
a feature's JavaScript is linked only with the feature.

**A part for a backend.** What a feature can do only with a backend's libraries is a target of its own, linked into a
program that has both the feature and the backend, as a look is for a skin: `imlui_feature_backend(<feature> <backend>)`
builds `features/<feature>/backends/<backend>.cppm` into `imlui_feature_<feature>_backend_<backend>`, whose entry is a
`FeatureBackendPart{feature, backend, use, functions}`; the generated `imlui_features.cpp` lists a program's as
`linkedBackendParts()`. The Engine calls `useBackendParts(<its backend's name>)` once the window is open and
`useBackendParts({})` when it is gone, and each part's `use(on)` gives the feature what it has or takes it back. A part's
`functions` are in `imlui.native` of every Lua state of a program that links it, whatever it is shown in.
`filedialogs` has two: `gui`, the system's dialogs, and `tui`, the code of imlui's own picker. So a program for the
terminal alone has no SDL, one for the window alone none of the picker's code (its Lua file stays among the feature's),
and one with both uses the system's dialogs only when it is started in the window.

The filedialogs' modules (`src/imlui/features/filedialogs/`): `imlui.features.filedialogs.dialogs` (namespace
`imlui::file_dialogs`: `pickPath(Request)` and `pickPaths(Request)`, a `Future` of the path or paths, nullopt for a
cancel, failing when the system couldn't show the dialog; one at a time, another settling at once as cancelled; its
store `fileDialogs.open`, cap 1). Who shows the one that is open:

| Mode | When | How |
|---|---|---|
| system | the backend's part gave its dialogs (`setBackend`) | the answer comes on any thread and is posted to the main thread; a future cancelled, or a hot reload, leaves the dialog up, and it counts as open until it closes |
| picker | otherwise, in a program with `tui`: a terminal, or a test harness without a window | C++ keeps it open and the feature's Lua part draws it, from `native.shownFileDialog()` to `native.closeFileDialog(number, answer)` (`shownDialog`, `closeShown`); cancelling its future, a new Lua state or the app's end closes it |
| injected | after `native.injectFileDialogs(true)` (UI tests), in any backend | shown nowhere: `openRequest`, `answer` |
| none | otherwise, in a program for `gui` alone: its headless tests | the future fails: there is no window to show it over |

`.backends.gui` is the system's dialogs (`SDL_ShowFileDialogWithProperties`, modal to the main window:
`showFileDialog(Request, done)`, `abandonFileDialogs()`, `fileDialogLocation(folder, name)`; SDL gets a
number, and the open dialogs with their filter strings are in a store never destroyed; in a browser the page's own
picker, the files copied to `/files/<n>/` in memory as dropped ones are, core `$imluiFiles`), `.backends.tui` the picker's
eight `imlui.native` functions, `.backends.tui.folders` what it shows of the disk (`listFolder`: folders first, then by name with the digits by
value, on Windows with `FindFirstFileEx`, which gives each entry's attributes and size without another call, elsewhere
with `readdir`, whose entry says what it is: a folder in it is never looked at, so a dead mount in the folder listed
doesn't hold the listing, a file is for its size, and a link, which may lead anywhere, after `MayAsk` allowed it;
`startFolder`, `resolvePath`; these three answer with a future, so a drive that is gone, a network share or a dead
mount, never holds the UI; `folderPlaces` and `parentFolder`, from a path's text, ask no drive; its messages are for the
user), `.backends.tui.disk_calls` the threads those three run on (`DiskCalls`), never the background runner's, whose
Tasks lane the whole app shares: two workers; a call that hasn't returned after `diskCallTimeout` (5 s) fails with "The
drive isn't answering" from a watchdog thread, its worker is left in it (detached, holding only its own copies and
promise) and a new one takes over; until it returns, a call under its root (the drive, the network share, elsewhere the
mount the path is on, `rootAmong` over `/proc/self/mounts`, and on the root file system or where the mounts aren't
known the path itself; from the text) fails at once, and the work's `MayAsk` passes over such paths (where the picker
opens, a link in a folder listed);
past `stuckDiskCallLimit` (4) workers left in stuck calls every call fails at once; `shutdownBackground()` ends these
threads too (`addBackgroundShutdown`), `.user_file`
(`readUserFile`, `writeUserFile` through `imlui.platform.atomic_file` or in place, in a browser in memory and as a
download; `userPathProblem`; by an absolute UTF-8 path or Android's `content://` URI), `.lua_functions` (the
`imlui.native` functions behind `pickFile()` and the others, the options checked, and the UI tests'
`injectFileDialogs`, `openFileDialog` and `answerFileDialog`), `.linked` (the entry). The picker itself is Lua,
`resources/imlui/_features/filedialogs/picker.lua`, run (`dsl.runModule`) when the first one shows: a `Dialog` in
`ui.__overlays` with `__overApp`, which opens it over the popups the app has open by entering them again; its list is a
`ListView` with `__onKey` (`imlui.ui.key_pane`) and keeps the current row itself. Its F8 is a `Shortcut` in the
`Dialog`, which is a layer of keys of its own, so the app's Shortcuts are quiet meanwhile (`imlui.ui.shortcuts`). The
markdown's:
`imlui.features.markdown` (`toSpans`: inline Markdown as spans, in linear time, for any input) and `.linked`.
See [Development](development.md#testing).

**Elements.** A feature may bring element types: `LinkedFeature::registerTypes(TypeRegistry&)` registers them with
each program's types after the built-ins (`registerLinkedFeatureTypes`, called by the Engine and the headless
harness), so the generated LuaLS `types.lua` lists them only for a program that links the feature; its Lua part
defines the DSL names (`ui.Plot = ui.element("Plot")`), and its `NAMES` (`imlui_feature(charts ... NAMES Plot)`) make each a "not linked"
stub elsewhere. `charts` is the first: `Plot` moved out of the built-ins into `src/imlui/features/charts/`; the
`calendar` and `colorpicker` features followed (`src/imlui/features/calendar/`, `src/imlui/features/colorpicker/`),
then `Table` and `TreeNode` into `features/table/` and `DockSpace` into `features/docking/`. A core element may hand
part of its work to a feature through a hook the core declares and the feature fills when it registers its types:
`Window` docks through `imlui.ui.window_docking` (a `WindowDock` per Window from a factory the docking feature sets),
and has no docking without it.

**Looks.** A feature with controls draws them through a skin interface of its own, a *look* (a `FeatureLook`
subclass: `charts::ChartLook` with `chart`, `chartSize`, `drawOutset` and `tokenDefaults`), never through `Skin`, so
the `Skin` base class knows no feature. `imlui.features.looks` keeps the looks per (feature, skin name) and the
skins' bases, and finds the look a control draws with for the active skin (`activeSkinName()`: an alias's or a Lua
design's skin) in order: the skin's own look, its base's (`imlui_skin(<name> BASE <base>)`), the base's base's, then
the feature's *neutral* look, which draws only through the active skin's core controls (`skin()`) and the shared
tokens, so a skin written from scratch still draws the feature in its own style.

| Piece | Where |
|---|---|
| a skin's look | `features/<feature>/looks/<skin>.cppm`, module `imlui.features.<feature>.looks.<skin>`, declaring a `LinkedLook{feature, skin, make}` |
| its target | `imlui_feature_<feature>_look_<skin>` (alias `imlui::feature_<feature>_look_<skin>`), made by `imlui_feature_look(<feature> <skin>)`, linking the feature's and the skin's modules; the GLOBAL property `_IMLUI_FEATURE_SKIN_TARGET_<feature>_<skin>` names it |
| linking | `_imlui_feature_units` walks each of the program's skins' BASE chains and, for each linked feature, links every pair target found along them |
| the lists | the generated `imlui_features.cpp` also defines `linkedLooks()` (the linked pairs' entries) and `linkedSkinBases()` (the chains' `{skin, base}`), read by the registry on first use |
| an app's | `registerLook(feature, skin, factory)` (replaces a linked one) and `registerSkinBase(skin, base)` for a skin registered from C++ only |
| the neutral look | in the feature (`charts::NeutralChartLook`), the fallback `lookOf<L>(feature, neutral)` returns |

The charts' modules: `imlui.features.charts.look` (`ChartOptions`, `ChartTokens` and their token specs, `chartSize`,
`ChartLook`, `cellSkin`), `.draw` (`drawChart` with a `ChartPalette`: a look's colors, line width, bar radius and
readout; `chartAxis`, `chartLabel`), `.neutral` (`NeutralChartLook`, `chartLook()`: the active skin's look,
`chartLookFor(cells)`: in a terminal's cells the terminal skin's when the active one doesn't draw cells), `.plot` (the
`Plot` element), `.looks.material` (`MaterialChartLook`), `.looks.fluent` (`FluentChartLook`) and `.looks.terminal`
(`TerminalChartLook`: in cells, characters and braille dots; outside them its base's chart), `.linked` (the entry).

The table's: `imlui.features.table.look` (`TableHeaderOptions`, `TableChrome`, `TableLook`: `chrome`, `headerCell`,
`cell`, and a `TreeNode`'s line, `beginTree`/`endTree`), `.text` (`tableText`, the cell text the looks share: aligned, cut with an ellipsis, a sort arrow), `.neutral`
(`NeutralTableLook`: rows as tall as the skin's list rows, `tableLook()`), `.table` (the `Table` element), `.tree_node`
(`TreeNode`), `.sort_key` (`SortKey`, `compareKeys`: the order a `Table` sorts by), `.looks.material`,
`.looks.fluent`, `.looks.terminal`, `.linked`. Its Lua part holds `ui.Table`'s column cells (the core's `ListView` functions it uses are
on `dsl`: `listCount`, `listRange`, ...; a container's model prop and delegate are `__modelProp` and `__cells`).

The docking's: `imlui.features.docking.look` (`DockChrome`, `DockTab`, `DockLook`: `chrome`, `tab`,
`floatingFrame`), `.neutral` (`NeutralDockLook`: panes of the skin's Window surface, the skin's focus ring,
`dockLook()`), `.docking` (the named areas), `.dock_layout` (`DockLayout`), `.dock_chrome` (the pass),
`.dock_space` (the `DockSpace` element), `.window_dock` (a Window's `WindowDock`), `.looks.material`,
`.looks.fluent`, `.linked`. ImGui's docking code itself is in every program: it is compiled into `imgui.cpp`.

A look's **tokens** are the feature's (`LinkedFeature::tokens`: `charts.lineWidth`, `charts.areaOpacity`,
`charts.barRadius`), registered with the theme while the feature is linked (`registerFeatureTokens`): a theme's and a
design's `tokens` take them, `tokensOf()` lists them, and a look resolves them over its own `tokenDefaults(theme)`
(`resolveFeatureTokens`, cached per theme generation). A token named `<feature>.<name>` of a feature the program
doesn't link is ignored with a one-time warning (a design shared with a program that has it).

**The calendar and the color picker.** `calendar::CalendarLook` has `calendar`/`calendarSize`, `datePopup`, `timePopup`,
`pickerChrome` (a field's icons) and `drawOutset`; `colorpicker::ColorFieldLook` has `colorField`/`colorFieldSize` and
`drawOutset`. Their Material and Fluent looks are adapters: the drawing stays in the skins (`md::calendar`,
`md::datePopup`, `md::timePopup`, `md::colorField`; `fluent::calendar`, ..., `fluent::colorField`) as plain functions
nothing else calls, so a release program without the feature drops them with the rest of its unreferenced code. What a
calendar does under every look stays in the core too: the date model (`imlui.calendar`, which Lua's `dateLocale()`
and the OS's date preferences use), the calendar's state, options and results (`imlui.controls`), and the shared logic
(`imlui.widgets.calendar_view`, `imlui.widgets.color_field`). Their neutral looks add no theme tokens: they draw
with the scheme's roles (`primary` for the selected day, `onSurface` overlays for hover and press), the skin's
`controlRadius`, `overlayRadius` and `strokeWidth`, and the skin's own `textField`, `beginAnchoredMenu`, `menuItem`
and `focusRing`. A skin token only a feature's look draws (Fluent's `brandBackgroundInverted*`, the calendar's) names
the feature (`TokenSpec::feature`), so the skin test kit checks it where the feature is linked.

The calendar's modules (namespace `imlui::calendar`, the date model's): `imlui.features.calendar.look` (`CalendarLook`,
`PickerChrome`), `.neutral` (`NeutralCalendarLook`, `calendarLook()`), the elements `.calendar_element` (`Calendar`),
`.date_picker`, `.time_picker` and what they share, `.picker_field` (`PickerField`: the typed text until it is taken or
rejected, the popup, the focus after it), `.date_props` (`date`, `min`, `max`, `dateEnabled`) and `.picker_locale`
(their `locale` over the app's), `.looks.material`, `.looks.fluent`, `.looks.terminal`, `.linked`. The color picker's (namespace
`imlui::colorpicker`): `imlui.features.colorpicker.look` (`ColorFieldLook`), `.neutral` (`NeutralColorFieldLook`,
`colorFieldLook()`), `.color_picker` (`ColorPicker`), `.looks.material`, `.looks.fluent`, `.looks.terminal`, `.linked`.
The key hints' (namespace `imlui::keyhints`): `imlui.features.keyhints.look` (`KeyHintsLook`, `KeyHint`,
`joinedKeys()`), `.keycaps` (`KeycapLook`: the keycaps the neutral, Material and Fluent looks share, each giving its
`KeycapStyle`), `.neutral` (`NeutralKeyHintsLook`, `keyHintsLook()`), `.hint_list` (the order, the merging and the
fitting), `.key_hints` (`KeyHints`, which reads `imlui.ui.shortcuts` and labels the keys with
`imlui.input.key_label`), `.looks.material`, `.looks.fluent`, `.looks.terminal`, `.linked`.

The skin test kit draws each linked feature's controls (`LinkedFeature::controls`, each with its look's outset) in
every drawing check, puts a sample of its elements (`LinkedFeature::sampleElements`) on the SkinSwitch page, and its
`FeatureLooks` check notes per skin and feature where the look comes from (own, inherited from X, neutral);
`imlui_add_skin_tests(... REQUIRE_OWN <feature>...)` makes any but own fail.

### Backends

What shows the app is behind `platform::Window` (`imlui.platform.window`), an interface in the core: the size and the
scale, the events and the wait for them, a frame's begin, draw and present, the title, the theme. The Engine makes the
one the program links and knows no other. The core itself has no SDL.

- **A backend is a feature** declared with `BACKEND` (`imlui_feature(gui BACKEND ...)`). Its entry is a
  `platform::Backend` (`linkedBackend` rather than `linkedFeature`): its name, what makes its window, and the design it
  draws with unless the theme names one that is linked (the terminal's: `terminal`).
- **A program's backends** are those `imlui_add_app`'s `BACKENDS` (or `imlui_set_backends`) names, in that order; a
  target made with `add_executable` that names none has `gui`. The build generates them as `linkedBackends()` (`imlui.features.linked`), apart from `linkedFeatures()`: a backend has no
  Lua names, and `features()` doesn't list it. A program with `SKINS none` draws no UI and gets none.
- **`gui`** (`src/imlui/features/gui/`) is `platform::SdlWindow` (`imlui.platform.sdl_window`), with the
  renderers, the window's icon and hit test, the drops and the on-screen keyboard. What these sections say about the
  window is about it.
- **What the core asks the OS** outside a window (the clipboard, the app's folder, the languages, the dates, dark mode,
  the characters of the keyboard layout) goes through `imlui.platform.os_services`: the backend sets what it has (`SdlWindow` sets SDL's), and the core's own
  desktop code answers the rest.
- **What a feature asks of a backend** is the feature's part for it ([A part for a backend](#optional-features)): the
  file dialogs' system dialogs for `gui`, their picker for `tui`.
- **`tui`** (`src/imlui/features/tui/`) implements the same interface with no GPU: it reads ImGui's draw data
  as a grid of characters, each 8 x 16 dp.

How the terminal's parts work together, a frame at a time:

1. `TerminalWindow` waits for the terminal's bytes (`Screen::read`), which `InputParser` makes keys, text, mouse and
   paste events of. `EventQueue` gives them to ImGui (`sendToImGui`): characters read together one by one, each a key,
   the next once the app had the last one and the focus it may have asked for.
2. The app draws as always, with the `terminal` skin: every text style in the cell font (`ImFontLoader`: a glyph is one
   or two cells wide), everything laid out on cell edges, lines and marks as characters.
3. `drawCells` reads ImGui's draw data into a `Grid`: a quad of the font's is a character, found by its place in the
   atlas; any other triangle colors the cells whose centers it covers. Strokes thinner than half a cell are left out:
   lines that should show (a Canvas's strokes, a Plot's line) were made braille characters before, by the element
   (`imlui.draw.dots`: `Frame::characters()` tells it), and reach the grid as text.
4. `Screen::present` sends the escape sequences that turn what the terminal shows into the grid (`encodeFrame`: what
   changed only), in the colors the terminal has.

Ctrl+C reaches the app like any key. After the frame, `TerminalWindow::draw` closes the app when nothing took it: no text
field has the focus, and no `Shortcut` owns its route (`GetShortcutRoutingData`).

`Screen` gives the terminal back as it was when it goes, and on an exit, a crash, a signal or a console event too. Log
lines wait until then (`imlui::log::holdConsole`), as one on the screen would break the picture.

A backend that shows characters gives the UI tests a `platform::CharacterScreen` (`Backend::characters`): its fonts, the
size of a cell, and a frame's cells as text. With it the runner draws a test's frames as the terminal would, without
one ([UI tests](ui-tests.md#in-the-terminal)). Through it the tests' watch mode also gets at the real window, whose
module it can't name: `CharacterScreen::watch` sets a `platform::CharacterWatch`, which `TerminalWindow` asks about each
input before ImGui gets it (`input`: false keeps it from the app), tells of each frame (`drawn`), and takes the app's
size from when a test resized it, telling how much of it shows. A watched window doesn't close on Ctrl+C: that is the
watch's. `CharacterScreen::lastWords` is what the terminal shows if the process dies while its window has it.

`tests/terminal/` checks by link maps that a program with the terminal alone has nothing of SDL, the renderers or
ImGui's backends for them, and on Windows runs real programs in a pseudo console.

## Repository layout

imlui is a library repository. Apps live in their own repositories and add it with `add_subdirectory` (a git
submodule), `FetchContent`, or `find_package` on an installed copy (see
[Getting started](getting-started.md#1-adding-imlui-to-your-project)).

| Path | What |
|---|---|
| `CMakeLists.txt` | Project setup: `project(imlui VERSION 0.1.0)`, the options `IMLUI_BUILD_TESTS` and `IMLUI_INSTALL` (both default `ON` only at the top level), the CMake helpers, the install folders (`GNUInstallDirs`), `external/`, `src/` (`add_subdirectory(src)`), the tools, the install rules (`IMLUI_INSTALL`), the tests and the `tidy` target (top level only). Paths are relative to the project (`PROJECT_SOURCE_DIR`, `CMAKE_CURRENT_*`), so it works as a subproject. It sets `CMAKE_RUNTIME_OUTPUT_DIRECTORY` (`bin/`) and `CMAKE_EXPORT_COMPILE_COMMANDS` only at the top level, and no global flags. |
| `cmake/` | `ImluiSkins.cmake` (`imlui_skin`, `imlui_icon_pack`, `imlui_add_skin`, `imlui_add_icon_pack`, `imlui_set_skins`, `IMLUI_SKINS`: the add-on skins and icon packs and which a program links, [Add-on skins](#add-on-skins)), `ImluiFeatures.cmake` (`imlui_feature`, `imlui_add_feature`, `imlui_feature_permission`, `imlui_feature_android`, `imlui_set_features`, `IMLUI_FEATURES_STRICT`, and the build step that checks an app's scripts for features its program doesn't link, which `imlui_add_resources` schedules, with `ImluiFeatureCheck.cmake`, its script: [Optional features](#optional-features)), `ImluiFeatureTests.cmake` (`imlui_add_feature_tests`), `ImluiResources.cmake` (`imlui_add_resources`, which on Windows also adds a generated `app_icon.rc` with the file icon to an executable; `imlui_set_app_icon`, `imlui_add_pak`, and the options `IMLUI_DEV_PATHS`, `IMLUI_PACK_RESOURCES` and `IMLUI_EMBED_RESOURCES`: default `OFF` with either of the others, else `ON`; `OFF` with both others `OFF`, or `ON` with `IMLUI_PACK_RESOURCES`, is a configure error; `IMLUI_DEV_PATHS=ON` in a `Release`/`MinSizeRel` build is a configure warning unless `IMLUI_DEV_PATHS_RELEASE_OK`), `ImluiWarnings.cmake` (`imlui_set_warnings`, `imlui_set_hardening`), `ImluiSanitizers.cmake` (`IMLUI_SANITIZERS`), `ImluiLto.cmake` (`IMLUI_LTO`: ThinLTO, off by default), `ImluiSections.cmake` (a section per function, and the linker options that drop and fold them: [Binary size](#binary-size)), `ImluiCheckCache.cmake` (`IMLUI_CHECK_CACHE`: SDL's configure-check results shared between build folders, around `add_subdirectory(SDL)` in `external/CMakeLists.txt`), `ImluiLuaDefinitions.cmake` (`imlui_add_lua_definitions`), `ImluiAndroid.cmake` (`imlui_add_app`: an app's executable, or on Android its `libmain.so` and `<target>_apk`) and `ImluiAndroidApk.cmake` (that target's build steps, run with `cmake -P`), `ImluiTidy.cmake` (the `tidy` target, which runs `ImluiTidyFile.cmake` on each file), `ImluiLuaCheck.cmake` (the `lua_check` target), `ImluiInstall.cmake` and `imluiConfig.cmake.in` (the install rules and the package, see [Install layout](#install-layout)). The functions are global once included, so a parent project calls them after `add_subdirectory`; the installed package's config includes `ImluiResources.cmake` and `ImluiWarnings.cmake` the same way. Each file meant for `include()` has an include guard (`include_guard(GLOBAL)`); `ImluiTidyFile.cmake` has none: it is a script `ImluiTidy.cmake` runs with `cmake -P`, once per file it checks. The sanitizer flags are also usage requirements of `imlui_lua` (so of everything that links imlui), as importing a module needs the flags it was built with; an app includes `ImluiSanitizers.cmake` itself before `add_subdirectory` only to instrument its targets that don't link imlui. |
| `android/` | What `imlui_add_app` (`cmake/ImluiAndroid.cmake`) packages into an app's APK: `java/org/imlui/ImluiActivity.java` (SDL's `SDLActivity` set up for imlui: `libmain.so`'s `main`, edge to edge, the safe area without the gesture insets, the system bars' icons, and the Java sides of the features the app links, `ImluiActivity.Feature`: [Optional features](#optional-features)), `AndroidManifest.xml.in` (the manifest template), `res/` (the theme `ImluiTheme`), `libmain.map` (the version script: `main`, `JNI_OnLoad` and imlui's Java classes' native methods, `Java_org_imlui_*`). With SDL's Java side (`external/SDL/android-project/`), and `cmake/ImluiAndroidApk.cmake`, the build steps of `<target>_apk` (javac, d8, aapt2, zipalign, apksigner) and the adb steps of `<target>_run` and `<target>_logcat`. See [Getting started](getting-started.md#your-first-android-app). |
| `cmake/toolchains/android-clang.cmake`, `tools/android/build-toolchain.sh` | The Android cross build (the resource tools for the build machine: `ImluiResources.cmake` builds them as an `ExternalProject`): the toolchain file (the host clang, the NDK's sysroot, a static libc++ with `import std`; finding them, the NDK and the host clang's libc++, in one folder, `IMLUI_ANDROID_ROOT`, and stopping when the libc++ was built for another clang version), and the dev-time script that downloads the NDK and LLVM sources and builds that libc++, and with `SDK=1` installs the SDK and a JDK into the same folder ([Getting started](getting-started.md#android)). |
| `cmake/toolchains/emscripten.cmake`, `cmake/ImluiWeb.cmake`, `cmake/ImluiWebPwa.cmake`, `web/` | The web build: the toolchain, `imlui_add_app`'s web part, the page template, the manifest and the service worker of an app to install (`PWA`) and the JavaScript side of the storage, the clipboard and the user's files |
| `cmake/presets/android.json` | The hidden configure presets an app's `CMakePresets.json` includes and inherits for its Android builds (`imlui-android-arm64`, `imlui-android-x86_64`, over `imlui-android-base`), which name the toolchain file through `IMLUI_CMAKE_DIR` (default: `vendor/imlui/cmake` in the app's tree); imlui's own `android-*` presets inherit them too ([Getting started](getting-started.md#your-first-android-app)). |
| `src/CMakeLists.txt` | The library targets: `imlui_lua` (`wrap/lua.cppm`), `imlui_glob` (`imlui/resources/glob.cppm`, shared with the resource tools), `imlui_core` (every other `.cppm` under `src/` but the add-on skins', icon packs' and features' folders, globbed, and the implementation units `imlui/app/config.cpp`, `imlui/skin/linked.cpp` and `imlui/features/linked.cpp`), `imlui` (alias `imlui::imlui`: the library's own files, `imlui_add_resources(imlui resources/resources.lua NAME imlui)`, and `imlui/app/default_config.cpp`, linking `imlui_core`), with `IMLUI_INSTALL=ON` the install's embedded copy `imlui_files_install` (see [Embedding or not](#embedding-or-not)), the check that a program linking `imlui` chose its skins (a generator expression on `imlui`'s link interface), and their install rules (CMake records a module file set's install folder only from rules in the target's own directory). It adds every add-on folder (`src/imlui/icons/<name>/`, then `src/imlui/skin/<name>/`, then `src/imlui/features/<name>/`, each with a one-line `CMakeLists.txt`: `imlui_icon_pack(<name>)`, `imlui_skin(<name> ICONS <pack>)`, `imlui_feature(<name>)`), found by folder ([Add-on skins](#add-on-skins), [Optional features](#optional-features)). |
| `src/imlui/features/<name>/` | The optional features, each an add-on ([Optional features](#optional-features)); `src/imlui/features/linked.cppm` and `linked.cpp` are the core's side. |
| `src/imlui/`, `src/wrap/` | The library's modules (see the module map below). |
| `src/resources/` | The library's resources: `resources.lua` (the manifest), the Lua side (`imlui.lua`) and the editor definitions of the DSL and the editor plugin (`definitions/imlui.lua`, `definitions/plugin.lua`, which `--lua-defs` copies out), embedded at `imlui:/`. No `.cppm` here, so the module globs never see it. |
| `tools/` | `imlui_rc` and `imlui_pack`, the build-time resource tools, with the aliases `imlui::imlui_rc` and `imlui::imlui_pack`. `imlui_add_resources` and `imlui_add_pak` run them by those names, which an installed package defines too (imported executables), so the helpers work the same in every mode. |
| `tests/` | `imlui_tests` (GoogleTest), `imlui_material_only_tests` (`material_only/`: a program that links no add-on skin), `imlui_core_only_tests` (`core_only/`: a program that links no feature), `imlui_feature_<name>_tests` (`features/<name>/`), `support/` (test-only modules), `smoke_host/` (the test app host `imlui_smoke_host`), `data/` (fixtures: `smoke_app/`, `smoke_pak.lua`, test images), `smoke_run.cmake`, `smoke_modes.cmake` (the dev/shipped parity test), `package/` (the package tests: a consumer app built with each way of adding imlui, see [Development](development.md#package-tests)). |
| `external/` | Vendored third-party code (see [Third-party code](#third-party-code)). |
| `docs/` | This documentation. |

## Install layout

With `IMLUI_INSTALL=ON` (the default when imlui is the top-level project), `cmake --install <build> --prefix <prefix>`
installs a CMake package that apps load with `find_package(imlui 0.1 CONFIG)` (`cmake/ImluiInstall.cmake`, and the
library's own rules in `src/CMakeLists.txt`):

| Path under `<prefix>` | What |
|---|---|
| `bin/` | `imlui_rc`, `imlui_pack`: imported as `imlui::imlui_rc`, `imlui::imlui_pack`, which the helpers run. Not in a cross-compiled install (Android): it builds no tools, nor installs their source, so an app built against it sets `IMLUI_HOST_TOOLS_DIR` to a native build's or install's (see [Getting started](getting-started.md#android)). |
| `lib/` | `imlui_core` (the modules, exported as `imlui::imlui`, which an app links), `imlui_files` (the library's own files, embedded, and `defaultConfig()`: `imlui::imlui_files`, linked by `imlui::imlui`), `imlui_lua` (`imlui::imlui_lua`), `imlui_glob` (`imlui::imlui_glob`), each add-on skin's `imlui_skin_<name>_core` (its modules: `imlui::skin_material`, `imlui::skin_fluent`, what a program that chooses the skin links) and `imlui_skin_<name>_files` (its fonts, embedded: `imlui::skin_<name>_files`, linked by `imlui::skin_<name>`), each icon pack's and each feature's the same (`imlui::icons_<name>`, `imlui::icons_<name>_files`, `imlui::feature_<name>`, `imlui::feature_<name>_files`), and the test support's `imlui_testing_core` (its modules: `imlui::testing`, which a UI test or skin test program links) and `imlui_testing_files` (its files, embedded: `imlui::testing_files`, linked by `imlui::testing`), `imlui_testing_camera` and `imlui_testing_microphone` (made-up ones for an app's tests: `imlui::testing_camera`, `imlui::testing_microphone`) and `imlui_testing_recording` (recordings that fail: `imlui::testing_recording`), all static. The build tree's targets `imlui`, `imlui_skin_<name>`, `imlui_icons_<name>` and `imlui_testing` aren't installed. |
| `lib/imlui/` | The vendored static libraries the library needs: `imlui::ext_lua`, `ext_imgui`, `ext_sdl3` (with `ext_sdl3_headers`), `ext_stb_image`, `ext_stb_image_write` (the PNGs of `screenshot()` and `imlui::testing`), `ext_zstd` (the decompressor). Link-only for the app, except through the modules' BMIs. And GoogleTest, imlui's copy (`imlui::gtest`, `imlui::gtest_main`), for an app's test programs and `imlui_add_skin_tests`. |
| `lib/cmake/imlui/` | `imluiConfig.cmake` (finds Threads, includes the targets and the helpers), `imluiConfigVersion.cmake` (`SameMinorVersion`: 0.1 accepts 0.1.*, not 0.2), `imluiTargets*.cmake`, `cxx-modules/` (which module each interface unit provides, per configuration), `ImluiResources.cmake`, `ImluiSkins.cmake`, `ImluiFeatures.cmake` and `imluiAddons.cmake` (generated by imlui's build, `_imlui_write_addons_declarations`: the config declares imlui's skins, icon packs and features with it), `ImluiWarnings.cmake`, `ImluiLuaDefinitions.cmake`, `ImluiUiTests.cmake` and `ImluiUiTestsDiscover.cmake` with `uitest.lua` (`imlui_add_ui_tests` and the UI test files' definitions), `ImluiSkinTests.cmake` with `skin_tests_main.cpp` (`imlui_add_skin_tests` and its programs' `main()`), `ImluiFeatureTests.cmake` (`imlui_add_feature_tests`), `ImluiAndroid.cmake` and `ImluiAndroidApk.cmake` (`imlui_add_app`, with `android/`: `ImluiActivity`, SDL's Java side in `android/sdl-java/`, the manifest template, the theme, the version script and `ic_launcher.png`, imlui's icon; installed by every build), `imlui_icon.ico` (the Windows executable icon `imlui_add_resources` compiles into an app), `toolchains/android-clang.cmake` and `presets/android.json` (the Android toolchain file and the presets that include it, laid out as in the source tree). |
| `include/imlui/modules/` | The module interface units, as laid out in `src/` (`imlui/...`, `wrap/...`; each add-on's in its folder, `imlui/skin/<name>/`, `imlui/icons/<name>/`, `imlui/features/<name>/`). Not `imlui.embedded.imlui` nor an add-on's `imlui.embedded.imlui_skin_<name>`: in an install they're private to `imlui_files` and the add-ons' `_files` libraries, whose archives hold the blobs. |
| `include/imlui/ext/<name>/` | The vendored headers the wrappers include in their global module fragments: `lua/` (`lua.h`, `lualib.h`, `lauxlib.h`, `luaconf.h`), `imgui/` (the ImGui headers, the SDL3, OpenGL3 and SDL_GPU backend headers, `imlui_imconfig.h`), `SDL/SDL3/` (with the `SDL_revision.h` the build generated), `stb/` (`stb_image.h`, `stb_image_write.h`), `miniaudio/` (`miniaudio.h`), `harfbuzz/` (HarfBuzz's `.h` headers), `sheenbidi/SheenBidi/`, `zstd/` (`zstd.h`, `zstd_errors.h`), `googletest/gtest/`. Each is its `imlui::ext_*` target's include folder; under `imlui/` so they never meet another copy of the same library. |
| `share/imlui/licenses/` | imlui's own license (`imlui.txt`, MIT), the vendored code's licenses and the fonts'. Lua's (`lua.txt`) is `external/lua_cxx/LICENSE.txt`, a copy of the MIT notice at the end of `lua.h` (Lua ships no license file; `package.licenses` checks the copy against `lua.h`). |

C++20 modules aren't installed as BMIs: a BMI belongs to one compiler version and one set of flags. The interface
units are installed, and the exported targets carry what compiling them needs (`IMPORTED_CXX_MODULES_*`: the compile
features, `$<$<CONFIG:Debug>:-ftrapv>`, and the link libraries whose usage requirements give the include folders and
definitions, e.g. `IMGUI_USER_CONFIG="imlui_imconfig.h"`, the `STBI_*` options). The app's
CMake (4.5+, Ninja) compiles the BMIs in the app's build. Hence:

- The vendored libraries are exported, not just linked: the wrappers' global module fragments include their headers,
  and the BMI compile needs their include folders and definitions.
- The warning flags of `imlui_set_warnings` are `$<BUILD_INTERFACE:...>`, so a newer clang's new warning can't break
  the app's build of imlui's BMIs. `-ftrapv` (Debug) is exported, and is an interface option of `imlui_lua` (so of
  `imlui`): clang refuses to import a BMI built with a different overflow setting. Sanitizer flags
  (`IMLUI_SANITIZERS`) are interface options of `imlui_lua` the same way.
- The module `std` isn't installed either, and nothing in imlui builds it: every imlui module does `import std;`, and
  CMake 4.5 builds `std` itself for any C++20-or-later target it scans for modules, the app's included (no setting), from the
  standard library's own module source (the MSVC STL's `modules/std.ixx`, or the `std` entry of
  `libc++.modules.json` / `libstdc++.modules.json`), once per set of compile options its importers use (`-ftrapv` in
  Debug, the sanitizers: clang won't import a BMI built otherwise). With an installed imlui, the BMIs the app builds
  of imlui's modules import the app's `std`. The `std` BMI is compiled with its importer's options, warnings
  included, so `imlui_set_warnings` adds `-Wno-include-angled-in-module-purview` (the MSVC STL's `std.ixx` includes
  its headers in the module purview).
- An app links `imlui::imlui`, which is `imlui_core` itself, not an INTERFACE target over it. CMake builds BMIs only
  for the modules of imported targets an app links directly (and those they import).
- The installed library's own files are always embedded and name no source folder (`imlui_files_install`, see
  [Embedding or not](#embedding-or-not)), so the package needs neither imlui's checkout nor an install-time option.
  Its `defaultConfig()` likewise gives scripts only `debug.traceback` (`EngineConfig::fullDebugLibrary` false).
  `imlui::imlui` and `imlui::imlui_files` link each other (`imlui_files` as `$<LINK_ONLY:...>`); CMake repeats them on
  the link line.
- `IMLUI_DEV_PATHS` and `IMLUI_EMBED_RESOURCES` are defined by `ImluiResources.cmake`, so they exist in the app's
  build in every mode (with their defaults) and govern the app's own `imlui_add_resources` calls.

## Module map

All project code is C++23 modules in `src/`. Each module exports one class or one family of functions, and the
implementation goes after `module :private;`. See [Development](development.md#module-conventions).

The layers import downward only (the rule is in `CODE_STYLE.md`): the wrappers (`src/wrap/`) and the base modules
(the logger, color, theme, Lua bridge, diagnostics, the pen and touch input) first, then `imlui.runtime.*`, then side by side `imlui.types.*` and the drawing
layer (the widgets, skins and controls, which import only the runtime and below), then `imlui.ui.*` (the renderer and the
elements, which draw through the skins), then the app (`imlui.app.*`, the Lua API's `imlui.lua.native`, `painter` and
`theme_table`, the umbrella). Nothing in the runtime or the type layer imports a layer above it: `Frame` and the type
registry render through `RenderHost` (`imlui.types.render_host`), which the `Renderer` implements. What still goes up:

- The diagnostics' `memory_stats`, `memory_watch` and `memory_overlay` read the type system's counts (`imlui.types`),
  and `imlui.image.image_cache` uses the runtime's threads and frame requests (`imlui.image.stream_texture` the latter): they sit above the other base modules.

### Third-party wrappers (`src/wrap/`)

| Module | Purpose |
|---|---|
| `lua` | Lua 5.5 API (Lua is compiled as C++: C++ linkage), with its macros turned into real functions (including full userdata, user values, `rawgetp`/`rawsetp`, `raise`, `reservehash`, and `openbase`, `newstate(allocator, ud)` and `sethook` for sandboxes, `mainthread`, `liveRefs` (the live `ref()` references of a table, for the memory stats)); `newstate()` gives each state its own memory pool (the plain allocator under AddressSanitizer), `trimMemory(state, TrimOptions)` (see [Lua memory](#lua-memory)), `memoryStats` (`MemoryStats`), `heapBytes` (`collectgarbage("count")` in bytes), `getallocf`, `poisonUserdata` (under ASan, for a `newstate()` state: marks the bytes an object destroyed in place in a userdata left unaddressable until Lua frees it); `lua::Raised`, the C++ exception a Lua error is; `lua::Type` enum, `lua::ok`, `registryIndex`, ... Its own library, `imlui_lua`, which `imlui` links publicly and the resource tools use to evaluate manifests |
| `lua.stack_guard` | `lua::StackGuard`: restores the stack top on a normal scope exit (not while a Lua error unwinds it) |
| `imgui` | Re-exports the ImGui API subset that imlui uses (types, flags, `ImGui::` functions, the user-texture calls `RegisterUserTexture`/`UnregisterUserTexture`); macros become `constexpr` functions; `imgui::discardWindows` deletes windows nothing submits any more (ImGui has no call for it), `imgui::windowCount`; `imgui::alignClipRects` moves the left and top edges of a frame's clip rects to whole framebuffer pixels between `ImGui::Render()` and the backend's drawing (`SdlWindow`, for every viewport, and the headless harness before its screenshots): the OpenGL, SDL GPU and Vulkan backends size their scissor from the clip rect's size, truncated on its own, so a rect starting at a fraction of a pixel lost the column before its right edge and a row (at its bottom; under OpenGL, which counts from the bottom, at its top), which Direct3D's keep (an outlined field's notched border, clipped to a Grid's last column, lost its right edge) |
| `stb_image` | stb_image (PNG and JPEG only, from memory) in namespace `stbi`, and `AllocationLimit`, the most bytes an allocation of a decode may have; the implementation is compiled in `external/imlui_stb_image.c` |
| `stb_truetype` | A private, static copy of ImGui's stb_truetype (`imstb_truetype.h`) for `imlui.theme.font_check` and the color glyphs' layers (`imlui.theme.color_font`), in namespace `stbtt`: `initFont`, `findGlyphIndex`, `getGlyphBox`, `getGlyphShape`, `freeShape`, the metrics and rasterizer (`scaleForPixelHeight`, `getGlyphHMetrics`, `getGlyphBitmapBox`, `makeGlyphBitmap`), and `AssertWatch`, which tells whether an `STBTT_assert` tripped (recorded in `errno` instead of aborting). ImGui's own copy is `STBTT_STATIC` inside `imgui_draw.cpp` and aborts on an assert, so this one is compiled separately |
| `imlui.platform.window` | `platform::Window` + `Window::Config`: what shows the app, an interface (`waitEvents` says what it received: `Window::Received`, nothing, hover or input), and `platform::Backend`, which makes one (see [Backends](#backends)); for the UI tests, `CharacterScreen` and `CharacterWatch` |
| `imlui.platform.os_services` | `OsServices`, `setOsServices`: what the core asks the OS outside a window (the clipboard, the app's folder, languages, dates, dark mode, the character a key types on the keyboard layout, the screen kept on), from the backend or the core's own desktop code |
| `imlui.platform.sdl_window` | `platform::SdlWindow`, the `gui` backend's: SDL3 window, ImGui context, the ImGui platform backend and a `RenderBackend` (`create()` starts SDL and ImGui, `open(GraphicsApi)` makes the OS window with a renderer, falling back to the other one; `rendererDescription()`), refresh and content-scale callbacks, `waitEvents`, `postEmptyEvent`, `setScaledSize`, `refreshRate` (of the window's monitor, cached), `setTitleBarColors` (DWM on Windows: dark mode, caption and text colors), `setIcon` (RGBA pixels, through `imlui.platform.window_icon`; nothing on Android and in a browser, where the APK and the page give the icon), `setViewports` (ImGui's multi-viewports; turned on before the first `NewFrame` only), `setDocking` (ImGui's docking, applied at the next `beginFrame`), `setTitleBar` / `titleBar` (a borderless window for `titleBar = false`, its DWM shadow and rounded corners) and `setHitTest` (`SDL_SetWindowHitTest`), `minimize` / `maximize` / `restore` / `maximized` / `focused` / `size`, `safeArea` (`SDL_GetWindowSafeArea`'s insets, see [Safe area](#safe-area)); `vsyncPauses` (the polls that paused vsync for a live resize, for tests); on Android `setTitleBarColors` asks the activity for the system bars' icons (`androidSystemBarsCommand`); `draw` aligns each viewport's clip rects to whole pixels before the backend draws them (`imgui::alignClipRects`); `captureNextFrame(done)` reads back the next presented frame (`FrameCapture`, for `screenshot()` and `--screenshot`; asked before `open()`, it waits for the renderer) |
| `imlui.platform.window_hit` | `windowHitTest(x, y, width, height, maximized, border, HitAreas)`: the hit test of a window without the title bar as a pure function (`WindowHit`: `Normal`, `Draggable`, the eight resize edges; `HitRect`, `HitAreas`: the last frame's drag areas and pointer probe, `probeTolerance`), `windowHitName`. No SDL; `imlui.platform.window` maps it to SDL's. See [Windows without a title bar](#windows-without-a-title-bar) |
| `imlui.platform.window_icon` | `WindowIcon`: the native window's icon, for `imlui.platform.window`. `SDL_SetWindowIcon`, except on Windows, where SDL leaks 3 GDI objects and 1 USER object a call (a shared icon `DestroyIcon` doesn't free) and this makes, sets (`WM_SETICON`, big and small) and destroys the `HICON` itself. An unchanged icon isn't set again |
| `imlui.platform.windowed_fullscreen` | `WindowedFullscreen`: fullscreen on Windows as a borderless window over its monitor (`available` is false elsewhere, where `SdlWindow` uses SDL's). `enter` takes the frame off, turns off DWM's corners, border and transitions, marks the window as fullscreen for the taskbar (`ITaskbarList2`) and covers exactly the monitor's rect; a subclass keeps it so when SDL sets styles or the display changes. `leave` puts back the bounds, or maximized (`leaveMaximized`, `setSize`: what a write during fullscreen makes of it) |
| `imlui.platform.graphics_api` | `GraphicsApi` (`Auto`, `OpenGL`, `Gpu`, `Direct3D12`, `Vulkan`, `Metal`): the renderer asked for or in use; `parseGraphicsApi`/`graphicsApiName` (the `renderer` prop's names), `defaultGraphicsApi()` (what `Auto` is), `isGpuApi` |
| `imlui.platform.render_backend` | `RenderBackend`, what `Window` draws through: `prepareWindow()` (window flags), `attach(window, vsync)`/`detach()` (the context or device claim and the ImGui backends), `setVsync`, `newFrame`, `draw(drawData, clear)`, `renderPlatformWindows`, `present`, `surfaceRenewed`, `maxTextureSize`, and for a lost device `lost` and `restart(window, vsync)` (see [Renderers](#renderers)); `captureNextPresent(done)`: the next frame `present()` shows, read back inside it (SDL_GPU draws the frame once more into a texture of the swapchain's format and downloads it, waiting on the frame's fence; OpenGL `glReadPixels` of the back buffer before the swap). SDL and ImGui types in its interface, so only the wrappers use it |
| `imlui.platform.opengl_backend` | `OpenGLBackend`: an SDL GL 3.3 core context, `imgui_impl_opengl3`. With `imlui.platform.opengl_shader_pictures` the only module with GL headers; the few GL functions it calls itself come from `SDL_GL_GetProcAddress`, so nothing links the GL library (`imgui_impl_opengl3` loads its own) |
| `imlui.platform.gpu_backend` | `GpuBackend`: `create(GraphicsApi)` makes an SDL_GPU device (null when SDL can't), which claims the window; `imgui_impl_sdlgpu3`. Notices a lost device and makes another. With `imlui.platform.gpu_texture_uploads` and `imlui.platform.gpu_shader_pictures`, the only modules with `SDL_gpu.h` |
| `imlui.platform.surface_frames` | `SurfaceFrames`: which frames OpenGL ES put on Android's surface are followed by another: `renewed()`, `shown(fits)`; it knows no SDL ([why](#app-lifecycle)) |
| `imlui.platform.surface_claim` | `SurfaceClaim`: SDL_GPU's claim of a window whose surface the system takes away and makes anew (Android): `take()`, `release()`, `lost()`, on calls it is given, so it knows no SDL ([why](#app-lifecycle)) |
| `imlui.platform.gpu_shader_pictures`, `imlui.platform.opengl_shader_pictures` | `GpuShaderPictures`, `OpenGLShaderPictures`: `imlui.image.shader_picture` on SDL_GPU (Direct3D 12 and Vulkan) and on OpenGL (see [Renderers](#renderers)) |
| `imlui.platform.gpu_texture_uploads` | `GpuTextureUploader` (`update(textures)` → `GpuTextureUploads`, `stagingBytes()`, `maxStagingBytes`, `largeStagingBytes()`, `maxLargeStagingBytes`): what ImGui's texture list asks of an SDL_GPU device (create, update, destroy), a frame's uploads batched through one staging buffer it keeps, a video's frames through one of their own (see [Renderers](#renderers)) |
| `imlui.platform.pointer_events` | `forwardPointerEvent(event, window, queuedBefore)` and `imguiQueuedEvents()`: after the ImGui backend handled an SDL event, marks the mouse events it queued for a pen (`SDL_PEN_MOUSEID`) as `ImGuiMouseSource_Pen` (the backend says mouse), and hands the main window's pen, finger and pinch events to `imlui.input.pointer_input` (SDL's pen-made fingers left out). Injected input owns ImGui's mouse until the next real pointer event (`pointerInjected()`, called by `native`'s injectors): meanwhile `dropOsPointerReadings(queuedBefore)`, after `ImGui_ImplSDL3_NewFrame()`, drops the mouse positions and the hovered viewport the backend read from the OS pointer, so an injected click doesn't depend on where the real pointer is (see [Development](development.md#scripted-ui-tests)). After the touch mouse's button-up (`SDL_TOUCH_MOUSEID`), `touchMouseLifted()` queues ImGui's mouse away (no position): ImGui's trickling input queue handles the release at the finger first, so nothing stays hovered after a tap (`native.injectTouch` calls it too); `touchMousePressed(event)`, before the backend, queues the mouse back at the next touch press (SDL sends no motion to the spot the last touch lifted from, so a tap there would press nowhere). See [Pen and touch](lua-api.md#pen-and-touch) |
| `imlui.platform.system_appearance` | `readSystemAppearance()` (`SystemAppearance`): the OS's light or dark mode (`SDL_GetSystemTheme`) and, on Android 12 and later, the dynamic color palettes, which it asks `ImluiActivity.getSystemPalettes()` for through JNI (`SDL_GetAndroidJNIEnv`, `SDL_GetAndroidActivity`); `androidSystemPalettesMethod`, `androidSystemPalettesCount`; high contrast (and a Windows contrast theme's colors) and reduced motion; `watchSystemAppearance(window)`, which reports their changes. See [System colors](#system-colors) |
| `imlui.platform.system_languages` | `readSystemLanguages()`: the languages the user prefers, best first, as tags (`SDL_GetPreferredLocales`) |
| `imlui.platform.date_preferences` | `readDatePreferences()` (`DatePreferences`): the order of a numeric date and the 12 or 24-hour clock (`SDL_GetDateTimeLocalePreferences`), the first day of the week (Windows: `GetLocaleInfoEx`; elsewhere `firstWeekdayOf` the preferred locale's country) |
| `imlui.platform.text_input` | The on-screen keyboard's platform side (see [On-screen keyboard](#on-screen-keyboard)): `textInputProperties(keyboard::Options)` (pure: `TextInputProperties`, SDL's `SdlTextInputType` / `SdlCapitalization`, autocorrect, multi-line, Android's `inputType` and `imeOptions`), `installTextInput(window)` / `uninstallTextInput()` (around the ImGui backend's IME callback), `handleTextInputEvent` (keyboard shown or hidden, the activity's height report, an input method's composition: `SDL_EVENT_TEXT_EDITING` to `text_edit::setComposition`), `syncTextInput()` (before each frame: a composition the field dropped canceled with `SDL_ClearComposition`, a changed request, a held-back stop, a keyboard asked for again); `androidImeOptionsCommand`, `androidRestartInputCommand` (ImluiActivity's messages); the JNI method `Java_org_imlui_ImluiActivity_nativeKeyboardInset` |
| `imlui.platform.permissions` | The OS's side of the runtime permissions (see [Lua API: Permissions](lua-api.md#permissions)): on Android ImluiActivity's `permissionStates`, `requestPermissions`, `permissionRequestInFlight` and `openAppSettings` through JNI (`androidPermissionStates`, `androidRequestPermissions`, `androidPermissionRequestInFlight`, `androidOpenAppSettings`; the request code `androidPermissionsRequestCode` and the methods' names, checked against the Java by `android.constants`), its `nativePermissionsResult` callback (Android's UI thread: the handler set by `setPermissionsResultHandler` posts), `SDL_RequestAndroidPermission` and `checkSelfPermission` for an activity of the app's own; `androidSdkVersion()`; on Windows `windowsConsentDenied(store)` (the privacy settings in the registry: advapi32's `RegGetValueW`) and `openSettingsUri` (`SDL_OpenURL`) |
| `imlui.platform.system_fonts` | `systemFontFolder()`: the OS's font folder (`SHGetKnownFolderPath(FOLDERID_Fonts)` on Windows; nullopt elsewhere). See [System fonts](#system-fonts) |
| `imlui.platform.host_loop` | An event loop the host owns (the library's only file with Emscripten's API): `hostOwnsLoop`, true in a browser, and `startHostLoop(step)`, which has the page call `step` once a frame; `mobileBrowser()`, a phone's or a tablet's |
| `imlui.platform.web_keyboard` | The on-screen keyboard in a browser (see [On-screen keyboard](#on-screen-keyboard)), for `imlui.platform.text_input`: `webKeyboard(keyboard::Options)` (the attributes of the page's field), `textEdit(from, to, caret)` (the change between two texts), `TextMirror` (keeps the page's field and the text input being edited the same), and in a browser `showWebKeyboard` / `hideWebKeyboard` / `syncWebKeyboard` |
| `imlui.platform.web_page` | The page of a web app, for `imlui.platform.window`: `watchPageInsets(window)` and `pageInsets()` (what the screen covers, CSS's `env(safe-area-inset-*)`; a change is an `SDL_EVENT_WINDOW_SAFE_AREA_CHANGED`), `setPageColor(rgb)` (the bars around the page), `watchPageGraphics(window)` (the canvas's WebGL context lost or restored, as `SDL_EVENT_RENDER_DEVICE_LOST` / `_RESET`). Nothing elsewhere |
| `imlui.platform.leak_report` | The debug CRT's heap tracking (the library's only file with `crtdbg.h`): `heapCheckpoint()` / `leaksSince()` (the blocks allocated after a checkpoint and still live), the exit-time leak report (`enableExitLeakReport`: the Engine, the test executable), `LeakIgnoreScope` and `newUntilExit<T>()` (a never-deleted singleton left out of the report, emptied right before it). No-ops outside debug builds on Windows. See [Development](development.md#the-exit-time-leak-report) |
| `imlui.platform.memory` | `privateBytes()` (the process's private bytes: `GetProcessMemoryInfo` on Windows; on Linux `RssAnon + VmSwap` of `/proc/self/status`, as Linux commits lazily; nullopt elsewhere), for the Engine's log line after a Lua memory trim and `imlui_bench drop`; `privateWorkingSet()` (its part in physical memory, Task Manager's number: `PROCESS_MEMORY_COUNTERS_EX2`; Linux: `RssAnon`) and `heapBytes()` (the bytes allocated in every heap of the process: `HeapSummary` over `GetProcessHeaps`; with glibc, malloc's own count, `mallinfo2`), for the memory stats; `heapCommittedBytes()` (what the heaps hold from the OS, their free space included: `HEAP_SUMMARY::cbCommitted`; with glibc, `mallinfo2`'s arenas and mapped blocks), for tests that check freed memory went back to the OS without counting a graphics driver's mappings |
| `imlui.platform.startup` | The [startup timeline](development.md#startup-timeline): `enabled()` (the environment's `IMLUI_STARTUP_TIMES`), `mark(name)` at the end of a phase (ms since the process was created, private bytes), `now()` (the same clock, from any thread), `report()` (once, after the first frame presented), `reportMemory(label, detail)`. A static initializer of the first priority marks the loader's end. |
| `imlui.platform.app_assets` | `listAppAssets(folder)`, `openAppAsset(name)` (`AppAsset`: the bytes in place and their owner), `hasAppAssets`: the files an app's package carries, on Android the APK's assets (`AAssetManager`, from the application's `getAssets()` through JNI, kept for the process; `AAsset_getBuffer`, which maps an asset stored uncompressed); nothing elsewhere. For `PakMount::openAppAsset` and `mountAssetPaks` |
| `imlui.platform.process` | `executablePath()` (from the OS: `GetModuleFileNameW`, `/proc/self/exe`), `processArguments(argc, argv)` (`ProcessArguments`: the arguments as paths, from the UTF-16 command line on Windows when `argv` is the process's own, and whether it is) |
| `imlui.platform.pref_path` | `prefPath(org, app, error)`: the per-user folder the OS gives an app, created when missing (`SDL_GetPrefPath`: `%APPDATA%\org\app` on Windows, `~/Library/Application Support/org/app` on macOS, `$XDG_DATA_HOME/org/app` elsewhere), for `imlui.storage` |
| `imlui.platform.utf8` | `validUtf8(text)`, and `repairUtf8(text)`, which puts U+FFFD where `text` isn't UTF-8: for what refuses anything else (D-Bus, a storage name) |
| `imlui.platform.file_address` | The user's files as sources: `isFullPath(source)`, `isContentAddress(source)`, `isFileAddress(source)` (either: the one rule that tells them from resource names, for `Image`, `Video` and the sounds), `filePath(utf8)`, `readFileAddress(address, known, most, accept)` (whole, unless its stamp is `known`, its start isn't accepted or it is too large; a `content://` address through `ContentFile`); on Android `ContentFile::open(address, purpose)`: the descriptor behind a `content://` address, to read or to write, closed at the end, or what Java threw. The one way to open such an address ([why not SDL](#video-feature-srcimluifeaturesvideo-target-imluifeature_video)) |
| `imlui.platform.atomic_file` | `replaceFileAtomically(target, temp, bytes)`: writes a temporary file in the target's folder, flushes it to the disk (`FlushFileBuffers`; `fsync`, `F_FULLFSYNC` on Apple) and renames it over the target (`MoveFileExW` with `MOVEFILE_REPLACE_EXISTING \| MOVEFILE_WRITE_THROUGH`, again for about 150 ms while another program holds the target, `retryWhileHeld`; `rename`, then the folder flushed; the temporary file is made with mode 0600 and gets the target's before the rename), so a crash or a power cut leaves the old file or the new one; on failure the temporary file is removed and the old file stays |
| `imlui.platform.clipboard` | The system's clipboard, text only (SDL's): `clipboardText`, `setClipboardText`, `hasClipboardText`; `useClipboard()` gives it to ImGui's text fields (the `Window`, the test harness), `injectClipboard(on)` an in-memory one in its place (UI tests; always, without an SDL window), `handleClipboardEvent` a frame when it changed and a script asked about it |
| `imlui.platform.drop_events` | `forwardDropEvent(event)`: SDL's drop events of the app's windows (files, or text with its lines joined) to `imlui.input.drop_input`; `followWantedDrops()`: the windows accept drops only while something wants them |
| `imlui.platform.log_output` | The C runtime and OS calls `imlui.log` writes through: `standardError()` (`stderr`), `stderrTakesColor()` (a console on Windows, whose virtual terminal processing it turns on, asked on every line; `isatty` and spdlog's TERM rule elsewhere; false for a file or a pipe), `openToAppend(path)` (`_wfsopen` by the UTF-16 name on Windows, shared, `fopen` elsewhere; binary; or why it can't), `localTime(t)` (`localtime_s` / `localtime_r`), `writeSystemLog(level, tag, text)` (logcat on Android, `__android_log_write`; the browser's console, `emscripten_console_log`/`warn`/`error`; nothing elsewhere) |
| `imlui.platform.stack` | `stackRemaining()`: the bytes of the calling thread's stack left below the caller (Windows and Linux; nullopt elsewhere), which the renderer checks per level (`Renderer::stackReserve`) |
| `zstd` | The zstd decompressor: `zstd::contentSize(frame)`, `zstd::decompress(frame, out)`. The tools wrap the compressor themselves (`zstd.compress`, in `tools/lib/`). |

The modules above that need SDL or the GPU (`sdl_window`, `window_icon`, `render_backend`, `opengl_backend`,
`gpu_backend`, `surface_claim`, `gpu_texture_uploads`, `gpu_shader_pictures`, `opengl_shader_pictures`, `pointer_events`, `text_input`, `web_keyboard`, `web_page`, `drop_events`) are in
`src/imlui/features/gui/`, the [`gui` backend](#backends), under the same names.

### Logging (`src/imlui/log.cppm`)

| Module | Purpose |
|---|---|
| `imlui.log` | imlui's logger, a base module of its own (namespace `imlui::log`): `info(...)` (`trace` to `critical`) with `std::format` syntax, formatted on the caller's side only when `enabled(level)` (one atomic load, no lock; also checked by Lua's `log.*` through `native.logEnabled`); `write(level, msg, source)`, `setLevel` (debug by default), `addFileSink(path)` (any file name on Windows, appending; false, with the reason logged, when it can't be opened; safe while other threads log), `flush`, `holdConsole` (a terminal app's screen: stderr's lines wait, the last 1000). A line is `[HH:MM:SS.mmm] [imlui] [level] msg` on stderr, the time, name and level colored by level on a terminal; `[YYYY-MM-DD HH:MM:SS.mmm] [imlui] [level] msg` in a log file (`\r\n` on Windows); a `source` adds `[source] ` before the message; local time; the level names spdlog used (`trace`, `debug`, `info`, `warning`, `error`, `critical`). On Android logcat (tag `imlui`, the message alone) and in a browser its console (`[imlui] msg`, at the message's level) take stderr's place. Warnings and above are flushed at once. One mutex around a line's writes, so lines never interleave; never destroyed (Lua finalizers during static destruction still log), its allocations under a `LeakIgnoreScope`. The OS calls are `imlui.platform.log_output`'s |

### Input (`src/imlui/input/`)

Base modules: the platform wrappers `imlui.platform.pointer_events` and `imlui.platform.text_input` feed them from
SDL's events, so they sit in the bottom layer with the wrappers and import only them and the base modules
(`imlui.diag.cache_registry`, `imlui.theme.dpi`).

| Module | Purpose |
|---|---|
| `imlui.input.key_chord` | `tryParseKeyChord("Ctrl+Shift+R")`: a chord's text as an ImGui key chord, or why it isn't one (`std::expected`); `tryParseShortcut`: the same for a `Shortcut` element's keys, which also take the mouse wheel (`"Ctrl+WheelUp"`); `typesCharacter`: a key that types a character into a text field (a letter, digit, punctuation, Space or the keypad's, alone or with Shift); `parseKeyChord(text, what)`: the same for a dev hotkey (the memory overlay's, the fresh reload's), logged and 0 when it can't be read |
| `imlui.input.key_label` | `keyLabel(input, options)` and `keyLabelParts`: a parsed chord as the user presses it, for the scripts' `keyLabel()` and `keyParts()`, in a `KeyLabelStyle` (`Terminal`: `r`, `R`, `?`; `Window`: keycaps, `Ctrl+S`, Shift with a symbol key the layout's character; `Mac`: `⌃⌥⇧⌘` before the key), the layout's characters an injected `KeyCharacter` (tests) or the backend's (`currentKeyLabelOptions`, from `OsServices::keyCharacter`: SDL's, the US layout's without one); `usShiftedPairs`, the US layout's shifted characters, which the terminal's input reads typed characters back with |
| `imlui.input.keyboard` | The on-screen keyboard's state (namespace `imlui::keyboard`, see [On-screen keyboard](#on-screen-keyboard)): `Options` (`InputType`, `Capitalize`, `ImeAction`, password, multi-line, signed), `request` / `requested` (the active text input's, this frame), `requestShow` / `takeShowRequest`, `focusNext` / `takeFocusNext` / `hopping` (the Next action), `setPlatformInset` / `setPlatformShown` / `hiddenBySystem` (the platform), `inject` / `injected` (dp; `native.injectKeyboard`), `beginFrame` (after `NewFrame`: the frame's inset, the editing stopped after a system hide), `inset` / `visible`, `reset` |
| `imlui.input.text_edit_state` | The text input being edited, for the rest of imlui (namespace `imlui::text_edit`), in place of `ImGui::GetInputTextState`: imlui's text editor `attach`es the field it edits (`Editor`: its item, its `EditBuffer`, multi-line or not) and `detach`es it when its state goes; `editing(id)` (imlui's editor's field being edited or kept), `activeId`, `readOnly`, `multiline`, `password`, `text`, `selection`, `select` and `setText` (the web keyboard's mirror). ImGui's `InputText` (the `ImGuiDemo` element's demo window) isn't one: it has SDL's text input from ImGui's IME data, nothing more. An input method's composition: `setComposition(text, cursor, length)` (characters, as SDL counts them) and `endComposition()` from the platform, `composition()` (`Composition`: its text, caret and converted part in bytes) and `compositionRevision()` for the editor, `cancelComposition()` (the editor dropped it) and `takeCompositionCancel()` (the platform, before each frame: dropped, or the text input it was for no longer edited). Imports `imlui.text.edit_buffer` and `imlui.runtime.context_key` |
| `imlui.input.drop_input` | What another program drags over the app (namespace `imlui::drop`): `over`, `leave`, `dropped` (the platform, `native.injectDrop`), `waiting` and `take` (`DragDrop`, once a frame), `wantDrops` / `unwantDrops` / `setWantHandler` (whether the system lets the user drop) |
| `imlui.input.pointer_input` | Pen and touch beyond ImGui's mouse (namespace `imlui::pointer`): fed by the platform and the injectors (`penMotion`, `penAxis`, `penButton`, `penTouch`, `penProximity`, `touch`, `pinch`), read per frame (`penSamples`: one `PenSample` per pen update, `Down`/`Move`/`Up` while touching and `Hover` in range above the tablet, `pen` (with distance, slider and tangential pressure), `lastPenDown`, `touchSamples`, `fingers`, `pinchScale`); what is fed while frame N is current belongs to frame N + 1, like ImGui's input queue; the events of frames on which nothing asked only leave their state (an element that comes into view gets no earlier input), and each contact has its number (`PenState::press`, `Finger::press`), so an element hidden during a stroke sees that it ended though the pen or a finger is down again |

### Color (`src/imlui/color/`)

| Module | Purpose |
|---|---|
| `imlui.color` | `Color` (sRGB `r,g,b,a`), `mix`, `overlay`, `parseHex` (`#` required), `colorFromRgb`, `toHex`, WCAG 2's `relativeLuminance` and `contrastRatio` |
| `imlui.color.oklch` | `Oklch`, `toOklch`, `fromOklch` (gamut mapped), `toneToOkL` |
| `imlui.color.tonal_palette` | `TonalPalette { hue, chroma }` with `tone(t)` |

### Calendar (`src/imlui/calendar/`, namespace `imlui::calendar`)

| Module | Purpose |
|---|---|
| `imlui.calendar` | Dates and times without a time zone, pure functions over `std::chrono`'s calendar (years 1 to 9999): the ISO strings of the Lua API (`parseIsoDate`, `isoDate`, `parseIsoTime`, `isoTime`), `addDays`, `addMonths`, a month's grid (`gridDay`), `DateLimits`, `TimeLimits`, `timeOptions` (a list's times), `Locale`, writing by a pattern (`formatDate`, `formatTime`, `dateHint`) and reading what a user typed (`parseDate`, `parseTime`) |
| `imlui.language` | The app's language, the C++ side: the system's languages (`setSystemLanguages`, `injectSystemLanguages` for tests), the app's `Choice`, and imlui's own texts translated (`setOwnTranslations`, `text(english)`) |
| `imlui.language.own_texts` | Those texts in English (`ownTexts()`), in the library the resource tools share (`imlui_glob`) |
| `imlui.calendar.locale` | The app's `Locale`: English, the words the app's translations have over it (`languageChanged`), the OS's `Preferences` over it (`setPlatformPreferences`, `injectPreferences` for tests), the script's `LocaleOptions` over those (`setAppLocale`), an element's last (`applied`, `problemsOf`); `appLocale`, `appLocaleGeneration` |

### Theme (`src/imlui/theme/`)

| Module | Purpose |
|---|---|
| `imlui.theme.dpi` | `contentScale`/`setContentScale`, `zoom`/`setZoom`, `zoomStep`, `dpiScale` (their product), `dp(v)` |
| `imlui.theme.scheme` | `Scheme` (all M3 color roles, and success and warning beside error), `roles()`, `findRole`, `generateScheme(seed, dark)`, `schemeFromPalettes(palettes, dark)` (Android's dynamic color), `schemeFromContrast(colors)` and `isDarkContrast` (high contrast) |
| `imlui.theme.system_colors` | What the OS says about the app's look: `SystemColors` (`dark`, `palettes`, `highContrast`, `contrast`, `reducedMotion`), `ContrastColors`, `contrastColors(dark)` (imlui's own contrast themes), `systemColors()`, `setSystemColors` (true when they changed), `systemColorsGeneration`; Android's palettes: `SystemPalette` (13 stops, `stopTones`, `stopNames`, `tone(t)`), `SystemPalettes`, `systemPalettesFrom(argb)`. See [System colors](#system-colors) |
| `imlui.theme.typography` | `TextStyle`, `Weight`, `textStyleInfo`, `textStyleFromName`, `TypeScale` (+ `TextStyleInfo`), `baseTypeScale()` (the neutral one), `useTypeScale`/`typeScale`, `loadFonts(resources)`, `font` (the scope's face override, else the theme's face for the weight), `fontSize` (the style's, or a `TextSizeScope`'s: a `Text`'s `size`), `fontPixels` (at most `maxTextPixels`, 512), `linePixels` (`GetFontSize()` inside `pushFont`, without the push), `pushFont`, `lineAdvance` (a line height), `lineOverhang` (how far letters reach outside a line) |
| `imlui.theme.font_library` | The text fonts in the atlas, one per resource name + fallback list, reused while the bytes are unchanged: `FontSet` (a theme's `regular`, `medium`, `fallback`, `named`), `resetFontLibrary(resources)`, `clearFontLibrary`, `loadFontSet` (adds fonts, returns errors; safe in a frame), `useFontSet` (makes a set current and removes fonts no longer needed; between frames), `setFaceCompanions(face, companions)` (fonts merged into one face for what it lacks, after the theme's fallbacks, or in place of a range of its characters; for skins), `regularFace`, `mediumFace`, `namedFont`, `declaresFont`, `faceOverride`/`setFaceOverride`, `setEmojiFonts`/`emojiFonts`/`emojiFontRead(name)` (the fonts merged last into every text face, in order, each read on the first emoji the ones before it lack), `libraryFontCount`, `fontCheckCount` |
| `imlui.theme.color_tables` | `ColorTables::read(bytes)`: a font's COLR version 0 records and first CPAL palette, every offset and count checked (an error when broken, empty when absent); `layersOf(glyph)`, `layerGlyphs()`, `color(index)`, `foregroundColor`, `maxColorLayers` |
| `imlui.theme.color_font` | The color glyph `ImFontLoader` (`colorFontLoader(atlas)`: nullptr when the atlas has another loader than stb_truetype's), `hasColorGlyphs(bytes)`, the deferred font (`deferColorFont(read)`, `makeDeferredSource(cfg, font, atlas)`, `wasRead`), `isEmoji`, `isInvisibleJoiner`, `invisibleJoinerRanges` |
| `imlui.theme.glyph_boxes` | `withWholeBoxes(bytes)`: a copy of a TrueType font whose composite glyphs' boxes hold their parts, where the file has them too small (Selawik's `…` and `„`). |
| `imlui.theme.font_check` | `fontMetrics(bytes)`: the scale that makes a font's em the font size, and its baseline. `checkFont(bytes)`: why font data can't go to ImGui (`notAFont`, or what is damaged), nullopt when it can; a structural check of what stb_truetype reads, then the glyphs ImGui can draw: TrueType outlines decoded like `stbtt_GetGlyphShape`, CFF charstrings run through stb_truetype. `fitsAtlas(w, h, size)`: the glyph boxes it accepts, which the `font` fuzz target checks bitmaps against |
| `imlui.theme.font_face_scope` | `FontFaceScope`: RAII override of the type scale's faces with a named font (the `font` prop) |
| `imlui.theme.icons` | The icon pack registry: `loadIcons(resources)` (every linked pack's font and codepoints), `clearIcons()` (forgets the fonts and the resources), `addIconPack(pack)`, `removeIconPack(name)`, `iconPackNames`, `findIconPack`, `iconPackFont`, `iconPackCode(pack, name, pixels)`, `useIconPack(name)`/`activeIconPack`, `IconAlias`, `useIconAliases`/`iconAlias` (the theme's `icons`), `appIcon(name)` (an app's name through them), `iconGlyph(name, pixels)` (+ `IconGlyph`: the font, text and pack an icon draws with), `hasIcon(name)`, `showsIcon(name)`, `setMissingIconWarnings`, `reportMissingIcon(name)`, `setIconDrawRecorder`/`noteIconDrawn` (the skin test kit's). See [Icon packs](#icon-packs) |
| `imlui.theme.icon_pack` | `IconPack`: a pack's name, font, codepoints, design sizes and `centerInk` |
| `imlui.theme.linked_icons` | `LinkedIconPack` (a pack's name, `pack`, `packages`, `mount`), `linkedIconPacks()` (defined by the unit the build generates for each program, see [Icon packs](#icon-packs)), `linkedIconPackPackages()`, `mountLinkedIconPacks()` (`linked_icons.cpp`) |
| `imlui.icons.material.linked`, `imlui.icons.fluent.linked` | The packs' entries (`material_icons::linkedIconPack`, `fluent_icons::linkedIconPack`), in their own targets (`imlui_icons_<name>_core`) |
| `imlui.theme.system_fonts` | The OS's fonts as `system:/fonts/<file>`, for a theme that names one: `systemFont(file)`, `systemFontExists(name)`, `readSystemFont(name)`, `isSystemFont(name)`, `setSystemFontsEnabled(on)` and `systemFontsEnabled()` (off in tests). See [System fonts](#system-fonts) |
| `imlui.theme.theme` | `defaultDesign()`/`setDefaultDesign()` (the first skin the build chose, set by the registry: `Theme::design`'s default and what an unregistered name draws with), `Theme` (+ `design`, `tokens`, `Shape`, `StyleOverride`, `fonts`), `minFontScale`/`maxFontScale`, `theme()`, `setTheme`, `applyPendingTheme` (also `useTypeScale`, `useFontSet(designFonts(theme))` and `useIconPack` with the design's `iconPack`), `designFonts`, `reapplyTheme`, `themeGeneration` (moves when the theme changes); `Design` (+ `DesignSection`, `DesignMode`, `TokenSchema`), `registerDesign`, `unregisterDesign`, `hasDesign`, `designFor` (a neutral `Design{}` before any is registered), `designTokens`, `resolveSkinTokens`, `skinTokenValues` (`SkinTokenValues`), `findToken(design, name)`, `tokenProblem(design, ...)`, `tokenSchemas`, `keyColor`; the ImGui style mapping per preset (the design's `imguiStyle`, else `applySchemeStyle`). See [Skins](#skins) |
| `imlui.theme.color_spec` | `resolveColor(spec)` against the theme in effect's scheme; re-exports `imlui.theme.scheme_color` |
| `imlui.theme.scheme_color` | Color specs against a given scheme: `resolveColor(spec, scheme)` (a role, `#hex` (hex needs its `#`; a word is a role) or `role/alpha`), `colorSpecProblem` (why a spec isn't a color: an unknown role, bad hex, a bad alpha). Imports no theme, so the theme layer resolves skin tokens with it |
| `imlui.theme.theme_for` | A theme's starting values from its design: `themeFor(design, dark)` (a whole `Theme` made as a Lua theme naming the design is), `designSeed`, `designDark` (`DesignDark`), `applyDesignMetrics`, `applyDesignColors` (the design's `DesignSection` colors, its color specs resolved against the generated scheme), `applyContrast` (`ContrastChoice`), `defaultTheme()` (an app that sets no theme) |
| `imlui.theme.style_fields` | The raw ImGui names a theme overrides: `isStyleField`, `styleFieldNames`, `styleValueProblem`, `setStyleField`, `styleField`, `maxStyleValue`, `imguiColorIndex` (an `ImGuiCol` by name) |
| `imlui.theme.skin_tokens` | `SkinTokens` (a flat design's metrics), `ButtonFill`; the generic token schema: `TokenKind`, `TokenSpec` (name, kind, doc, range, choices, `unchecked`), `TokenValue`, `TokenOverride`, `TokenResolved`, `TokenField<T>` (`tokenField<&T::m>`, `tokenField<&T::outer, &Inner::m>`), `tokenSpecs`, `readTokenValues`, `applyResolved`; the shared ones (`sharedTokenFields`, `sharedTokenSpecs`, `findToken`), `tokenValueProblem`, `tokenProblem`, `resolveToken`, `tokenValueOf` (colors as `"#RRGGBBAA"`), `applyTokenOverrides` (with the theme's scheme), the selection, hover and pressed colors' scheme defaults (`schemeTokenColor`, `schemeTokenColors`, `pressedFillFor`: the pressed fill of a hover fill alone) |
| `imlui.theme.font_scope` | `FontScope`: RAII push/pop of a text style's font |

### Lua bridge (`src/imlui/lua/`, namespace `imlui::luaui`)

| Module | Purpose |
|---|---|
| `imlui.lua.errors` | `reportError`, `errors`, `clearErrors`, `tracebackHandler`, `panicHandler`, `safeCall`, `safeRead` (a call that only reads), `changes`/`noteChange` (a count that moves when Lua may have changed tables: one sync a frame); `catchCxx` / `reportCxx` (C++ exceptions at Lua C functions: raised as Lua errors / reported), `protectedCall` (C++ code that uses the Lua API outside any Lua call, run protected), `raiseException`, `toDisplayString` (protected `tostring`, a read) |
| `imlui.lua.protected_render` | `renderProtected`: runs a render pass in protected mode, reporting an escaped Lua error and recovering ImGui's stacks |
| `imlui.lua.value` | `Value` variant (nil/bool/number/string), `pushValue`, `isBind`, `toFloat` (a Lua number narrowed safely: NaN as 0, the guard of every float prop; data that keeps NaN reads as `imlui::Sample`, `imlui.types.lua_convert_core`) |
| `imlui.lua.carried_states` | `CarriedStates`: the plain data of the old Lua state's `state {}` tables, copied out (`take`, the DSL's snapshot) and into the new state (`give`) over a hot reload; `saveStates(state)`: the old state's `savedState`s written first |
| `imlui.lua.literal` | `pushLiteral(state, text, error)`: a value written as Lua literals (tables, strings, numbers, booleans, `nil`; integers stay integers; any literal as a key) read without running code, `literalMaxDepth` (32). What `savedState` (`storage.decode`), `DockSpace { persist }` and the saved window read |
| `imlui.lua.node` | `Node`: typed, binding-aware prop reads, `set`/`setTop` (write-back), `emit` (signals) |
| `imlui.lua.element_scope` | `setScopeHooks` (the DSL's `scopeOf`, `inScope` and scope stack, at registry keys), `ElementScope` (a C++ call of an element's function runs in the element's id scope), `scopedArgs` (the same through `inScope`) |
| `imlui.lua.listeners` | `setListenerDispatch` (the DSL's `connect` dispatch, at a registry key), `callListeners` (what `ScriptObject::emit`/`notify` call after the slot), `changedSignal` (`"value"` -> `"onValueChanged"`) |
| `imlui.lua.design_table` | `registerLuaDesign` (a Lua design table → a `Design` on its base, registered with its skin alias), `isLuaDesign`, `luaDesignNames`, `saveLuaDesigns`/`clearLuaDesigns`/`restoreLuaDesigns` (the script's designs across a reload) |
| `imlui.lua.theme_table` | `themeFromTable` (Lua table → `Theme`, starting from the design's values, then a reader per section; a section that isn't a table and a key that isn't a name are reported), the readers a design table shares (`readShape`, `readStyle`, `readTokens`, `readIcons`, `readFonts`, `readColorSpecs`, each reporting under a `where` prefix; `readTokens` takes the design's skin's tokens too), `pushScheme` (`Scheme` → `{ role = "#hex" }`), `pushTokenList` (`tokensOf(design)`) |
| `imlui.lua.wall_clock` | `wallClock(state)` (`WallClock`): the local date and time by the script's `os.date` (a call compiled once per Lua state and kept in its registry: the pickers ask every frame), and when to look at it again |
| `imlui.lua.painter` | Canvas painter: `registerPainter` (the painter's methods and the paths' metatable: a path is a tagged userdata of its commands in dp, flattened when filled or stroked), `beginPaint` (with a `DotGrid` in a terminal's cells: the strokes are dots), `endPaint` (resets the transform, writes out the dots; reports a `save()` left without its `restore()`); the transform (an affine map applied to every point, gradient and stroke; text and icons rasterized at the size they show at, their quads mapped when turned); `setPainterFaultForTesting` (tests: throws inside the methods' C++-exception guard) |
| `imlui.lua.native` | `NativeHooks` (quit, reload, zoom, window size) and `registerNative`: the `imlui.native` Lua library |
| `imlui.lua.window_object` | `WindowObject`: `ui.window`, the app window's size, zoom and state for scripts (a singleton of imlui's own, [The `window` object](#the-window-object)), and `frameBegan()`, which signals what changed |
| `imlui.lua.resources` | `registerResources(state, resources, loaded)`: the `imlui.resource` Lua library (`resolve`, `read`, `exists`, `load`, `find`) and the `package.searchers` entry for `imlui:/`; `resourcesOf(state)`: the resources given there, for an element's C++ |
| `imlui.lua.storage` | `registerStorage(state, storage)`: the `imlui.storage` Lua library behind `ui.storage` (`setApp`, which the prelude's `ui.app` and `ApplicationWindow` constructor call, once per load: the prelude checks that a second naming agrees; `problem`, which the prelude checks first to raise misuse at the caller's line; `read`, `write`, `remove`, `exists`, `list`, `folder`; `decode` and `maxDepth`, `imlui.lua.literal` for `savedState`), and `storageOf(state)`, the state's `Storage` (`DockSpace { persist }`) |

### Controls (`src/imlui/controls/`, namespace `imlui`)

| Module | Purpose |
|---|---|
| `imlui.controls` | The control vocabulary every skin takes: `ButtonVariant`, `IconButtonVariant`, `ChipVariant`, `CardVariant`, `TabsVariant` (the TabBar's `variant`), `TopAppBarVariant` (the TopAppBar element draws the bar; `Skin::topAppBarChrome` takes the variant), `Overscroll` (a ScrollView's `overscroll`; `Skin::overscroll` picks it when unset: Material stretches, Fluent bounces), `Scrollbars` (a ScrollView's or the ApplicationWindow's `scrollbars`: bars, overlay or none; unset is the ApplicationWindow's, `imlui.ui.scroll_indicator`), `CaptionButton` (a TitleBar's minimize, maximize, restore and close buttons, `Skin::captionButton`), `ToastIntent` (a Snackbar's `intent`), `TooltipAppearance` (the common `tooltipAppearance`, `Skin::tooltip`), `Insets` (a padding, a side each: `Skin::beginCard`'s and `cardSize`'s), `SnackbarContent` / `SnackbarResult` (`Skin::snackbar`'s content and what was clicked), `TabInfo`, `TextFieldOptions` (its `maxLength`, `filter` and `session`), `TextEditSession` (what a text field keeps of its editing while it lives: the editor's `EditBuffer`, shared, so its selection and undo history outlive the editing; `keepSelection`: a selection the owner made is kept at the next activation), `TextFieldResult` (`changed`, `accepted` on Enter, `committed` when the input lost focus after an edit, `trailingClicked`), `DropdownOptions`, `ListItemOptions` (its `headlineSpans` and `supportingSpans`: a `StyledLine` in place of the plain text), `MenuItemOptions` (a menu row: its texts, icon slot, check mark, `closeOnClick`), `SplitMenuResult` (`open`, `clicked`). Their Lua names are in `imlui.ui.enum_names` |
| `imlui.controls.styled_line` | `StyledLine`: a line of text in parts that the element showing it lays out and draws, and a skin measures (`width(style)`) and places (`draw(style, at, room, color)`) where it would draw a plain label: a ListItem's `spans` (`text::SpanLine`) |

### Drawing (`src/imlui/draw/`, namespace `imlui::draw`)

| Module | Purpose |
|---|---|
| `imlui.draw.primitives` | `pi`, `hugeExtent`; text/icon/shadow drawing (`measure`, `drawText`, `drawTextV`, `textTop` (the cap center cached per font and size), `drawIcon`, `drawShadow`), `fitText` / `drawTextFit` (a line cut with the font's ellipsis; `fitText(font, size, ...)` and `ellipsis(font, size)` at a size no style has: Material's floating label between bodyLarge and bodySmall), the shape helpers, all culled to the clip rect (`rectVisible`); `fadeVertices` (fades what was drawn since a vertex, explicit colors included: the snackbars' fade) |
| `imlui.draw.gradient` | `Gradient` (linear or radial, `GradientStop`s mixed premultiplied; a radial one's `warp` makes it elliptical), `fillPolygon` (a concave polygon, a color or a gradient: `AddConcavePolyFilled` clockwise), `fillGradientRect`, `fillRadialGradient` (rings at the stops and where the mix would show), `shadeGradient` (colors the vertices just drawn and splits the triangles whose colors aren't linear enough); culled to the clip rect. The Canvas painter's gradients and fills |
| `imlui.draw.curves` | `appendArc`, `appendQuadratic`, `appendCubic`: curves flattened in pixels within `curveTolerance` or a tolerance given (Wang's formula for the Bézier curves) |
| `imlui.draw.dots` | Lines in a terminal's cells: `DotGrid`, 2 x 4 braille dots a cell over the cells of a clip rect (`begin`), Bresenham lines (`line`, `polyline`, `moveTo`/`lineTo` in dots) clipped to it, without the doubled dot of a smooth joint, one color per cell (the last stroke's), cells kept for text (`keepText`, `keepTextOf`), written out as braille characters (`emit`); its memory kept between pictures. `brailleBit`, `brailleOf`. The Canvas painter's strokes and the charts' terminal look |

### Text (`src/imlui/text/`, namespace `imlui::text`)

| Module | Purpose |
|---|---|
| `imlui.text.text` | `text`, `textSize`, `textIn`, `textBlock`/`textBlockSize` (a tooltip's lines), `icon`, `iconSize` |
| `imlui.text.text_overhang` | `TextOverhangScope`: letters at the edge of a clip rect drawn whole |
| `imlui.text.text_span` | `TextSpan`: a part of a rich text (a `Text`'s `spans`) and its look |
| `imlui.text.shaping` | The hook the textshaping feature sets: `Shaper` (`takes`, `size`, `wrapPosition`, `draw`, `clusterStart`: function pointers), `setShaper`, `shaper()`, `shapes(font, s)`; and what the core's text code calls instead of ImGui: `textExtent` (`ImFont::CalcTextSizeA`), `calcTextSize` (`ImGui::CalcTextSize`), `wordWrapPosition` (`ImFont::CalcWordWrapPosition`), `addText` (`ImDrawList::AddText`: shaped text, too, skips its lines outside the clip rect), `addTextUnclipped` (`ImFont::RenderText` with no clip rect: a Canvas's turned text, whose vertices are moved afterwards), `textUnformatted` (`ImGui::TextUnformatted`: the item made as ImGui makes it), `clusterStart` (where `fitText` may cut: a code point's start without a shaper); an editor's queries about one line, `caretX` (the caret's x at an offset), `offsetAtX` (the offset a point hits) and `selectionSpans` (the `XRange`s a range is drawn in, several in bidi text), and `clusterWidths` (a line's clusters in logical order with their widths, `ClusterWidth`, what `TextLayout` wraps a shaped part by), which are the sums of ImGui's advances without a shaper (or when its `Shaper::caretX`/`offsetAtX`/`selectionSpans`/`clusterWidths` can't shape the font). Each is the ImGui call while no shaper is set or the shaper doesn't take the string; `Shaping::Always` (measuring and drawing a line of a text the shaper took, as `text::text`'s lines are) has the shaper do it whatever the line holds |
| `imlui.text.markdown_format` | The hook a `Text`'s `format = "markdown"` reads: `setMarkdownParser` (the markdown feature sets it), `markdownParser()`, `markdownNotLinked()` (the message without it) |
| `imlui.text.text_layout` | `TextLayout`: the lines of a paragraph in several fonts and sizes (ImGui's wrapping rules, one baseline a line, wrapped lines placed by an `align` in the wrap width), and what is where in it (`xAt`, `offsetAt`, `selectionSpans`). A run the shaper takes (`shaped(run)`) wraps between its clusters, as wide as `text::clusterWidths` says (asked once a line of the run while the layout is built), and each of its fragments is measured, drawn and hit as the shaper draws that fragment alone (`Shaping::Always`); every other run is ImGui's, one glyph per character |
| `imlui.text.edit_buffer` | `EditBuffer`: an editable text without drawing, for imlui's own text editor (replacing ImGui's `InputText`): text made valid UTF-8 as it comes in, the selection (anchor and caret at clusters' starts), typing and pasting (one-line, `maxLength` in characters, a character filter, read-only), erasing and moving by clusters, by ImGui's words and by paragraphs, its own bounded undo history (typing and erasing coalesced), an input method's composition shown but not committed, a revision counter for the layout |
| `imlui.text.edit_layout` | `EditLayout`: an editor's plain text in one font and size, laid out for its widget: a paragraph index rebuilt when the caller's revision changes, each paragraph's visual lines (ImGui's wrapping, cut at cluster boundaries) laid out when asked about and kept for at most 512 paragraphs (with a wrap width every paragraph's line count is taken when the font or width changes; when the text does, only of the paragraphs the edit changed, found by comparing with a kept copy of the text). Answers the caret's place (`Position`: an offset and an `Affinity`, the side of a soft wrap), the position at a point, Up/Down/Page with a desired x, Home/End on the visual line, the selection's rectangles in a band and the lines in view; password mode measures every cluster as a bullet. A paragraph the shaper takes is the shaper's: wrapped by `text::wordWrapPosition` (as `text::textLines` wraps it), each visual line measured, hit and selected as the shaper draws it alone (`LineRange::shaping` is `Shaping::Always`, for the widget's `addText`), logical carets, several selection rectangles on a line in bidi text; a right-to-left line is still laid out from the left edge. `invalidate()` has the next `update()` lay everything out again (an atlas rebuilt behind the same font). No item, no drawing |
| `imlui.text.span_line` | `SpanLine`: TextSpans as a `StyledLine`, through a `RichText` of its own drawn without an item (`RichText::paintAt`): a ListItem's `spans` and `supportingSpans`, where the skin puts its text |
| `imlui.text.rich_text` | `RichText`: a paragraph of spans with its links and its selection, kept by its `Text`. The layout is built when the content, the fonts or the width change; a frame draws the lines in view and hit-tests the links. The selection, the keys, a double click's word and the ellipsis's cut move by clusters within a part (`text::clusterStart`: code points without a shaper). A focused link's ring takes the active skin's `focusStrokeWidth` token (at most 2dp) |
| `imlui.text.row_text` | `fitRowText` (`RowTextFit`, `minRowTextWidth`, `minTrailingWidth`): how a row's text shares the row with its trailing text, the trailing text yielding first (a ListItem's `trailingText`, under both designs); `rowLineWidth` and `drawRowLine`: a line of a row's text, plain or a `StyledLine`, measured and drawn cut with an ellipsis |

### Widgets (`src/imlui/widgets/`, namespace `imlui::widgets`)

The behaviour every skin's controls share, with no look of their own (a skin passes its colors, metrics and nested
controls in). The Material controls are the Material skin's ([Material skin](#material-skin-srcimluiskinmaterial)).

| Module | Purpose |
|---|---|
| `imlui.widgets.common` | Umbrella of the shared helpers below and `imlui.runtime.animation`, `imlui.runtime.placement`, `imlui.draw.primitives`, `imlui.text.row_text` (the skins import it) |
| `imlui.widgets.theme_access` | `scheme()`, `shape()` (the current theme's), `col` (a `Color` as `ImU32`, without ImGui's style alpha), `itemDisabled`, `disabledContent`, `disabledContainer`, inert scopes (`beginInert`/`endInert`: no input, through the disabled item flag, without the disabled look; `inertOnly`, `inertDepth`/`restoreInertDepth`) |
| `imlui.widgets.labels` | `labelEnd`, `visibleLabel` (`"Text##id"` -> `"Text"`; a `labelId` `"text###id"` -> its whole `text`, a `##` in it too), `imguiText`/`imguiLabel` (text ImGui draws itself, verbatim: a `\r`, which ImGui skips, after each `#`), `scopedWindowName` (and `scopedWindowId`, its allocation-free form without a title) |
| `imlui.widgets.focus` | Keyboard navigation: `navButton`, `focusVisible` (each skin draws its own ring: `Skin::focusRing`), `trailingButton` (a list item's trailing icon as a button) |
| `imlui.widgets.keys` | `dismissKeyPressed` (Delete or Backspace on a focused dismissible chip, every skin's) |
| `imlui.widgets.popup_over` | `popupOver`, `notePopupOver`: a popup open over the current window, kept across a frame (one Escape closes one popup) |
| `imlui.widgets.sheet_focus` | The keyboard focus of a modal sheet (bottom sheet, modal drawer), whose window isn't a popup: `sheetOpen` (takes it, keeps where it was), `focusSheetContent` (the scrolling child has it, not the window, where Tab and the arrows would reach no control), `sheetClosed` (gives it back) |
| `imlui.widgets.surface` | Surface stack (`pushSurface`, `popSurface`, `surfaceColor`) for cutouts on cards and dialogs |
| `imlui.widgets.value_format` | `isValidFloatFormat` (a script's printf format for one number: the Slider's `format`), `defaultValueFormat` (the fallback) |
| `imlui.widgets.slider` | The value logic every skin's slider shares: `checkedSliderFormat` (an invalid format reported once, as a script error), `sliderLabel` (the value label's text, by a `ValueFormat`: printf or a function), `formatSliderValue` (printf's), `snapToStep`, `withoutBinaryNoise` (decimal steps as a decimal sum gives them, the spin box's too), `sliderRange` (+ `SliderRange`), `sliderDragTo`, `sliderFraction`, `sliderPointerX`, `sliderStops`, `sliderStopAt`, and `sliderKeys` (the keyboard of a focused slider) |
| `imlui.widgets.field` | `widgets::field`: a field's frame (`FieldFrame`), `scopeDisabled`, `containerHovered`, `inputMargin` |
| `imlui.widgets.text_editor` | imlui's own text editor, every skin's text field and `TextArea`, a spin box's number and the time picker's boxes, in place of ImGui's `InputText`: `textEditor(id, value, width, TextEditorOptions)` (a single line: an ImGui item editing a `std::string`, + `TextEditorResult`: changed, accepted, canceled, the arrow reported), `textAreaEditor(id, value, size, TextEditorOptions)` (several lines: `wrap`, `lineAdvance`), `forgetTextEditor` and `textAreaParagraphsMeasured` (for tests), `secondsToCaretBlink` (the time to the caret's next blink, for the frame it asks for there; the engine's for ImGui's `InputText` too). It behaves as `InputText` (activation, keys and key ownership, ImGui's character filters, mouse and touch selection, the clipboard, undo, password, read-only, hint, scrolling, the caret's blink, the IME data), shows an input method's composition (`text_edit::composition()`) inline, underlined, until it is committed as typed text (one undo step), the IME owning the keys meanwhile, draws each line as `EditLayout` measured it (`LineRange::shaping`), keeps one `EditBuffer` + `EditLayout` for the field being edited (kept 120 frames after it ends, registered as `widgets.textEditor`; the buffer is the field's own when its caller passes a `TextEditSession` in `TextEditorOptions::session`, as the `TextField` element does: then its selection and history last as long as the field, the element's `textField.sessions`) and tells `imlui.input.text_edit_state` about it. Several lines scroll in a child window of the item's ID (as `InputTextMultiline`'s: the scrollbar, the wheel, `touch_scroll`), wrap at the view's width less a shown scrollbar (a narrower width never makes fewer lines: no flip-flop), lay out and draw only the lines in view, and an inactive area's layout is kept in an LRU of 16 (`widgets.textAreaLayouts`, dropped after 120 frames unused; its text told apart by a hash and its size). See its header for the details |
| `imlui.widgets.text_field` | The input logic every skin's text field shares: `textFieldState` (+ `TextFieldState`: last frame's focus, the reveal toggle), `textFieldInput` (the input, single or multiline, password, click-to-focus; `TextFieldOptions::reload` puts a value set from elsewhere into the editor of a field being edited, all selected or the caret kept; `maxLength`, `filter` and `session` passed on to the editor; a single line is `widgets::textEditor`, several lines `widgets::textAreaEditor`, its child window noted for the element's `windows::Owner`; `TextFieldState::lineAdvance` the skin's line height), `textFieldContainerClick`, `textFieldTrailingButton`, `textFieldClaimHover`, `textFieldTrailingIcon` |
| `imlui.widgets.anchored_popup` | `placeAnchoredPopup` (below the anchor, kept in the main viewport, the shadow at last frame's size; a shadow radius for other skins, `noPopupShadow` for one that draws its own) and `trackAnchoredPopup` (+ `AnchoredPopup`): the menus', dropdowns' and pickers' placement, the Fluent flyouts' too |
| `imlui.widgets.menu` | The menu box (`pushMenuBox`/`popMenuBox`) and its checkmark column (`menuHasChecks`, `noteMenuCheck`: kept while a row of the menu is checkable, in the menu window's state storage); `beginSubmenu`, ImGui's BeginMenu for a submenu's row with its item ending at the row's end (ImGui's own ends at the window's current edge, which would keep the menu at any width it once had) and its submenu beside the menu, `gap` pixels away (the skin's `submenuGap` token; ImGui's own covers `ItemInnerSpacing.x` of it and its scrollbar), a submenu's own submenu at the side that one opened at while it has room there (through ImGui's internal `AutoPosLastDirection`: BeginMenu sets the position itself, so `SetNextWindowPos` can't), `beginSubmenuOver`, the same under a row the skin draws, with the submenu's top where the skin says, `splitLabel`, the label part of a `split` row before it (the arrow keys go through the two parts as in v9's MenuSplitGroup, not to the nearest item as ImGui alone), `beginBarMenu` for a menu bar's title (these menus stay closed under `BeginDisabled`, where ImGui's own opens on hover), and `submenuRowWidth` for a row ImGui draws |
| `imlui.widgets.spin_box` | A spin box's value rules `spinStepSize` and `spinBoxApply`, and its input `spinBoxInput` (+ `SpinBoxInput`) with `spinBoxFocused`: imlui's text editor (`textEditor`, in place of `ImGui::InputScalar`, with its behaviour: the text selected as the editing begins, read when it ends, Escape putting the value's text back), `spinBoxText` (`"%.<decimals>f"`), `spinBoxParse` (the number at the text's start, as `sscanf`'s `%lf`, a `,` a decimal point) and `spinBoxTypable` (the editor's character filter: digits, `.`, `,`, signs, `e`) |
| `imlui.widgets.color_field` | `colorPickerBody` (a color field's popup: the picker and the hex box, + `HexField`, the skin's box), the picker alone (`colorPicker`, imlui's: a saturation/value square, a hue bar and an alpha bar drawn with vertex colors as ImGui's `ColorPicker4` drew them, mouse and touch, the hue of a gray kept as it was picked; `colorPickerLayout`, where its parts lie), the hex box alone (`colorHexBox`) and `applyHexInput` |
| `imlui.widgets.calendar_view` | What a calendar does under every design: the month shown (`syncCalendar`, `moveMonths`, `showMonth`, `showView`, `moveYears`, `canMove`), the limits (`dayAllowed`, `monthAllowed`, `yearAllowed`), the days (`calendarDay`, `dayButton`) and their one tab stop with its keys (`dayGrid`), the months' and years' items (`viewButton`); `notePart` (UI tests' parts), `popupRoom`, `popupRoomBeside`, `popupAnchor` (a popup inside the work area) |
| `imlui.widgets.bottom_sheet` | A modal bottom sheet's window, every skin's: scrim and a sheet sliding up in a window above the app, as tall as its content (measured the frame before) up to 72dp below the safe area's top, `maxWidth` wide at most and centered, its content (a scrolling region offered to touch as a pullable view) above the work rect's bottom (the navigation bar, the keyboard); dragged down by a finger (`touch::pull`) or the mouse on its handle strip, closing past half its height or flung: `beginBottomSheetWindow` (+ `BottomSheetFrame`; `BottomSheetOptions` is in `imlui.controls`), `beginBottomSheetContent`, `endBottomSheet` |
| `imlui.widgets.navigation_drawer` | A modal drawer's window, every skin's: scrim and sliding sheet in a window above the app: `beginModalDrawerWindow` (+ `ModalDrawerFrame`, `DrawerMotion`), `beginModalDrawerSheet`, `endModalDrawer` |
| `imlui.widgets.card` | `beginCard(id, CardStyle, width, padding, height)` (the card's window in a skin's fill, corner radius and border, its `padding` an `Insets` in dp, a side each, through `window_padding`; asks for the frame an auto-height card fits its content on), `endCard`, `cardSize`, `lastCardHeight`, `cardDepth`/`restoreCardDepth` |
| `imlui.widgets.window_padding` | A child window's padding on each side, where ImGui's `WindowPadding` has one length per axis: `windowPadding(Insets)` (each axis's smaller side, the window's `WindowPadding`), `beginWindowPadding`/`endWindowPadding` (the rest of each side inside the window: the content indented and started lower, its region narrowed on the right and shortened at the bottom, its extent reaching past it there; ImGui fits and scrolls by it). A `Card`'s (through `widgets::beginCard`) and a `ScrollView`'s |
| `imlui.widgets.dialog` | What every skin's dialog shares: `beginModal` (open, center, size limits; the modal never scrolls itself: no scrollbar, no wheel, its scroll held at 0), `modalMaxHeight` (90% of the work area), `closeModalOnRequest` (`*open` turned false, or Escape when no popup over it takes the key; its two halves `modalCloseRequested` and `closeModal`, for a dialog that exits first), `beginDialogContent` (+ `DialogHeader`: the surface, the layout box, the hero icon and the title in the skin's styles), `endDialog` |
| `imlui.widgets.snackbar` | `snackbarWidth`, `snackbarLines` |
| `imlui.widgets` | Umbrella: `export import` of the core's widget modules above (and `imlui.text.text`, `text_span`, `markdown`, `rich_text`) |

### Material skin (`src/imlui/skin/material/`)

An add-on ([Add-on skins](#add-on-skins)): the Material controls in namespace `imlui::md`, the design's data in
`imlui::material`, `MaterialSkin` in `imlui`.

| Module | Purpose |
|---|---|
| `imlui.skin.material` | Umbrella: `export import` of every module below |
| `imlui.skin.material.common` | What the Material controls share: `imlui.widgets.common` and `tokens`, `animation`, `state_layer`, `focus_ring` |
| `imlui.skin.material.tokens` | The tokens the `md::` widgets draw with: `tokens()` and `look()` (the innermost `pushTokens()`'s, else `material::tokens()` and Material's `MaterialLook`), `pushTokens`/`popTokens`, `disabledContent()`/`disabledContainer()` (`onSurface` at the look's opacities), and the metrics in pixels: `controlHeight(extra)`, `compactHeight(extra)`, `controlPadding(materialDp)`, `controlGap`, `controlIconSize` (dp), `strokeWidth`, `controlRounding(height)`, `overlayRadius`, `focusRingWidth`, `focusRingOffset`, `submenuGap`, `focusedIndicatorWidth` |
| `imlui.skin.material.animation` | `stateLayer` (the Material hover/press state-layer opacity, animated: a uniform layer, for parts without a ripple) |
| `imlui.skin.material.state_layer` | Material 3's state layers: `drawStateLayer` (over a `LayerShape`, for an `Interaction`, at `md::look()`'s opacities (8% hovered, 10% focused) and the press as a ripple at its `pressedOpacity` (10%): spread from the press point in `rippleDuration` (225ms), faded out in 150ms, or with `ripple` false the pressed layer at once; a touch press a scroll view may still take shows it only once it is the item's, a tap or 100ms held), `lastItemInteraction`. The values live in the animation store |
| `imlui.skin.material.focus_ring` | `focusRing` (M3's focus indicator, from the focus tokens; `MaterialSkin::focusRing`) |
| `imlui.skin.material.button` | `button`, `buttonSize`, `iconButton`, `iconButtonSize` |
| `imlui.skin.material.selection` | `checkbox`, `radio`, `switchToggle`, `chip`, `segmented` |
| `imlui.skin.material.slider` | `slider`, `sliderSize` |
| `imlui.skin.material.progress` | `progress` (linear), `circularProgress`, `spinnerArc` (its indeterminate arc), `refreshIndicator`/`refreshIndicatorSize` (Material 3's pull-to-refresh indicator) |
| `imlui.skin.material.field` | `md::field`: a filled field's layout (`filledLayout`, `FilledLayout`), `drawFieldDecor` (the label cut to its room at the size it has while it floats: `fitLabel`), `drawFieldBackground`, `drawSupporting`, `requiredLabel` |
| `imlui.skin.material.text_field` | `textField`, `textFieldSize` |
| `imlui.skin.material.menu` | Menu styling (`pushMenuStyle`/`popMenuStyle`), `menuItem`, `menuDivider`, `beginMenu`/`endMenu` (menu-bar menus; a submenu's row drawn over ImGui's invisible BeginMenu item; both draw their shadow from inside their window, its draw commands moved to the front of the window's), `beginSplitMenu` (the same with a divider and a part of its own for the arrow), `beginAnchoredMenu`/`endAnchoredMenu` |
| `imlui.skin.material.nested_controls` | `NestedControls`: the controls an `md::` composite draws inside (`iconButton`/`iconButtonSize`, `textField`, `menuItem`, `beginAnchoredMenu`/`endAnchoredMenu`; the bodies are the `md::` widgets), `current()` (the innermost `push()`'s, else Material's), `push`/`pop`: `MaterialSkin` pushes itself around its forwards to the composites ([Skins](#skins)) |
| `imlui.skin.material.dropdown` | `dropdown`, `dropdownSize` |
| `imlui.skin.material.spin_box` | `spinBox`, `spinBoxSize` |
| `imlui.skin.material.color_field` | The colorpicker feature's Material look draws with it: `colorField`, `colorFieldSize` (swatch and picker popup) |
| `imlui.skin.material.calendar` | The calendar feature's Material look draws with it: `calendar`, `calendarSize`, `datePopup`: Material's docked date picker; `beginPickerPopup`/`endPickerPopup` and `pickerActions` (Clear, Cancel, OK), shared with `time_popup` |
| `imlui.skin.material.time_popup` | `timePopup`: Material's time input (the calendar feature's Material look) |
| `imlui.skin.material.tabs` | `tabs`, `tabsSize` |
| `imlui.skin.material.navigation` | Navigation destinations: `navigationItem` (drawer), `navigationBarItem`, `navigationRailItem`; `navigationBarSize` (the bar's 80dp) |
| `imlui.skin.material.bottom_sheet` | `beginBottomSheet` (the sheet's look over `widgets::beginBottomSheetWindow`) |
| `imlui.skin.material.navigation_drawer` | `beginModalDrawer` |
| `imlui.skin.material.list` | `listItem`, `expander` |
| `imlui.skin.material.card` | `beginCard(id, CardVariant, ...)`: the variant's fill, border and elevation shadow over `widgets::beginCard` |
| `imlui.skin.material.dialog` | `beginDialog` |
| `imlui.skin.material.snackbar` | `snackbar` |
| `imlui.skin.material.divider` | `tooltip`, `divider`, `dividerSize`, `verticalDivider`, `verticalDividerSize` |

### Skin (`src/imlui/skin/`)

| Module | Purpose |
|---|---|
| `imlui.skin.base` | `Skin`, abstract: one pure virtual draw and size function per control, `focusRing`, `iconNames()` (the icon names its controls draw), the element chrome hooks (`WindowChrome`, `TopAppBarChrome`, `TitleBarChrome` with `captionButton`, `TableChrome`), `tokens()` (the only default). See [Skins](#skins) |
| `imlui.skin.registry` | `skin()` (the active skin: the one registered under `theme().design`, resolved again after a theme change, and from the next frame after a registration), `registerSkin(name, factory)` (`SkinFactory`), `registerSkin(name, design, factory)`, `unregisterSkin` (not while an alias draws with it), `hasSkin`, `skinNames`, `registerSkinAlias`/`removeSkinAlias` (a Lua design's name, drawn by its base's skin; the instance is kept between a skin and its aliases), `skinOf` (a skin or alias name -> its skin), `designNames` (`DesignName`: every name a theme accepts, with label, base and skin); the linked add-on skins (`linkedSkins()`), all registered through `registerSkin(name, design, factory)` at static initialization; a factory that makes none gets the default design's skin, else a `NullSkin` that draws nothing |
| `imlui.features.linked` | `FeatureFunction`, `LinkedFeature` (a linked feature's name, `functions`, and its hooks: `newState`, `shutdown`, `appIcon`, `permissionBlocked`, `packages`, `mount`), `linkedFeatures()` (defined by the unit the build generates for each program, see [Optional features](#optional-features)), `linkedFeature(name)`, `linkedFeaturePackages()`, `mountLinkedFeatures()`, `featuresNewState()`, `featuresShutdown()`, `featuresAppIcon()`, `featuresBlockPermission()`, `featureDefinitionsResource()` (`src/imlui/features/linked.cpp`). In `src/imlui/features/`, but in `imlui_core` |
| `imlui.skin.linked` | `LinkedSkin` (a chosen skin's name, `add`, `packages`, `mount`), `linkedSkins()` and `linkedBaseSkins()` (defined by the unit the build generates for each program, see [Add-on skins](#add-on-skins)), `linkedSkinPackages()`, `mountLinkedSkins()` (`linked.cpp`) |
| `imlui.skin` | Umbrella: `export import` of `base`, `linked` and `registry` |
| `imlui.skin.material.linked` | Material as an add-on: `addSkin()` (`registerSkin("material", material::design(), MaterialSkin)`), `packages()` and `mount()` (its files, Roboto, `imlui.embedded.imlui_skin_material`; defined in `linked.cpp`, compiled into `imlui_skin_material`), `linkedSkin` (its `LinkedSkin`): what a program whose build chose `material` lists in `linkedSkins()` |
| `imlui.skin.material.material_skin` | `MaterialSkin` (`"material"`, `material::designName`): every control through the `md::` widgets, with its `tokens()` pushed and itself as the nested controls for the call; not final, the base of a skin that keeps most of Material's look |
| `imlui.skin.material.design` | The Material `Design` (`design()`): `designName` (`"material"`), `seed` (`#6750A4`), `tokens()` (Material 3's metrics), `tokensFor(theme)`, `MaterialLook` (its own tokens: state-layer and disabled opacities, the ripple), `tokenSchema()`, `lookFor(theme)`, `themeLook()` (the theme in effect's, per theme), `typeScale()` (Material 3's), `regularFont`/`mediumFont` (Roboto, in the skin's files), `iconPack` `"material"`, `applyImGuiStyle(theme, style)`. Imported by `imlui.skin.material.tokens` too (the `md::` widgets' tokens outside a skin) |
| `imlui.skin.terminal.terminal_skin`, `.linked` | `TerminalSkin` (`"terminal"`, on `MaterialSkin`): every control in whole cells and characters, for the [`tui` backend](terminal.md) (target `imlui_skin_terminal_core`, an add-on) |
| `imlui.skin.terminal.tui` | What the terminal skin's controls and the features' terminal looks share (namespace `tui`): sizes in whole cells (`cols`, `fit`, `snap`), characters (`put`, `border`), rows, field boxes and menus, and how a focused, hovered, pressed and disabled control looks (`State`, `Ink`, `inkIn`) |
| `imlui.skin.fluent` | The Fluent skin's umbrella (target `imlui_skin_fluent_core`, an add-on: [Add-on skins](#add-on-skins)): `export import` of `fluent_skin`, `colors`, `design` and `linked` |
| `imlui.skin.fluent.linked` | Fluent as an add-on: `addSkin()` (registers `FluentSkin` with `design()`), `packages()` and `mount()` (its files, `imlui.embedded.imlui_skin_fluent`; defined in `linked.cpp`, compiled into `imlui_skin_fluent`), `linkedSkin` (its `LinkedSkin`) |
| `imlui.skin.fluent.fluent_skin` | `FluentSkin` (`"fluent"`): `tokens()`, `colors()`, `look()`, and the overrides, one-line forwards in groups (A), (B), (C) (see [Adding a Fluent control](#adding-a-fluent-control)) |
| `imlui.skin.fluent.design` | The Fluent `Design` (`design()`): `designName` (`"fluent"`), `tokens()`, `tokensFor(theme)`, `colorsFor(theme)` (the palette with the theme's Fluent tokens over it), `tokenSchema()` (every alias color, the status colors flattened, the shadow colors, as tokens), `typeScale()` (Fluent 2's ramp), `regularFont`/`mediumFont` (Selawik), `iconPack` `"fluent"`, `applyImGuiStyle(theme, style)` |
| `imlui.skin.fluent.colors` | `Colors` (Fluent 2's alias color tokens, with `StatusColors`, `Shadow` and the two shadow colors), `colorsFor(brand, dark)`, `withShadowColors` (the shadows from `neutralShadowAmbient`/`Key`), `BrandRamp`, `brandRamp(key)`, `webBrandRamp()`, `webBrandKey`, `brandSlot`, `grey(n)`. See [Fluent colors](theming.md#fluent-colors) |
| `imlui.skin.fluent.common` | Umbrella of the Fluent primitives below (namespace `imlui::fluent`), what every family imports |
| `imlui.skin.fluent.look` | `Look` (tokens + colors), `themeTokens`, `themeColors` (cached per theme generation), the metrics in pixels, `bodyStyle`, `captionStyle`, `strongStyle` |
| `imlui.skin.fluent.state` | `State`, `ItemState`, `itemState`, `stateOf`, `focusVisible`, `invisibleButton` |
| `imlui.skin.fluent.control_colors` | `Fill`, `ControlColors`, `controlColors`, `toggleColors`; the toggles' and ranges' colors (`accentToggleFill`, `accentToggleGlyph`, `strongStroke`) |
| `imlui.skin.fluent.draw` | `drawControl`, `drawUnderline`, `drawFocusRect`, content layout (`Content`, `content`, `drawContent`) |
| `imlui.skin.fluent.rows` | The row selection: `plateInsetX/Y`, the indicator sizes, `selectedColors`, `rowColors`, `drawIndicator` |
| `imlui.skin.fluent.flyout` | The flyouts: `drawFlyout`, `flyoutPaddingY`, `pushFlyoutStyle`/`popFlyoutStyle`, `placeFlyout`, `beginFlyoutSurface`/`endFlyoutSurface`, `beginFlyout`/`endFlyout` |
| `imlui.skin.fluent.motion` | Fluent 2's motion: the tokens (`fluent::motion::duration*`, `curve*`, `flyoutSlide`, `dialogOutScale`, `toastFade`), the state fade (`StateFade`, `fadeState`, `blend`, `fadedColors`), a surface's enter and exit motion (`EnterMotion`, `ExitMotion`, `beginSurfaceMotion`/`beginSurfaceExit`/`endSurfaceMotion`, `surfaceProgress`: its window's vertices faded, moved and scaled through `imlui.runtime.draw_transform`; an exiting one is inert), `flyoutSlideOffset` |
| `imlui.skin.fluent.button` | `fluent::button`, `buttonSize`, `variantFill` (v9's Button); `buttonMinWidth`, `buttonIconSpacing`, `buttonContent`, `drawButtonContent`, `subtleIconColor`, `drawButtonFocus`, shared with the icon buttons, tags, segments and inputs |
| `imlui.skin.fluent.icon_button` | `fluent::iconButton`, `iconButtonSize`, `iconButtonFill` (v9's icon-only Button and ToggleButton) |
| `imlui.skin.fluent.toggles` | `fluent::checkbox`, `radio`, `switchToggle` and their sizes (v9's Checkbox, Radio, Switch); `markDp`, `switchTrackDp`, `switchThumbDp`, `radioDotDp`, `markLabelSpacing` |
| `imlui.skin.fluent.chip` | `fluent::chip`, `chipSize` (v9's InteractionTag): `TagAppearance`, `chipAppearance`, `chipShowsSelected`, `tagColors`, `tagPadding` |
| `imlui.skin.fluent.segmented` | `fluent::segmented`, `segmentedSize` (joined v9 ToggleButtons, the selection marked with a TabList indicator); `segmentColors` (+ `SegmentColors`), `segmentIndicatorThickness`, `segmentIndicatorInset` |
| `imlui.skin.fluent.slider` | `fluent::slider`, `sliderSize`, `sliderThumbDp`, `sliderRailDp` (v9's Slider; the core's format check and snapping, `imlui.widgets.slider`) |
| `imlui.skin.fluent.progress` | `fluent::progress`, `circularProgress` and their sizes (v9's ProgressBar, Spinner); `refreshIndicator`/`refreshIndicatorSize` (pull to refresh: v9's tiny Spinner on a disc) |
| `imlui.skin.fluent.caption_buttons` | Fluent's TitleBar (group C): `fluent::titleBarChrome` (a 32dp bar), `captionButton` (Windows 11's caption buttons, the glyphs drawn as lines), `captionButtonWidth`, `captionGlyph`, `captionCloseRed` |
| `imlui.skin.fluent.chrome` | Fluent's element chrome: `applicationBackground`, `windowChrome`, `windowShadow` (`shadow28`), `scrollViewRounding`, `navigationBarColor`, `navigationRailColor`, `topAppBarChrome`, `separatorTextColor`, `linkColor`, `brokenImage` (the Table's chrome is the table feature's Fluent look) |
| `imlui.skin.fluent.inputs` | Fluent's inputs (group B, v9's Field with an Input, Textarea, SpinButton or Dropdown): `fluent::textField`, `spinBox`, `dropdown`, `colorField` and their sizes; `headerHeight`, `descriptionHeight`, `flyoutRowHeight`, `spinButtonWidth`, the focus underline (`underlineProgress`, `underlineSpan`, `underlineGrowSeconds`, `underlineShrinkSeconds`) and the Fluent constants without a token (`innerButtonMargin`, `flyoutGap`, `listboxPadding`, `listboxRowGap`, `swatchInset`, `pickerPadding`, `pickerWidth`). The combo box and the color field open `common`'s flyout; privately, the listbox rows (`listboxRow`: v9's Option) and the spin buttons |
| `imlui.skin.fluent.calendar` | The calendar feature's Fluent look draws with it: `fluent::calendar`, `calendarSize`, `datePopup` (v9's Calendar and DatePicker), `timePopup` (v9's TimePicker), `defaultTimeStep` |
| `imlui.skin.fluent.list` | `fluent::listItem`/`listItemSize` (WinUI's list row), `expander`/`expanderSize` (Fluent 2's AccordionHeader) |
| `imlui.skin.fluent.menu` | `fluent::menuItem`, `beginMenu`/`endMenu` (a submenu's row drawn over ImGui's invisible BeginMenu item), `beginSplitMenu` (v9's MenuSplitGroup), `beginAnchoredMenu`/`endAnchoredMenu` (Fluent 2's Menu), `menuRowHeight`, `menuRowColors` (+ `MenuRowColors`), `menuRowGap`, `menuRowInsetX`, `menuPaddingY`, `menuMinWidth`, `menuCheckSize`, `menuCheckGap`, `menuSplitTriggerWidth`, `menuRowHeightWithSubText` |
| `imlui.skin.fluent.tabs` | `fluent::tabs`, `tabsSize`: Fluent 2's TabList, primary its `transparent` appearance, secondary its `subtle` one; `tabColors` (+ `TabColors`), `tabSelectedStyle`, `tabIndicatorThickness`, `tabIndicatorInset`, `tabPaddingX` |
| `imlui.skin.fluent.navigation` | `fluent::navigationItem`, `navigationRailItem`, `navigationBarItem` and their sizes (Fluent 2's NavItem), `navColors` (+ `NavColors`), the indicator's and the drawer item's metrics |
| `imlui.skin.fluent.bottom_sheet` | `fluent::beginBottomSheet`/`endBottomSheet` (v9's OverlayDrawer at the bottom, with a grabber) |
| `imlui.skin.fluent.navigation_drawer` | `fluent::beginModalDrawer`/`endModalDrawer` (Fluent 2's NavDrawer as an OverlayDrawer) |
| `imlui.skin.fluent.card` | `fluent::beginCard`, `endCard`, `cardSize`, `cardColors` (+ `CardColors`): md's card child window and card stack, Fluent 2's Card colors, stroke and `shadow4` |
| `imlui.skin.fluent.dialog` | `fluent::beginDialog`, `endDialog` (Fluent 2's Dialog, its exit motion and backdrop fade), its metrics |
| `imlui.skin.fluent.snackbar` | `fluent::snackbar`, `snackbarLayout` (+ `SnackbarLayout`), `snackbarActionLabel`, `toastIntentIcon`, `toastIntentColor` (Fluent 2's Toast: v9's ToastTitle / ToastBody and intents) |
| `imlui.skin.fluent.tooltip` | `fluent::tooltip`, `tooltipColors` (+ `TooltipColors`) (Fluent 2's Tooltip, `normal` and `inverted`) |
| `imlui.skin.fluent.divider` | `fluent::divider`, `dividerSize`, `verticalDivider`, `verticalDividerSize` (in a menu, Fluent 2's MenuDivider: `menuDividerHeight`, `menuDividerLine`) |

### Runtime (`src/imlui/runtime/`)

The services under the type system and the elements: the app clock, frame requests, the main-thread queue and
timers, the background pool, layout boxes and the layout cache, `IdMap`, what elements made in ImGui, and the
animation core (`imlui.runtime.animation`), and two services the drawing layer and the elements share: the visual
props on the draw lists (`imlui.runtime.draw_transform`) and touch scrolling (`imlui.runtime.touch_scroll`). They
import only the wrappers, `imlui.lua.errors`, `imlui.diag.cache_registry`, `imlui.theme.dpi` and each other, never
`imlui.types.*`, `imlui.ui.*` or the widgets, so everything above can use them.

| Module | Purpose |
|---|---|
| `imlui.runtime.context_key` | The ImGui context's key: `contextKey()` (a number no other context of the process has, before or after it; 0 without a context), `forgetContext(ctx)` (before destroying a context that may not have run a frame; one that did forgets its key in its ImGui shutdown hook). What every store kept outside the context compares (the layout cache, the animated values, `enter`/`exit` states, transitions, memos, Back, the keyboard's reveal, the safe area's keyboard part, docking): a new context is often allocated where a destroyed one was, so its address doesn't tell them apart |
| `imlui.runtime.clock` | The app clock: `clockTime()` (monotonic seconds, current between frames), `setClockSource` (tests), `DeviceWait` (a timeout for what a device or another thread brings), `advanceRealTime` (tests) |
| `imlui.runtime.focus_keys` | Who a key goes to, the focused control or a `Shortcut` (namespace `imlui::focus_keys`, see *Keyboard navigation*): `take`, `takeChord`, `leaveActivation`, `activateWith` for controls; `activates`, `takenFromShortcuts`, `shortcutOwner`, `shortcutHas` |
| `imlui.runtime.focus_request` | The keyboard focus a script asked for (namespace `imlui::focus`, see *Keyboard navigation*): `request`, `forget`, `pending`; `begin`, `inner`, `end` around a render; `take` for a control that takes it itself; `searching` (no culling meanwhile) |
| `imlui.runtime.tab_focus` | Tab without a focused control (see *Keyboard navigation*): `beginFrame`, `finishFrame`, around the tree |
| `imlui.runtime.frame_request` | On-demand rendering: `requestFrame`, `requestFrameAfter`, `requestFramesFor`, `requestFrames` (the next n frames), `requestInputFrames` (`InputKind::Hover`: `hoverSettleFrames` frames and one at `hoverFeedbackSeconds`; `InputKind::Other`: `inputSettleSeconds` of frames), `secondsUntilFrame`, `frameRequested`, `beginFrameRequests`, `setMinFrameInterval`, `unsyncedFrameRate` (the cap with vsync off: the refresh rate, else `fallbackFrameRate`, 240), wake handler; the pending timed requests are the cache registry's `frame.requests` (a cap of 64) |
| `imlui.runtime.main_timers` | C++ main-thread timers: `addMainTimer(seconds, fn)` / `removeMainTimer(id)` on the app clock, no Lua state needed; the engine's loop runs the due ones (`runDueMainTimers`, outside a frame) and sleeps at most until the next (`secondsUntilMainTimer`); `clearMainTimers` drops them at shutdown. What `delay()` uses |
| `imlui.runtime.main_thread` | The main-thread queue: `post(fn)` (thread-safe, no `Engine&` needed; wakes the loop), `runPosted` (exceptions reported), `clearPosted` (also drops what the dropped functions' destructors post, such as a promise's cancel: a `thread_local` flag makes a `post` from inside the drop destroy its function at once), `postedCount`, `setPostWakeHandler` (the engine's `Window::postEmptyEvent` while it runs). Its state is never destroyed, so a post from a thread outliving `main()` is safe |
| `imlui.runtime.background` | The background pool: `runInBackground(work, lane)` (any thread; `work(std::stop_token)` on up to `backgroundThreadLimit()` workers, started lazily, first queued first run; `BackgroundLane::Decodes`, the image decodes' lane: its own workers, newest first; a throw reported on the main thread), `shutdownBackground(wait)` (both lanes: tokens stopped, queues dropped, workers joined within `wait` or detached; `Engine::run()` calls it; it calls the shutdowns `addBackgroundShutdown` added, for threads a subsystem keeps for itself: the file picker's disk calls), `backgroundTaskCount` |
| `imlui.runtime.id_map` | `IdMap<V>`: an open-addressing hash map from 64-bit ids (table addresses, ImGui IDs) for the renderer's per-container memos, the layout cache, culling's pins and the enter/exit states. It shrinks once `erase`/`eraseIf` leave it an eighth full (to the next power of two at or above twice what is left, at least `minCapacity`, 16), so a dropped page gives its slots back; `capacity()`, `bytes()` (the slots, which those stores report to the cache registry) |
| `imlui.runtime.item_size` | `resolveSize(requested, avail, natural)`: the one size rule (fixed, fill, natural) for every element and Material widget |
| `imlui.runtime.layout_box` | Layout boxes (namespace `imlui::layout`): `Box` (right edge, optional bottom, optional wrap edge, `shrinkToFit`, `placedBySize`), `BoxScope` and `pushBox`/`popBox` (push a box, mirrored to ImGui's item width and text wrap position per `Mirror`), `availableWidth`, `availableHeight`, `boxRight`, `boxWrapRight`, `textWrapPos`, `shrinkToFit`, `placedBySize`, `claimWidth`, `regionBox`, `boxTo`, `insetBox`, `placedBySizeBox`, `shrinkToFitBox` (auto-sized windows): the space a container gives its children (see the layout notes in [Children and inline containers](#children-and-inline-containers)) |
| `imlui.runtime.layout_cache` | The layout cache (namespace `imlui::layout`): `lastSize`, `settledSize`, `assumeWidth`/`assumeHeight`, `recordSize`, `recordElement`/`elementRect` (an element's own entry also keeps its identity and corner: `rectOf`), `recordShown`/`partHash` (an overlay's rect where it shows, or a named part's: `FrameContext::recordRect`), `maxSettleFrames`, `keepFrames`/`keepSeconds`/`maxEntries`/`capTarget`/`capRetryFrames`/`capRetryGrowth`, `cacheEntries`: the last measured sizes by ImGui ID (kept while hidden, bounded by age and an LRU cap), and another frame when a layout placed something by a stale size (convergence) |
| `imlui.runtime.owned_windows` | What dead elements made in ImGui (namespace `imlui::windows`): `Owner` (every element's, `Element::ownedState()`: releases its windows, tables and state storage entries when destroyed), `Scope` (makes one current while its element renders), `note()` / `noteTable()` / `noteStorage(key)` / `noteChildWindowsSince(n)` (into the current Owner), `collect()` (the Engine, after each frame), `pendingCount`, `clear` |
| `imlui.runtime.animation` | Per-id animated values in one store, each requesting frames while it moves and stepping once a frame: `animate` (exponential smoothing to a target; `fractionEpsilon`, `pixelEpsilon`, `animateKeepFrames`), `tween` (a fixed duration along an `Easing`, or a CSS `CubicBezier`, a design system's curve; `ease`, `easingNames`, `easingByName`), `spring` (stiffness and damping ratio, keeping its velocity), `animateColor` (per channel), `jumpTo`, `forget`, `hasValue`, `valueOf`, `channelId` (namespace `imlui::motion`). The animation core: the common props that ease and the widgets and skins all step their motion here |
| `imlui.runtime.touch_scroll` | Touch-driven scrolling (namespace `imlui::touch`): a touch press held until it moves past the slop (`pressHeld`, `heldTap` for widgets that wait), the innermost scroll view that `offer`s itself along the drag's axis taking it with the offered views around it along that axis (the chain: each frame's move, the finger's or the fling's, goes to the innermost view as far as its range goes and the rest outwards, from what each view reported last frame through `scrolled`; `scrollDelta`, `holdActive`: ImGui's active item moves to the view), the fling after a fast release, the overscroll of what no view of the chain takes (`overscroll`: rubber-banded while held, bounded by `overscrollLimit`, a critically damped spring back, a fling's bounce), the press's `zoomView` (the innermost zoomable view under it) and `takePress` (a second finger: the view zooms instead of scrolling), `claimPinch` / `pinchClaimed` (the innermost element under the mouse takes a trackpad's pinch), `wheelZoom` / `claimWheelZoom` / `wheelZoomClaimed` (Ctrl + mouse wheel: the innermost zoomable view under the mouse takes it), `wheelNotches` (what they left, in whole notches, for the app's wheel shortcuts), `claimPress` (a `Canvas` keeping its fingers), `pull` (a view `offer`ed as pullable, a ScrollView with `onRefresh` or a BottomSheet's content: the outermost such view of the chain takes a drag down past the chain's top instead of an overscroll; its distance, held, released and the release's speed) |
| `imlui.runtime.press_yield` | A press an item leaves to the element around it (namespace `imlui::press`): selectable text in a clickable `Card` yields it, `imlui.ui.pointer_props` takes it, and a drag takes it back |
| `imlui.runtime.back_press` | Back (namespace `imlui::back`, see [Back](#back)): `pending` (`ImGuiKey_AppBack` went down this frame, not taken), `take` (once per press), `dismissPressed` (Escape, or Back taken unless a text field is being typed in: what a `Dialog` and a modal drawer close on), `finishFrame` (after the tree: an active text field stops, the top non-modal popup closes; true when the app's `onBack` handlers get it) |
| `imlui.runtime.save_hooks` | `SaveHook` (a function registered for as long as the object lives; movable), `saveNow()` (calls them all, in order: what an owner held back for a later frame is saved now, before a phone's OS may kill the app; see [App lifecycle](#app-lifecycle)), `saveHookCount`; the cache registry's `saveHooks` |
| `imlui.runtime.permissions` | The runtime permissions' rules, pure (namespace `imlui::permissions`): `Status` and `statusName`/`statusNamed`, `knownNames`, `isKnown`, the error messages, `androidMapping(name, sdk)` (`AndroidMapping`: the manifest permissions and `AndroidRule`), `combineAndroid(rule, states)` (`AndroidState`, ImluiActivity's numbers), `windowsConsentStore`, `windowsSettingsUri`; the declared list: `imlui::declarePermissions({...})` (exported by `import imlui`, called before `main` by the source `imlui_add_app` generates for its PERMISSIONS), `declared`, `isDeclared`, `setDeclared` (tests) |
| `imlui.runtime.placement` | Placement (namespace `imlui::layout`): `itemWidth` (a requested width against the layout box), `windowWorkArea`, `bleedIntoSafeArea` + `SafeAreaEdges` (a bar's background through the safe area's insets it lies against), `reserveBottomEdge` / `overlayBottom` (snackbars above bottom navigation; see [Safe area](#safe-area)) |
| `imlui.runtime.safe_area` | The safe area (see [Safe area](#safe-area)): `SafeInsets`, `setPlatformSafeArea` (the Engine, from the window), `injectSafeArea` (dp; `native.injectSafeArea`), `applySafeArea` (after `ImGui::NewFrame()` and `keyboard::beginFrame()`: the main viewport's work rect inset by it, and at the bottom by the on-screen keyboard where it reaches higher), `safeAreaInsets` (this frame's, from the work rect, without the keyboard's part) |
| `imlui.runtime.key_layers` | The layers of keys the `Shortcut` elements fire in (namespace `imlui::key_layers`): `Layer` (an ImGuiID: a popup's or a modal surface's window, else the viewport), `noteModal` (a `BottomSheet`'s or `ModalNavigationDrawer`'s window: modal, though ImGui doesn't know it), `current` (the layer of the current window), `top` (after the tree: the top-most popup begun, else the front-most modal surface in the focused OS window, else its content) |
| `imlui.runtime.keyboard_reveal` | The field being typed in kept in view above the on-screen keyboard (namespace `imlui::keyboard`, see [On-screen keyboard](#on-screen-keyboard)): `fieldBounds` (a `TextField`'s or `SpinBox`'s whole field, this frame), `keepActiveInputInView` (after the tree: the active input's windows scrolled, from the one its field was drawn in, which may be a child of the one it was activated in: a `Dialog`'s content that began to scroll; right after the work rect changed, an input the frame left out held, with its keyboard request, and scrolled back to), `revealMargin` |
| `imlui.runtime.draw_transform` | The visual props on the draw lists (namespace `imlui::draw`): `DrawMark` and `mark` (where an element's drawing begins), `DrawTransform` and `transform` (its vertices' alpha and positions, its clip rects, its child windows' draw lists, the foreground draw list's vertices), `setLayerBound` (a `Box` layer's bound), `fadeColorGlyphs` (a disabled element's emoji) |

### UI (`src/imlui/ui/`)

| Module | Purpose |
|---|---|
| `imlui.ui.window_docking` | What a `Window` asks of the docking feature (namespace `imlui::window_docking`): `WindowInfo`, `WindowDock` (`beforeBegin`: names the window for saved layouts and returns the node to dock into; `leaveArea`; `installChrome`; `pane`), `setFactory` (the feature's, set when it registers its types) and `make` (null without the feature) |
| `imlui.ui.text_span` | `LuaConvert<text::TextSpan>`: a part of a `Text`'s `spans` (a string or a table), compared in place |
| `imlui.ui.choice_option` | `ChoiceOption`, `ChoiceValue` and their `LuaConvert`s: the `options` and `value` of `ComboBox`, `SegmentedButton` and `RadioGroup` (an option a string or a table; a value a string, integer, float or boolean that keeps its Lua type and compares as Lua does), compared in place; `indexOfValue` (the first option with a value, what the skins draw as selected), `ChoiceIcons` (the options' icons through the theme's aliases, made again on a theme change) |
| `imlui.ui.culling` | Culling (namespace `imlui::cull`): `enabled`/`setEnabled` (`ui.setCulling`), `outOfView` (the clip rect, `margin`, widened during nav moves), `outOfReach` (the same without the focus search's exemption: `ListView`'s range), `watch`/`held`/`noteNonVisual`/`forgoNonVisual` and `pin`/`pinned` (children that must render: the active item, nav focus, open popups, non-visual elements but a `Shortcut`), `nextTableRow`/`reserveTableRow` (`Grid` rows). See [Culling](#culling) |
| `imlui.ui.radio_peers` | `inRadioGroup`, `uncheckRadioPeers`: the `RadioButton`s and `MenuItem`s sharing a Lua-side `group` (the member set the DSL puts in `__radioGroup`) |
| `imlui.ui.scroll_indicator` | How a scrolling window shows that it scrolls: `defaultScrollbars` / `setDefaultScrollbars` (the ApplicationWindow's `scrollbars`, set each frame before its content; bars without one: the app picks per platform in Lua), `scrollbarFlags` (`NoScrollbar` for overlay and none), `drawScrollIndicator` (inside the window, after its content: the overlay thumb while the scroll changes, held 0.5 s, faded over 0.25 s, on a `ViewOverlay` clipped to the view in sight; what it remembers is in the window's `StateStorage`). `ScrollView`, `ApplicationWindow`, `NavigationRail` and `NavigationSuite`'s drawer use it |
| `imlui.ui.view_overlay` | `ViewOverlay`: a draw list over a scrolling window's content, the content's child windows included, and under every window over it (a dialog, a menu, a tooltip), for the overlay thumb and the pull-to-refresh indicator: a child window of the view begun after the content, without input or background, whose layout it leaves as it was (the viewport's foreground draw list they used before painted over dialogs and menus) |
| `imlui.ui.scroll_region` | What every scrolling region does with touch (namespace `imlui::scroll_region`), shared by `ScrollView` (and `ListView`) and a `Dialog`'s scrolling content: `pendingScroll` (the scroll a window takes as it begins: a pending `SetScrollX/Y` target, as ImGui computes it), `applyTouch` (before the window begins: `touch::scrollDelta` added to it, `SetNextWindowScroll`), `track` (inside it: `touch::scrolled`, `offer`, `holdActive`, `wheelOver`; returns `touch::overscroll`), `overscrollTransform` (the stretch or shift a pull draws with, `imlui.runtime.draw_transform`) |
| `imlui.ui.scroll_link` | The link from a bar to the content below it (namespace `imlui::scroll_link`): `Level` (the `Renderer` opens one around each element's render; links close with their bar's parent), `openBar` (a `TopAppBar`), `report` (a `ScrollView` or `ListView`: whether it is scrolled from its top; the first after the bar claims its link), `dropBar` (a bar destroyed while its parent still renders), `openLinks`, `openBars` |
| `imlui.ui.navigation_scope` | `NavigationScope`: the scoped navigation context (drawer, bar or rail style and destination width) that navigation containers open and `NavigationItem` reads |
| `imlui.ui.window_controls` | The app window's controls for what draws its own title bar: `WindowState` (`windowState`, `setWindowState`: set by the Engine as each frame begins), `WindowAction` and `requestWindowAction` (handled by the Engine through `setWindowActionHandler`), `windowActionName`, `borrowFullscreen` (a video's full screen: `persist` doesn't remember it) |
| `imlui.ui.context_menu` | The common `contextMenu`'s request of a frame (namespace `imlui::context_menu`): `claim` (an element opened its menu on this frame: by the renderer's wrapper, and by a `selectable` Text for its own), `claimed` (so an ancestor's wrapper, which runs after, doesn't open its own too); `longPressSeconds` |
| `imlui.ui.window_drag` | The drag areas (namespace `imlui::window_drag`): `note` (an element's rect, by the renderer for `windowDrag` and by `TitleBar`), `publish` (the frame's areas and the pointer's probe, for the hit test), `areas`, `clear` |
| `imlui.ui.shortcuts` | The frame's `Shortcut` elements (namespace `imlui::shortcuts`): `add` (one rendered: its layer, the elements around it, and its props as a shared, immutable `Data` the element makes again only when one changes, whose revision tells a change), `beginFrame` (at the start of the frame, from `Renderer::beginFrame`, before `ui.__tick`: the presses matched against the frame before's list and top layer, one winner each: the top layer's, nearer the focus path, first in tree order; an AppBack one takes the press, `back::take`), `finishFrame` (after the tree, from `Renderer::finishFrame`: the frame's list kept for the next one, ImGui asked for the routes of its chords that may fire, `SetShortcutRouting`, but for those ImGui's nav reads itself, `leftToNav`: an app-scope Escape while a menu, list or flyout is on top, and Space and Enter while a control's focus ring shows; a frame asked for when the list changed), `active` and `ofLayerOf` (`ui.shortcuts()`), `activate`, `born`/`died`, `noteRendered` (the layer of an element `ofLayerOf` watches) |
| `imlui.ui.size_class` | Material 3 window size classes: `SizeClass`, `sizeClassForWidth`, `sizeClassName`, `sizeClassFromName` |
| `imlui.ui.renderer` | `Renderer` (a `RenderHost`, `final`; `Renderer::of(host)`; made with the type registry and `imlui::stackLayout()`, `hasStackLayout`): `render` (the per-element wrapper, dispatching to `RenderHost::Types`: `prepareRender`, the render's sync with the table's `VisualKeys`, then `renderElement`), `renderChildren`, `renderUnseen`, `renderShown`, `attachMenu` and the stack layout (`renderStack`, `stackSize`, through the functions passed to its constructor, `Renderer::StackLayout`; without them a stack reports an error and renders its children unplaced): the `RenderHost` overrides; culling (`cullsChildren`, `skipOutOfView`, `Culling`: the children by position from the last frame), `holdsNonVisual`, the convergence of sizes below the view (`takeConvergeRenders`, `requestConvergeFrame`, `noteProvisional`), the pointer props |
| `imlui.ui.stack_layout` | The stack layout, free functions over a `Renderer`: `renderStack(renderer, node, spacing[, flow])` (children top to bottom, the `spacing` gap, placed by `align` in the box, its intrinsic width or the widest child of the last frame; children out of view culled, `StackFlow`: a `height` of the stack's own distributed by `justify`), `stackSize(renderer, node, maxWidth, spacing)` (the size it takes, from the children's intrinsic sizes), `stackAlign(node)`. `Frame::renderStack` and `Frame::stackSize` reach them through the `RenderHost`; `stackLayout()` gives both as a `Renderer::StackLayout`, which whoever makes a `Renderer` passes to its constructor (the `Engine`, `imlui::testing::HeadlessFrame`), since the `Renderer` can't import this module |
| `imlui.ui.pointer_props` | `PointerProps`: the common pointer props the `Renderer` applies after a visual element's group: `trackHover` (`hovered`, `onHoveredChanged`), `notePress` (which element a press of the primary button goes to: the innermost), `trackPress` (the press item: `pressed`, `onPressedChanged`, a common `onClicked`; the focus ring), `releaseUnseenPress` (an element left pressed that stopped rendering), the function bindings' last states (`renderer.tracked` in the cache registry) |
| `imlui.ui.delegates` | The calls to the Lua side's built delegates (namespace `imlui::delegates`), shared by `ListView` and `Table`: `count` (`__count`), `pushRange` (`__range`) |
| `imlui.ui.key_pane` | An internal prop of the visual elements, `__onKey(self, key)`: with an `onClicked`, the element is one Tab stop that is given the keys itself (arrows, Page Up, Home, Enter, Space, Backspace, typed characters...) instead of the keyboard navigation; what is inside can't be focused, and a `selected` ListItem inside looks focused while it is. The file picker's list |
| `imlui.ui.drag_drop` | `DragDrop`: the common drag and drop props (`dragValue`, `onDropped`, ...), see [How the common props work](#how-the-common-props-work): `beginFrame`, `track`, `finishFrame`, its distances and times (`startDp`, `touchHoldSeconds`, `scrollEdgeDp`, `scrollSpeedDp`) |
| `imlui.ui.tracked_states` | `TrackedStates`: writes an opt-in two-way bool the renderer keeps (`hovered`, `pressed`, `focused`, `dropHovered`, `dragging`) when it changes, also for function bindings; `writeLater` / `deliver` write it and call its handler at the end of the frame (`hovered`, `focused`); `write` writes it at once (`pressed`, `dropHovered`, `dragging`; `writeNow` for an end decided outside the tree). An element in two places (seen twice a frame) is true while any copy is: a later copy's false doesn't undo it, and one seen in two places on its last frame falls at the end of the frame, so it doesn't flip on every frame |
| `imlui.ui.elements.<name>` | One built-in element class per module, named after it in snake case: `application_window` (`ApplicationWindow`), `window`, `dialog`, `snackbar`, `imgui_demo`, `column`, `row`, `grid`, `scroll_view`, `list_view` (extends `ScrollView`), `card`, `tab_bar`, `tab`, `section`, `inline_container` (`Repeater`, `If`, `Loader`, `Responsive`), `top_app_bar`, `title_bar` (`TitleBar`: a Row of its children through a `Row` it holds, its rect a drag area, the skin's caption buttons), `navigation_item`, `navigation_bar`, `navigation_rail`, `navigation_suite` (`NavigationSuite`: the bar, rail or a permanent drawer by its width, through `NavigationBar::renderBar` and `NavigationRail::renderRail`, beside its `content`), `modal_navigation_drawer`, `bottom_sheet`, `menu_bar`, `menu`, `menu_item`, `text`, `icon`, `image`, `link`, `divider`, `spacer`, `rectangle`, `button`, `icon_button`, `checkbox`, `switch_toggle` (`Switch`), `radio_button`, `radio_group`, `chip`, `segmented_button`, `list_item`, `slider`, `spin_box`, `text_field`, `text_area` (extends `TextField`), `combo_box`, `progress_bar`, `circular_progress`, `busy_indicator`, `canvas`, `timer`, `shortcut`; and `stack_props` (`stackProps`, `rawCullProp`, `StackAlign`: the stacking containers' raw `spacing` and `cull` for the definitions, and their `align` property; `Justify` and `distribute`, the `justify` of `Row` and `Column`; `Padding` and `paddingProps`, the five padding props of the layout containers, `beginInlinePadding`/`endInlinePadding` and `paddedBottom`, how `Column` and `Grid` pad their content inline) |
| `imlui.ui.elements.builtin` | `registerBuiltinTypes(TypeRegistry&)`: registers every built-in class under its Lua name and aliases |
| `imlui.ui.elements` | Umbrella: `export import` of all element modules, including `builtin` |

### C++ type system (`src/imlui/types/`)

See [Registering C++ types](extending.md).

| Module | Purpose |
|---|---|
| `imlui.types.lua_convert` | The umbrella of `LuaConvert<T>`'s parts below: import it, not them, so a `LuaConvert<T>` finds every built-in specialization wherever it is instantiated. `LuaConvert<T>`: C++ to Lua value conversion and back (bool, arithmetic, strings, `Color`, `optional`, `vector`, string-keyed `map`/`unordered_map`, `pair`/`tuple`, `variant`/`monostate`; enums through `EnumNames<E>`, structs through `LuaFields<T>` + `field()`; user-extensible); tables nested past 200 levels (a cycle) fail `check()`; `takesLuaFunction<T>()`; `luaEquals<T>(s, idx, v)`, the in-place comparison the property sync asks first, so an unchanged table property isn't converted every frame; `luaTypeOf<T>(LuaTypes&)`, the LuaLS type of the values |
| `imlui.types.lua_convert_core` | The trait and its protocol (the module comment), `LuaPushable`/`LuaReadable`, `luaMismatch`/`luaMismatchAt`/`luaMismatchOf`, `luaEquals`, `luaTryGet`, `luaTypeOf`, `takesLuaFunction`, `EnumNames<E>`, `LuaFields<T>` + `field()`, `LuaNesting`; the conversions of bool, numbers, strings, `Color` and `optional` |
| `imlui.types.lua_convert_containers` | `LuaConvert<T>` of `vector`, string-keyed `map`/`unordered_map`, `pair`/`tuple`, `variant`/`monostate` |
| `imlui.types.lua_convert_structs` | `LuaConvert<T>` of enums with `EnumNames<E>` and structs with `LuaFields<T>` |
| `imlui.types.lua_convert_detail` | What the parts share (namespace `imlui::lua_convert_detail`; the umbrella doesn't export it): type names built at compile time, the mismatch texts, `sequenceLength` |
| `imlui.types.lua_function` | `LuaFunction`: a copyable, main-thread handle to a Lua function (a registry reference, or, taken inside an element's `LuaFunction::Owner` scope (its property sync, its methods), an entry kept with the element table in an ephemeron, so a function referring to its element doesn't keep it alive; `releaseOwner` moves them to the registry when the element is finalized; `LuaFunction::weak`: kept by nothing, for an adopted future's link); `call(args...)` / `call<R>(args...)` convert through `LuaConvert` and report errors; expires when its state closes, so a stale handle is a no-op; its `LuaConvert` (`takesFunction`: an element property of the type gets the function, not a binding's value) |
| `imlui.types.progress` | `Progress`: a thread-safe, copyable progress reporter (`report(double)`) that `runAsync(work)` hands to work taking it; `Promise::reporter()` makes one |
| `imlui.types.future` | `Future<T>` / `Promise<T>` / `makePromise<T>(owner)`: a result settled once on the main thread (done, failed, cancelled), with progress before it (`Promise::progress`, coalesced into one apply per loop iteration; `Future::progress`/`onProgress`). Promises are thread-safe (settling is posted; the last copy dropped unsettled cancels; an owner token that stops cancels). Pushed to Lua as a prelude future (`ui.__futureLink`), so settling after the state closed is a no-op; Lua's `cancel()` stops the promise's token. A Lua future passed as a `Future<T>` argument is given back or adopted (`ui.__futureAdopt`): the first adopter is the future's `__core`; every later one's two Lua entries (progress forwarder, settle handler) are owned by `receiver("used")`, which lets the C++ state go (destroyed in a posted function) once nothing but its receiver holds it and it has no C++ handler or other state's link, so `addEntry` drops them as the lists grow; all adopters share one link (`__adopterLink`, which only returns or cancels the future), held by the future, weakly by C++. The userdata involved have hidden metatables and are safe against a script calling their finalizers |
| `imlui.types.future_combinators` | `delay(ms)` (a main timer holding the state like a promise), `withTimeout(f, ms)`, `race(...)`, `all(vector)`: main-thread futures built on `future_detail::Access`; the result settles synchronously inside the deciding input's settlement, and cancels the pending inputs once it settles |
| `imlui.types.task` | `Task`: the handle `runAsync(work, done[, fail])` returns: `cancel()` (stops the work's token; `done`/`fail` never run), `running()`, `cancelled()`; thread-safe |
| `imlui.types.script_object` | `ScriptObject`: base of everything exposed to Lua; `objectId()` (unique, never reused); weak Lua link, `notify(property)`, `emit(signal, args...)`, `handle()` (`ScriptObject::Handle`: a thread-safe weak token whose `post(fn)` runs only while the object lives; `stopToken()` stops when it dies), `cancelHandles()`, `runAsync(work, done[, fail]) -> Task` (work on the background pool, stopped by the object's death, a pool shutdown or the task's cancel; `done`/`fail` on the main thread unless cancelled), `runAsync(work) -> Future<R>` (also stopped by the future's cancel; work taking a `Progress` reports to it), `runAsyncThen(work, then) -> Future<R>` (`then(result)` on the main thread in between, so big results stay in C++); signals call the slot, then the listeners (`noteConnection()`); `scriptReloading()` (virtual: a singleton's reload hook, called by `TypeRegistry::install`) |
| `imlui.types.list_model` | `ListModel`: rows in C++ read lazily by Lua (`count`, `pushItem`, optional `key`), row-level notifications that keep per-row ids and bump `revision()`, its Lua value (a userdata per model and state, with a weak item cache by row id; `pushShared` for an owned model) and the `LuaConvert`s of models (see [List models](#children-and-inline-containers)) |
| `imlui.types.vector_model` | `VectorModel<T>`: a `ListModel` over `std::vector<T>` whose edits notify (`append`, `insert`, `erase`, `set`, `update`, `move`, `sort`, `replace` matched by key or index); optional keys; `setMaxRows(n)`, a cap that erases the oldest rows in the same edit; `appender()`, a thread-safe batch applied once per loop iteration like `Live<T>`, and `appender(onApplied)`, one whose applies call `onApplied(appended, erased)` |
| `imlui.types.live` | `Live<T>`: a property any thread `set()`s; one apply per loop iteration through the owner's handle (latest value, then `notify`); `writer()` for workers that may outlive the owner |
| `imlui.types.props` | Prop helpers: `sizeProp`, `labelId`, `Align` and `alignFactor`, `shown` (`visible`, and an exit that plays), the visual props (`VisualProp`, `VisualProps` with `exiting`, `visualProps`: the one reader of each, and `VisualKeys`/`visualKeys`: which of their fields a table holds, so `visualProps` skips the others); both ease through the element's `transition`, and play its `enter` / `exit` |
| `imlui.types.presence` | The common `enter` and `exit` props (namespace `imlui::presence`): a state per element with one (by its identity; dropped by `Element`'s destructor: `forget`), `motion` and `settle` (what `visualProps` does on a frame: an enter starts from the `enter` values with `motion::jumpTo`, an exit moves to the `exit` ones), `exiting` (`shown` on the `visible = false` path), `leave`/`gone`/`comeBack` (the Lua-side containers' children, through `native.presenceLeave`/`presenceGone`/`presenceReturn`), `noteTreeFrame` (the tree's first frame, for `enterOnStart`), `maxExitSeconds`, `defaultSpec`, `entries` |
| `imlui.types.transition` | The common `transition` prop (namespace `imlui::transition`): `Spec`, `Transitions` (`find`, `names`), `transitionsOf` (parsed, cached per table and frame, one raw lookup and no entry without a `transition`; bad entries reported once; durations cut to `maxDurationMs`), `propId` (element identity + prop name) and `typedPropId` (a declared property's, apart), `animateTo`, `transitioned`, `transitionedSize`/`dropSize` (`width`/`height`), `setElementKeyOf` (the registry's hook) and `elementKey`, `cacheEntries`, `setMinSweepForTesting` |
| `imlui.types.frame` | `Frame`: render-time context: children (`renderChildren`, `renderStack`, `forEachChild` with `Frame::Child` handles: `render`, `render(right)` (inside a layout box), `renderUnseen`, `isVisual`, `fillsWidth`, `node`, `type`, `id`, `pushId`, `intrinsicSize`, `expectedSize`/`expectedWidth`/`expectedHeight`, `lastWidth`/`lastHeight`, `as<T>()`), `stackSize`, element-valued props (`withElementProp`, `renderElementProp`), `attachMenu`, `size` (with the type's fill policy), `available`, `resolvedWidth`/`resolvedHeight`, `widthIn`, `labelId`, `alignFactor`, `dp`, `drawList`, `requestFrame`, theme, `images()`, `setWindowTitle`, `node()`, `renderer()` (the `RenderHost`). It imports nothing above the type layer: it renders through `imlui.types.render_host` |
| `imlui.types.render_host` | `RenderHost`: what a `Frame` reaches of the renderer, so the type layer needn't import `imlui.ui.renderer`. Not virtual, used on every pass of every layout: `forEachChild` (`ChildRef`, `Memo`: the children memo the passes of a frame share; `pushChildren`, the `__children(self)` cache), `elementId`/`identity`/`imguiId`/`elementImGuiId`/`pushElementId` (element identity), `fillsWidth`, `intrinsicSize`, the nesting count (`maxDepth`, `stackReserve`), the window title, the `ImageCache` (`images`/`setImages`); `RenderHost::Types`, the element types it dispatches to (the type registry implements it). Virtual, one call around a whole element's or container's render, implemented by the `Renderer`: `renderShown`, `renderUnseen`, `renderChildren`, `attachMenu`, `renderStack`, `stackSize` |
| `imlui.types.element` | `Element`: `render(Frame&)`, `intrinsicSize(frame, maxWidth)`, `contentFillsWidth(frame)`, `componentComplete()`, `destroyed()`, `tick(now)` / `setTicking(on)`, `dropped()` (a ticking element its container dropped), `saveUiState()` / `restoreUiState(state)` (`keepUiState` over a hot reload); the ticking list by id (`tickingElements()`, `findTicking(id)`) |
| `imlui.types.ui_state` | `UiState`: the values an element keeps over a hot reload with `keepUiState` (a scroll offset, a `ListView`'s first item in view, a `TreeNode`'s open state, a `TabBar`'s tab and its tabs' titles) |
| `imlui.types.carried_ui_states` | `CarriedUiStates`: `take(state)` (the old state's opted-in elements' `saveUiState()`, read from the DSL's `"imlui.uiStateKeys"`), `give()` (pending for the next load), `drop()` (a failed load), `restore(element, type, key)` (`imlui.types.keepUiState`), `tick()` (what no element took goes at the load's third frame), `pendingCount()`; see [Hot reload](#hot-reload) |
| `imlui.types.type_info` | `TypeInfo`: the type-erased member table (properties as data: each keeps its getter and setter as bytes, two per-element-type thunks that call them, and its value type's operations, shared by every element (`push`, `assign`, `reset`, `captureDefault`, `heldColor`); methods, signals, raw properties, factory (`Factory`: size, alignment and a placement constructor, `factoryOf<T>()`), visual flag, fills-width policy), indexed by name (`findProperty`/`findMethod`/`hasSignal`; `declaresOnClicked`, a flag; `Method::syncs`, cleared by `TypeBuilder::unsynced()`), with the members' Lua types for the editor definitions |
| `imlui.types.type_builder` | `TypeBuilder<T>`: `property`, `signal` (or `signal<Args...>(name, argNames)`, typed for the definitions), `method` (optional parameter names), `rawProperty` (a prop the element reads from its table, declared for the definitions only), `nonVisual`, `defaultProperty`, `fillsWidth`/`fillsWidthWhen` (an unset width fills; a `Row` shares space with it), `extends<Base>` (a subclass's declaration extends its base's) |
| `imlui.types.lua_types` | `LuaTypes`: the named types (structs, enums) a set of Lua definitions declares once (`claim`, `define`, sorted `definitions`), and the type-expression helpers (`fromName`, `grouped`, `optional`, `required`, `isIdentifier`, `quoted`); `LuaConvert<T>::luaType` and `luaTypeOf<T>` build on it |
| `imlui.types.calendar_convert` | `DateValue`, `TimeValue` (a property holding a date or a time, `""` for none) and their `LuaConvert`, that of `calendar::LocaleOptions`, `Preferences` and `Weekday` |
| `imlui.types.lua_definitions` | `luaTypeDefinitions(registry)`: the LuaLS `types.lua` of the registered types and singletons (props/element classes, constructors, signal aliases, `connect` overloads); `luaSkinTokenDefinitions(schemas)`: the LuaLS `skin_tokens.lua`, a `ThemeTokens` field per token the linked skins declare; `writeLuaDefinitions(registry, dir, prelude, plugin)` writes both, the hand-written `imlui:/definitions/imlui.lua` (`luaPreludeDefinitions`) and the editor plugin `imlui:/definitions/plugin.lua` (`luaIdPlugin`: app-level element ids as typed globals), leaving unchanged files alone |
| `imlui.types.registry` | `TypeRegistry`: registered types (by name) and singletons (`typeNames`, `singletonTypes`); `install` into each Lua state (first calling the singletons' `scriptReloading()`; `imlui.types.listen`/`setDispatch` for `connect`); `detachState(mainThread)`, which only compares, so the engine calls it with a state it closed already; the property sync; the instance boxes (hidden metatables, anchored to their element table, the instance constructed in place after the `Box`); the `ScriptObject::PropertyPusher` that `notify()` reads a property through; the ticking; implements `RenderHost::Types` (`kind`, `renderElement`, `fillsWidth`, `intrinsicSize`, `elementId`; the layout answers memoized per frame), so the renderer renders every element through it |
| `imlui.types.instance_box` | Internal to the registry (namespace `imlui::registry_detail`, imported by the registry's modules only, not by `import imlui;`): `Box`, the userdata behind `__native` and a singleton global (its tag, the instance after it, the layout memo), `boxAt`/`selfBox`, `InUse` |
| `imlui.types.prop_check` | Internal to the registry: the names an element's constructor table may give, for the dev builds' check of its props (`commonProps`, `knownProps(type)`, `PropNames`), and `closestProp`, the name a misspelled key most likely meant |
| `imlui.types.property_sync` | Internal to the registry: `syncInstance`, the property sync (the fingerprint and the table's stamp, the dynamic fields, the transitions), `Sync`, `resetProperty` |
| `imlui.types.instances` | Internal to the registry: the registry tables of a state, the boxes' metamethods, `methodTrampoline`, the metatable an element type's tables share (`pushTypeMeta`), `attachInstance` |
| `imlui.types.ticking` | Internal to the registry: `imlui.types`'s `tick(now)` (syncs and ticks the ticking elements, compacts the weak side tables once per collector cycle, drains the carried UI states), `ticking(out)` and `dropped(el)` (`Element::dropped()`, for each ticking element `droppedTicking` finds in a dropped tree) |

### Resources (`src/imlui/resources/`)

| Module | Purpose |
|---|---|
| `imlui.resources.name` | `ResourceName`, `parseName`, `normalizeName`, `normalizePath`, `hasPrefix`, `resolveName(base, name)`, `folderOf` |
| `imlui.resources.path_text` | `pathToUtf8(path)` (nullopt without a UTF-8 form: on Windows, an unpaired surrogate), `pathToUtf8Lossy(path)`: OS paths as text, never throwing on a name the file system allows |
| `imlui.resources.data` | `ResourceData`: the bytes `read` returns and the handle that keeps them alive (`bytes`, `data`, `size`, `text`, `owner`) |
| `imlui.resources.mount` | `Mount`: the interface of a file source (`read`, `exists`, `list`, `listFiles`, `modified`, `origin`, `diskFile`, `mayChange`); `ResourceTime` |
| `imlui.resources.directory_mount` | `DirectoryMount`: a folder on disk, with a per-file read cache (the most recently read kept alive up to `retainedBytes`), and an optional `ResourceSelection` |
| `imlui.resources.glob` | `globMatch(pattern, path)` (time proportional to pattern × path), `globRoot`, `globProblem`: manifest patterns. Its own library, `imlui_glob`, shared by the tools and the library |
| `imlui.resources.selection` | `ResourceSelection`: a manifest group's `files`, `include`, `exclude` and `unmatched` paths; `contains(path)`, `mayContainUnder(folder)` |
| `imlui.resources.packed_mount` | `PackedMount` + `PackedMount::Entry`: an immutable table of stored or zstd-compressed files, decompressed on first read and cached; `entries()`, `decompressedCount()` |
| `imlui.resources.embedded_mount` | `EmbeddedMount` + `EmbeddedMount::Record`: files compiled into the executable (the generated `imlui.embedded.<name>` modules build it) |
| `imlui.resources.pak_format` | The `.pak` layout: `writePak(mountPoint, files)`, `parsePak(bytes, error)`, `parsePakMountPoint(head, error)` (the header alone, `pakHeaderFixedSize`), `PakFile`, `PakIndex`, `PakIndexEntry`, `pakMaxFileSize`, `pakMaxTotalSize`, `pakMaxArchiveSize`, `pakMaxFileCount` (2^20; an index declaring more files than the archive has room for, `pakMinIndexEntrySize` each, is rejected before it is read) |
| `imlui.resources.package` | `ResourcePackage`: an embedded group's mount point, files, dev source folder and its `ResourceSelection`; `imlui::embedded::<name>::packages()` returns one per manifest group |
| `imlui.resources.pak_mount` | `PakMount`: a `.pak` archive in memory; `open(file, error)`, `fromBytes(bytes, name, error)`, `fromMemory(bytes, owner, name, error)` (no copy: `owner` keeps the bytes), `openAppAsset(name, error)` (an Android app's asset, in place: `imlui.platform.app_assets`), `mountPoint()`, `readMountPoint(file, error)` (the header alone, `parsePakMountPoint`) |
| `imlui.resources` | `Resources`: mount points with stacked mounts; `read`, `readText`, `exists`, `list`, `listRecursive` (a folder name with or without its trailing `/`, like `list`), `modified`, `origin`, `mayChange` (whether any mount's files can change), `prefixes`, `describe` |

### Storage (`src/imlui/storage/`)

| Module | Purpose |
|---|---|
| `imlui.storage` | `Storage`: the app's own files between runs (`ui.storage`), in the per-user folder of the app `setApp(org, app)` names (`imlui.platform.pref_path`), or in the folder given to the constructor (`EngineConfig::storageDir`, `IMLUI_STORAGE_DIR`); `read`, `write` (atomic: `imlui.platform.atomic_file`, through `<name>.<random>.imlui-tmp`), `remove`, `exists`, `list`, `folder`; `nameProblem` (a plain file name, portable: no separators, `..`, drive letters, Windows' reserved characters and device names, invalid UTF-8), `appProblem`, `problem`. A refused name or a missing app throws `std::invalid_argument`; what the disk does is a result. The Engine makes one per Lua state (`reloadNow`), so each load names its app anew. Naming it deletes the temporary files older than an hour (`abandonedAfter`) a crash left in the folder |

### Images (`src/imlui/image/`)

| Module | Purpose |
|---|---|
| `imlui.image.decode` | `startsAsImage(bytes)`; `decodeImage(bytes, size)`: PNG/JPEG to RGBA8, a JPEG upright by its EXIF orientation, smaller by `imageReduction()` for the `DecodeSize`, at most `maxImageBytes` (256 MiB) of pixels (`maxHeavyImageBytes`, 128 MiB, for a progressive JPEG, a 16-bit or an interlaced PNG) (`DecodedImage`, move-only: `width`, `height`, `rgba` (a view of the decoder's buffer, `pixels`, not a copy), `error`) |
| `imlui.image.encode` | `encodePng(width, height, rgba)`: RGBA8 rows to an opaque PNG (alpha dropped), through stb_image_write (module `stb_image_write`, in the core since `screenshot()`); empty on a size mismatch. The testing kit's snapshots use it too. `encodeJpeg(width, height, rgba, quality)` the same |
| `imlui.image.fill_mode` | `FillMode` (`Stretch`, `Fit`, `Crop`, `Tile`; its Lua names are in `imlui.ui.enum_names`), `imageSize(natural, scale, w, h)` (natural size x dp, aspect from one side), `placeImage` (the `ImageQuad`s: screen rects and texture coordinates per fill mode) |
| `imlui.image.image_cache` | `ImageCache`: one decode per normalized resource name or user's file (that at about its `ShownSize`: `shownSize`, `Image::reduction`; `reload`), kept as an ImGui user texture over the decoder's buffer, or in a shared atlas page when smaller than 128 x 128 and 16 small images are loaded (`atlas`/`setAtlas`, `atlasPageCount`, `atlasImageCount`, `Image::uvMin`/`uvMax`/`inAtlas`) (`get`, `contains`, `names`, `refresh` for changed files, also with times read beforehand, `clear`, `collect`, which frees the CPU pixels once uploaded), within a byte budget (`budget`/`setBudget`, `bytes`, `defaultBudget`: the least recently drawn images are evicted after a frame) and at most `maxFailures` failures; optionally decoded on the background pool (`setAsync`, `Image::loading`, `pendingCount`, `waitForPending`) |
| `imlui.image.stream_texture` | `StreamTexture`: a texture that takes a new frame at any time, for videos and camera previews (`setFrame`, which returns the buffer it replaces, `pixels`, `clear`, `texture`, `width`, `height`, `setMaxTextureSize`, `retiredCount`), see [Images](#images) |
| `imlui.image.shader_picture` | `ShaderPicture` and `ShaderPictures`: a picture in planes that a shader of its owner's turns into colors while ImGui draws it, where the renderer can. Internal, see [Renderers](#renderers) |
| `imlui.image.picture_vertex_code` | `shaders/picture_vertex.slang`, compiled: ImGui's vertices in DXIL, for a picture's shader on Direct3D 12 |

### Diagnostics (`src/imlui/diag/`)

| Module | Purpose |
|---|---|
| `imlui.diag.cache_registry` | The cache registry (namespace `imlui::diag`, see [Memory diagnostics](#memory-diagnostics)): `Bound` (`BoundKind`: `OwnedByElement`, `OwnedByScript`, `Lru`, `Age`, `Cap`, `Budget`, `Swept`, `PerState`, `Drained`; factories `lru(cap, frames, seconds)`, `age(...)`, `cap(n)`, `budget(bytes)`, `swept(min)`, ...), `CacheSize` (entries, optional bytes and run-time limit), `registerCache(name, bound, size)`, `registerLuaTable(name, registryKey, bound)`, `CacheRegistration` (one an object owns), `cacheSnapshot(context)`, `cacheNames()`, `hardLimit`, `boundedSize`, `overBound(info, factor)`, `boundName` |
| `imlui.diag.memory_stats` | `MemoryStats`, `memoryStats(state)`, `memoryCounters(stats)` (the stats as named values: `imgui.windows`, `cache.<store>`, ...), `pushMemoryStats(state, stats)` (`native.memoryStats()`'s table); registers the DSL's tables (`lua.dsl.*`, from `ui.__memory()`, whose failure is reported once) |
| `imlui.diag.memory_watch` | `MemoryWatch` (`check(stats, now)`: the "possible leak" warnings, each once and again when doubled; `warnings()`), `MemoryThresholds` |
| `imlui.diag.memory_overlay` | `MemoryOverlay` (`frame(state, now)` inside a frame after the tree: the hotkey, samples, the window, the warnings; `setOpen`, `isOpen`, `sampleCount`, `parseHotkey("Ctrl+Shift+M")`), `MemoryOverlayOptions` |

### App (`src/imlui/app/`)

| Module | Purpose |
|---|---|
| `imlui.app.config` | `EngineConfig` (resources, entry name, window config, hot reload, `exitAfterFrames`, `luaDefinitions`: `--lua-defs <dir>` / `IMLUI_LUA_DEFS`, `storageDir`: `IMLUI_STORAGE_DIR`, `memoryDiagnostics`, `memoryOverlayHotkey`, `memoryOverlayOpen`: `IMLUI_MEMORY_OVERLAY`, `freshReloadHotkey`: Ctrl+Shift+R in a dev build), `applyMemoryOverlayEnvironment(config)`, `defaultConfig(argc, argv, std::vector<ResourcePackage>)` and `defaultConfig(argc, argv, {a::packages(), b::packages()})`, `mountPaks(resources, folder, skipPrefix)`, `mountAssetPaks(resources, skipPrefix)` (Android: the APK's assets). Declarations only: the definitions are in the implementation units `config.cpp` (in `imlui_core`) and `default_config.cpp` (in the target that holds the library's files), so the module has no private module fragment, which would forbid other units |
| `imlui.app.host_settings` | `HostSettings`: what a script sets on its host through `imlui.native` (`install(hooks)`: title, zoom, window size; the zoom and size are taken between frames with `takePendingZoom`/`takePendingWindowSize`), and `reload(attempt)`: a load as a transaction that starts from the default theme and, when it fails, puts the theme, culling, the date locale, title and pending zoom and size back |
| `imlui.app.file_snapshot` | `FileSnapshot` (watched resource names and their modification times), `resourcesChanged(before, after, loaded, beforeTakenAt, unscanned)`: the rule the hot reload compares two scans by, and `scanResources(resources, watched, unscanned)`: one scan (see [Hot reload](#hot-reload)) |
| `imlui.app.reload_controls` | `ReloadControls`: the error overlay (Dismiss, Reload, Reload fresh) and the fresh-reload hotkey, drawn after the tree; `frame()` returns the `ReloadRequest` (`None`, `Reload`, `Fresh`) of the frame, `buttonRect` (tests) |
| `imlui.app.window_memory` | The window remembered between runs (`ApplicationWindow { persist = true }`): `SavedWindow` (normal size, maximized, fullscreen, zoom), `savedWindowSize` (which saved sizes make sense), `readSavedWindow`/`writeSavedWindow` (the file `imlui-window.lua`, literals), `WindowMemory` (`restore` when the script first loads, before the window shows; `note` each frame not minimized, saved `saveDelaySeconds` (1 s) after the last change by a main timer; `save` at quit; a `SaveHook` for the background) |
| `imlui.app.lifecycle` | A phone's app lifecycle (see [App lifecycle](#app-lifecycle)): `Lifecycle` (`platform::Window::Lifecycle`: `Background`, `Foreground`, `LowMemory`, `Terminating`), `lifecycleName`/`lifecycleNamed` (Lua's names), `runLifecycleHooks(state, event)` (`ui.__lifecycle`), `releaseMemory(state)` (`MemoryRelease`: the trims, the atlas, a full collection; logged), `handleLifecycle(state, event)`: the app's part of an event, shared by the Engine and the test harness; `runQuitHooks(state)`: the script's part of the app's end (`ui.__quit`: the `onQuit` callbacks, then the `savedState`s), shared by `Engine::runQuitCallbacks` and the UI tests' `t:quit()` |
| `imlui.app.permissions` | The runtime permissions behind `permission()`, `requestPermission()` and `openAppSettings()` (namespace `imlui::permissions`): `status(name)` (the name checked, then an injected status, the cache, the backend), `request(name)` (a `Future<std::string>`; one dialog at a time, queued, waiting in the background), `openSettings`, `inject`/`clearInjected` (`native.injectPermission`; cleared by `registerNative`), `injectSettings`/`openedSettings` (`native.injectOpenAppSettings`/`openedAppSettings`: `openSettings` records instead of opening; cleared with them), `invalidate`, `setForeground` (`imlui.app.lifecycle`; settles a request whose dialog the backend's `dialogPending` says is gone without a result, as the next `request` does), `dialogClosed` and `postDialogClosed` (the platform's result handler: counted on its thread, then posted; a result counted before the request in flight started settles nothing), `Backend` (`platformBackend()`, `setBackend` for tests), `reset` (tests). Its stores are registered: `permissions.statuses` (cap), `permissions.openedSettings` (cap), `permissions.requests` (drained) |
| `imlui.app.engine` | `Engine`: window, Lua state, frame loop, hot reload, the error overlay and the fresh-reload hotkey (`ReloadControls`), the memory overlay (`EngineConfig::memoryDiagnostics`); `registerType<T>`, `registerSingleton`, `types()`, `resources()`, `post` (thread-safe), `requestQuit`, `requestReload`, `requestFreshReload`, `window()`, `writeLuaDefinitions(dir)`, `runQuitCallbacks()` (the app's end, once per loaded script: what `run()` does when its loop is over, public for a watched `t:quit()`), `run()` (writes the Lua definitions instead, without a window, when `EngineConfig::luaDefinitions` is set; may be called again after it returned, and starts over) |
| `imlui` | Umbrella for apps: `import imlui;` |

The host is the app's `main.cpp`, outside this repository. It has no `#include`, only `import imlui;` and
`import imlui.embedded.<name>;` (generated from the app's manifest). After registering its C++ types, it calls
`Engine{defaultConfig(argc, argv, imlui::embedded::<name>::packages())}.run()`. The library's own host is
`tests/smoke_host/main.cpp`, used only by the smoke tests.

### Audio feature (`src/imlui/features/audio/`, target `imlui::feature_audio`)

Not in `imlui_core`: linked only by a program that names `audio` in its `FEATURES` ([Optional
features](#optional-features)). It alone reaches miniaudio (`ext::miniaudio`: the output devices and the WAV, FLAC
and MP3 decoders, with stb_vorbis for Ogg Vorbis, see [Third-party code](#third-party-code)), so a program without it
carries no audio code at all: SDL is built without its audio (`SDL_AUDIO` off), because SDL's own `SDL_InitSubSystem`,
`SDL_QuitSubSystem` and `SDL_PumpEvents` would reach its audio core and drivers and put about 116 KB into every
program. `feature_isolation.link_map.audio` checks the core-only program's map for the feature's names, miniaudio's
and SDL's audio. Size (`imlui_smoke_host`, `clang-ship`, Windows): 8,253,440 bytes without the feature, 8,704,512
with it, +440 KB: miniaudio 360 KB (the decoders about 225: FLAC 103, MP3 49, Vorbis about 40, WAV 33; the device,
the converters and WASAPI about 135), the feature's code 63 KB, its files 7 KB. A program decodes only the formats it
names (`AUDIO_FORMATS`, all four by default; `imlui.features.audio.formats`, a feature option:
`imlui_feature_option(audio formats ...)`, see [Extending](extending.md#adding-a-feature)), and links only their
decoders. Each
format's cost, measured by relinking one program (`imlui_audio_wav_only_tests`, `clang-ship`) with each alone against
none: FLAC 110,592 bytes, Vorbis 59,904, MP3 52,736, WAV 39,424, all four 262,144.
`feature_isolation.audio_formats` checks the WAV-only program's map for the other three decoders (not in
`clang-linux-asan`: with GNU ld, ASan keeps every instrumented global, so miniaudio's decoder tables keep their
decoders).

Devices by platform (miniaudio's backends): WASAPI on Windows, Core Audio on macOS and iOS, PulseAudio or ALSA on
Linux, AAudio or OpenSL ES on Android, Web Audio in a browser, and its null backend for the tests.
`onAudioDevicesChanged` sees what miniaudio and the device list tell: the playing device following a new default
output (`rerouted`: WASAPI, Core Audio, AAudio), the playing device going away (`stopped`, then reopened on the
default), and, while a handler is live, devices plugged in or removed, by reading the list every two seconds on the
main thread (miniaudio has no such event; WASAPI's enumeration needs the thread's COM). The outputs are listed with
`ma_context_enumerate_devices`, which ends at Android's one output: `ma_context_get_devices` goes on to the input, and
finds out whether there is one by turning the microphone on. On Android and in a browser
the list holds only the default output, so a handler sees the default changing and nothing else; a page has no
watching at all.

**A device that is gone without a word** would hold every sound, and every video with it, whose clock is its sound's: a
still picture and `"buffering"`, for each file, until the program starts again. Android made one when the output changed
while the app was away (a headset, a Bluetooth speaker): AAudio takes the start of a stream and disconnects it while it
is starting. miniaudio answers that on a thread of its own: it closes the stream, which the main thread is still
starting, and opens another, which it starts only for a device that plays. So `ma_device_start` failed, or never came
back (Android then said the app doesn't respond). After the failure the device stayed stopped, no `stopped` was
reported, and each later file played into it. Four things prevent it:

- **miniaudio leaves a device alone while it starts** (`startDevice`): it is told that the device closes
  (`aaudio.isTearingDown`, what `ma_device_uninit` sets) until the start is over.
- **The device closes in the background** (`enterBackground`), and a new one opens in the foreground
  (`enterForeground`), when there was one or something was played meanwhile; `hasOutput` stays true between.
- **One that opens and doesn't start gets five tries**, a quarter of a second apart (`reopenDevice`): Android may still
  be moving the sound. A computer without an output gets one.
- **One that takes no sound for a second is opened again**, on every platform but the web (`deviceStands`, looked
  at by `takeDevicesChanged` in every frame): every backend asks for sound all the time, silence when nothing plays. If
  the new one takes none either, it is closed: a video goes on by the app's clock, and the next play or `resume` tries
  anew. Only the time between frames close to each other counts, so the PC's sleep or an idle app isn't taken for it.

| Module | Purpose |
|---|---|
| `imlui.features.audio.formats` | The formats a program decodes: `Format`, `FormatDecoder` (a format and its miniaudio decoding backend, from `external/imlui_miniaudio.c`'s `imlui_miniaudio_wav()` and the others), `wavDecoder()`, `vorbisDecoder()`, `mp3Decoder()`, `flacDecoder()`, `formatName`, `formatOption` (the name `AUDIO_FORMATS` takes), and `linkedFormats()`, defined by the unit the build generates for each program that links the feature (`imlui_audio_formats.cpp`, from its `AUDIO_FORMATS`: `imlui_set_audio_formats`, `cmake/ImluiFeatures.cmake`), so the linker keeps only those formats' decoders. No private module fragment, as the program's unit is one of the module's |
| `imlui.features.audio.decoders` | Decoding with miniaudio, as `ma_decoder` does but through one format's backend: `ma_decoder`'s init calls every format's, which would keep all four in every program. `detectFormat(bytes)` (by the first bytes: RIFF/WAVE, Ogg, fLaC, ID3 or an MPEG frame's sync; the format's backend is used, no other is tried), `openDecoder(shared bytes, output)` (an error message for an unknown or damaged file, more than 8 channels, an Ogg that holds Opus, or a format the program doesn't link, which names `AUDIO_FORMATS`), `Decoder` (`channels`, `rate`: what `read` gives, the file's own or the `output` asked for, converted by miniaudio's data converter with `ma_decoder`'s defaults; `fileChannels`, `fileRate`; `frames` when known, `read` interleaved floats, `seek`). Memory only; the decoder keeps the bytes alive |
| `imlui.features.audio.files` | A sound file by its full path, not a resource (`imlui.platform.file_address`): `readSoundFile(path)` (whole, unless its start is no sound's) |
| `imlui.features.audio.converter` | `StreamConverter`: a stream's sound, as a system's decoder gives it (`SampleFormat`: 8, 16, 24 or 32 bits, or floats; up to 8 channels, any rate), into the mixer's format piece by piece, without seams. `makeStreamConverter`, null for what it can't take. miniaudio's data converter |
| `imlui.features.audio.mix_format` | `mixRate` (48 kHz), `mixChannels` (2): the mixer's format, exported by `mixer` too |
| `imlui.features.audio.capture` | What a recorder takes sound from without knowing the feature that has it: `SoundCapture`, `SoundFeed`, `SoundBlock`, `setSoundCapturer` (the [microphone feature](#microphone-feature-srcimluifeaturesmicrophone-target-imluifeature_microphone)'s, as the program starts), `soundCapturer` |
| `imlui.features.audio.capture_clock` | `captureNow()` and `CaptureClock`: when a device's samples or pictures were taken, on the steady clock |
| `imlui.features.audio.time_stretch` | `TimeStretch`: sound at another rate with its pitch kept, pulled from a function that gives the input ([how](#a-rate-with-the-pitch-kept)); `heldRate(rate)` (`minRate` 0.25 to `maxRate` 4). Allocates only when made; no locks. Pure C++ |
| `imlui.features.audio.mixer` | `Mixer`: voices summed into stereo floats at 48 kHz, each with a gain, a pan (balance: the far side drops linearly), a rate (`setRate`: a voice at another than 1 gets a `TimeStretch`, made on the main thread), loop, pause, seek and linear fades (`fade`, `stop` with a fade-out, `fadeIn` at play), a master gain, the sum clamped to [-1, 1]. `render()` runs on the audio thread; the other calls queue a command under a short lock, applied at the next buffer's start. `VoiceState` (atomics: position, playing, paused, gain; the length) is what the main thread reads back. A voice that ends (its source ran out, or a stop's fade finished) is reported once to the ended handler, on the audio thread. `setHeld` keeps it silent without advancing (tests). `Source` (a voice's samples in the mixer's format), `Clip`/`ClipSource` (decoded samples shared by the voices of a sound). Pure C++: the tests render it offline |
| `imlui.features.audio.service` | The main thread's side: `load(bytes, name, stream)` (decoded at load into the mixer's format, or streamed: the file stays encoded and each voice decodes it on the audio thread; by default sounds over 20 s stream), `play` (a loaded sound, or a `Source` of the caller's: a video's sound), `hasOutput`, `isOffline`, the voice calls, `voiceInfo`, `takeEnded` (posted from the audio thread: `post()` wakes the loop), `outputs` (`id`: imlui's, kept by a device while the program runs; `name`; `isDefault`), `output`/`setOutput`, `takeDevicesChanged` (miniaudio's `rerouted` and `stopped` notifications; a lost device reopens on the default), `watchDevices` (the list read every two seconds, on the main thread, while a Lua handler is live; not on the web), the master gain. The device (`ma_device`, float stereo 48 kHz, miniaudio converting to the device's format; its data callback is the mixer's `render`) opens at the first play; `newState` stops every voice and forgets the sounds, `shutdown` closes the device and the `ma_context`. A browser starts the page's audio suspended and miniaudio resumes it at the first click or tap: the callback doesn't run before, so the voices wait (logged once). On Android the device closes while the app is in the background and another opens after (`enterBackground`, `enterForeground`, from SDL's app events); one that takes no sound is opened again (above). For the tests: `setOffline`/`renderOffline` (no device, the test mixes), `followClock` (no device; `takeEnded`, called every frame, mixes what the app's clock moved by: the UI test runner's default) `useNullBackend` (miniaudio's null backend) `setDeadDevices` (devices that take no sound) and `failToOpen` |
| `imlui.features.audio.lua_functions` | `luaFunctions()`: the feature's functions in `imlui.native` (`audioLoad`, `audioIsPath`, `audioLoadFile`, `audioSoundInfo`, `audioRelease`, `audioPlay`, `audioVoice`, `audioVoiceInfo`, `audioTakeEnded`, `audioMasterGain`, `audioOutputs`, `audioOutput`, `audioSetOutput`, `audioDevicesChanged`, `audioWatchDevices`, `audioPlayerLoader`, `audioFollowClock`; for tests `audioOffline`, `audioRenderOffline`, `audioNullBackend`) |
| `imlui.features.audio.player` | The `AudioPlayer` element: a ticking element (like `Timer`) that owns one voice of its `source`, loaded through the Lua part's loader (`audioPlayerLoader`, kept in the Lua registry under `playerLoaderKey`, so a resource's sound is shared with `playSound` and goes with the state; a file's is the player's own, released with its `source`). A source that fails is `status` `"error"`, `onError` (a script error without a handler) and `playing` off, as `Video`'s, so `playing` turned on again is another try. Its tick makes the voice follow the props (start, pause, resume, seek, volume, loop), notices its end (`onEnded`), reads its position every 1/15 s while it plays and asks for a frame then; paused or stopped it asks for none. A seek's old position is ignored until the mixer applies it, so a binding never sees it jump back. `dropped()` stops the voice when its container dropped it, also while a variable holds it (`playing` false, the position kept); `destroyed()` stops it when it's collected or the state closed |
| `imlui.features.audio.transport` | `transport`/`transportSize`/`transportOutset`: the player's `controls = true` row, composed of the skin's `iconButton` (its glyphs drawn over it, as the skin draws only the icons it lists) and `slider` and the theme's text (`seekable = false`, after an error: the slider alone is disabled, the button tries again): play, the times, the position, mute, volume, a video's subtitles and full screen; `TransportResult` says what the user set, the element applies it; given the element's `Frame` it records its controls as parts (`rectOf(video, "mute")`); `timeLabel`. No look: it is the same under every skin. The kit draws it as the feature's control (`CONTROLS`) |
| `imlui.features.audio.linked` | The entry, `imlui::audio::linkedFeature`: its functions, `AudioPlayer` (`registerTypes`), the kit's transport (`controls`, `sampleElements`), its hooks (a new Lua state, the Engine's shutdown) and its files, defined in `linked.cpp` |

Its Lua part (`imlui:/imlui/_features/audio.lua`) resolves a sound's name like `ui.resource` (through `dsl.callerScript`,
which the scripts part exports for the features), reads the file with `imlui.resource`, loads it once per Lua state
and keeps the id, and makes the handles (a metatable reading the voice's state live). A full path (`audioIsPath`) is
loaded by `audioLoadFile` instead and not kept, unless preloaded: `playSound` releases the sound at once (its voice goes
on), a player when it is done. `AudioPlayer`'s and `Video`'s Lua parts put the defaults of the props the element writes
into its table, so a script reads them before the first tick, as the core's `TextField` and `Image` do.
A handle stays in a table while its voice plays, so a sound played and forgotten still gets its `onEnded`; the tick
hook takes the ended voices and the device changes each frame. `ui.AudioPlayer` stores the creating script as `__base` (as `ui.Image` does); in a script
loaded as a resource it is bound to that script through `dsl.scriptBound`, which the scripts part adds to every
script's `ui` (so `return AudioPlayer { ... }` in a component resolves against the component's folder).

#### A rate with the pitch kept

`TimeStretch` is a WSOLA (waveform similarity overlap-add): the output is made of 10 ms steps, each a piece of the
input copied as it is, faded into the next over the step. The place of the next piece in the input moves on by the rate
times the step; what is played is the piece near it (15 ms to either side) most like the natural continuation of the
last one, found by normalized cross-correlation over 20 ms, first on samples averaged by four, then around the best to
the sample. So a tone goes on in phase and keeps its frequency, and the sound is at most those 15 ms (and the fade)
beside the time it stands for: `position()` is that time, which the picture follows. As long as the natural continuation
itself is within reach it is taken, so a rate near 1 is mostly the input's own samples. At 1 nothing is stretched: the
samples pass through, after one step that leads back to the exact place when the rate changed on the way.

Its tests measure instead of listening (`tests/features/audio/time_stretch_test.cpp`): tones from 90 Hz to 3.5 kHz at
0.25 to 4 times keep their frequency (exact from 0.5 on, within 0.15 % at 0.25), their loudness (within 0.2 %) and have
no step steeper than the tone's own; a made-up voice at 0.5 to 2 times keeps its pitch within 1.6 % and its loudness
within 1.5 %. What it can't do well: a beat may be heard twice at a slow rate or lost at a fast one, as with every
method of this kind.

### Notifications feature (`src/imlui/features/notifications/`, target `imlui::feature_notifications`)

Not in `imlui_core`: linked only by a program that names `notifications` in its `FEATURES` ([Optional
features](#optional-features)).

| Module | Purpose |
|---|---|
| `imlui.features.notifications` | The notifications behind `notify()`, `cancelNotification()` and `onNotification()` (namespace `imlui::notifications`): `notify(AppIdentity, Options)` (the `notifications` permission through `imlui.app.permissions`, the platform initialized on the first call and when the identity changes, the payload kept by id; an id, nullopt when nothing shows, or the permission's error), `cancel`, `tapped`/`postTapped` (the platform's TapHandler: posted to the main thread), `takeTaps`/`hasTaps` (`native.notificationTaps`, which `ui.__tick` calls), `shown` (`native.shownNotifications`), `identity`/`appId` (from the storage's `org`/`app` and folder) and `setIconPng` (the Engine, with the window's icon), `Backend` (`platformBackend()`, `memoryBackend()`, `setBackend` for tests, `setInjected`/`clearInjected` for `native.injectNotifications`; cleared by `registerNative`), `shutdown` (the Engine's), `reset` (tests). Its stores are registered: `notifications.shown` (cap 256), `notifications.taps` (cap 64) |
| `imlui.features.notifications.platform` | The OS's notifications (see [Lua API: Notifications](lua-api.md#notifications)), the cross-platform subset: `initialize(AppIdentity, TapHandler)` (the app's id, name, icon PNG and storage folder; the handler may be called on any thread), `shutdown`, `availability()` (`Available`, `Blocked`, `Unavailable`), `show(Notification)` (a tag, a title, a text; the same tag replaces), `cancel(tag)`, `dropConnection()` (tests: Linux's connection drops). One implementation unit per platform in `platform/`, chosen in the feature's `CMakeLists.txt`: `windows.cpp`, `android.cpp`, `linux.cpp` (`org.freedesktop.Notifications` over D-Bus, `libdbus-1.so.3` loaded with `SDL_LoadObject`; one private connection owned by a thread of its own: `show` and `cancel` queue a request and the main thread never waits on the bus, the calls go out without waiting and their replies (5 s each) are matched by serial in the thread's `poll()`; no bus, no server or a dropped connection is `Unavailable`, tried again after 1 s, then twice as long each time up to 60 s; `shutdown` sends what is queued if the connection is ready within 1 s; the server's ids to the tags in `notifications.linuxIds` (cap)), `other.cpp` (unavailable). Namespace `imlui::platform::notifications` |
| `imlui.features.notifications.lua_functions` | `luaFunctions()`: the feature's functions in `imlui.native` (`notify`, `cancelNotification`, `notificationTaps`, `injectNotifications`, `injectNotificationTap`, `shownNotifications`) |
| `imlui.features.notifications.linked` | The entry, `imlui::notifications::linkedFeature` (a `LinkedFeature`): its functions and its hooks (a new Lua state clears the injected platform, the Engine's shutdown and icon, the `notifications` permission blocked on Windows, its files), defined in `linked.cpp` |

### Table feature (`src/imlui/features/table/`, target `imlui::feature_table`)

Not in `imlui_core`: linked only by a program that names `table` in its `FEATURES` ([Optional
features](#optional-features)).

| Module | Purpose |
|---|---|
| `imlui.features.table.sort_key` | `SortKey` (a row's value, made comparable) and `compareKeys`: the order a `Table` sorts by |
| `imlui.features.table.text` | `tableText` (`TableCellText`: the text's place, its ellipsis, the sort arrow), what every skin's table cells draw with |
| `imlui.features.table.look` | `TableHeaderOptions`, `TableChrome` (the rules, the selected row, the padding, the header and row heights), `TableLook` (`chrome`, `headerCell`, `cell`): a skin's table look |
| `imlui.features.table.neutral` | `NeutralTableLook` (drawn through the skin's list rows, its scheme and the shared tokens), `tableLook()` (the active skin's look), `tableLookOf(skin)` |
| `imlui.features.table.table`, `.tree_node` | The `Table` and `TreeNode` elements |
| `imlui.features.table.looks.material`, `.looks.fluent` | `MaterialTableLook`, `FluentTableLook`: Material 3's data table, Fluent 2's Table (targets `imlui_feature_table_look_material`, `_fluent`) |
| `imlui.features.table.looks.terminal`, `imlui.features.calendar.looks.terminal`, `imlui.features.colorpicker.looks.terminal` | `TerminalTableLook`, `TerminalCalendarLook`, `TerminalColorFieldLook`: the [terminal](terminal.md#tables-dates-and-colors)'s, in character cells (targets `imlui_feature_table_look_terminal`, ...) |
| `imlui.features.table.linked` | The entry, `imlui::table::linkedFeature`: the types, the kit's table, the files (its Lua part, `ui.Table`'s cells; its definitions, `TableColumn`) |

### Text shaping feature (`src/imlui/features/textshaping/`, target `imlui::feature_textshaping`)

Not in `imlui_core`: linked only by a program that names `textshaping` in its `FEATURES` ([Optional
features](#optional-features)). It alone links HarfBuzz (`ext::harfbuzz`, `HB_TINY`: the OpenType shaper and its own
Unicode data, no FreeType, ICU or GLib) and SheenBidi (`ext::sheenbidi`, the Unicode bidirectional algorithm).

How it draws what ImGui can't: ImGui's glyph cache (`ImFontBaked`) is indexed by code point, and a shaped glyph (an
Arabic medial form, a family emoji) has none. Each text face gets a hidden **glyph font**, an atlas font with the
face's sources (the same bytes, scales, offsets, exclusions and loaders: the color glyphs' and the deferred emoji
fonts'), whose code points from 0x100 on are handed out one per (source, glyph) pair met and remapped to that glyph
(`ImFont::AddRemapCodepointToGlyphIndex`); U+2026, U+FFFD and the font's fallback and ellipsis characters are skipped.
So a shaped glyph is rasterized, packed, drawn (in color too), cached at each size and freed by ImGui as a character
is, and a glyph font's index holds only the glyphs shaped. No ImGui change. It goes with its face: the font library's
`setFontRemovedHook` removes it before the face's bytes go; it is in `atlas->Fonts` beside the faces.

A string is taken when it has a character that needs shaping (`textNeedsShaping`: the scripts that join, reorder or
stack, combining marks, joiners, bidi controls, variation selectors, skin tones, regional indicators, tags; pure
ASCII is answered from its bytes). It is split into paragraphs at `'\n'`; in each, clusters (a base with its marks,
joiners and what they join, variation selectors, skin tones, tags, the keycap mark, a pair of regional indicators); a
source per cluster, the first of the face's that has its characters, as ImGui picks one (U+FE0F tries the emoji fonts
first, U+FE0E last; a character of no script stays in the source before it when that has it and isn't an emoji font);
the script of each character (HarfBuzz's data, Common and Inherited take their neighbours'); bidi levels (SheenBidi,
the paragraph's direction from its first strong character) only when there is a right-to-left character. A run of one
source, script and level is shaped by HarfBuzz with the paragraph as context, default ignorables removed. Lines break
after blanks as ImGui's do, a word longer than the line at the last cluster that fits; each line is put in display
order (rules L1 and L2, by clusters). Positions are at a font size of 1, so one layout serves every size.

An editor's queries (`Shaper::caretX`, `offsetAtX`, `selectionSpans`, through `text::caretX` and the others; used by
`imlui.text.edit_layout`) are about one line, shaped alone as the editor draws it. Its layout is then made with its
**caret pieces** (`ShapedCluster`, left to right): one per cluster, or, where HarfBuzz made one cluster of several (a
ligature: lam alef, "fi"), its width divided evenly among them in its direction, so every cluster boundary
(`text::clusterStart`, where `EditBuffer` puts a caret) has a place. Carets are logical (moving is in logical order): the
caret at an offset is at the leading edge of the cluster that starts there (its left edge if left to right, its right
edge if right to left), and at the line's end at the trailing edge of its last cluster in logical order. A hit takes
the nearer edge of the piece under x and the offset on that side of it, or, where the direction changes and that
offset's caret is elsewhere, the offset of the piece across the edge whose caret is there. A selection is the pieces
starting in the range, touching ones merged. The queries share the layout cache with drawing (`textshaping.layouts`,
the same cap): a line drawn before it was edited is shaped again with its pieces, once, and replaces its layout.

| Module | Purpose |
|---|---|
| `imlui.features.textshaping.unicode` | `needsShaping`, `isRightToLeft`, `extendsCluster`, `isRegionalIndicator`, `isInvisible`, `decodeUtf8` (as ImGui reads UTF-8), `clusterStartIn`, `textNeedsShaping`, `unicodeFunctions` (HarfBuzz's, made under a `LeakIgnoreScope`: HarfBuzz keeps them until exit) |
| `imlui.features.textshaping.layout` | The glyph fonts and the layout: `ShapedGlyph`, `ShapedCluster` (a caret piece), `ShapedLine`, `ShapedText`, `canShape`, `shapeText(face, s, wrap, withClusters)`, `forgetGlyphFonts`, and for tests `glyphFontCount`, `glyphFontOf`, `glyphOfCode` |
| `imlui.features.textshaping.shaper` | The `Shaper` the feature sets: the callbacks (the editor's queries and rich text's cluster widths too, over a line's layout with its caret pieces) over a cache of layouts keyed by face, text and wrap width over size (a frame hashes the text and walks the glyphs; 2048 layouts and 32 MiB at most, in two generations: a full one drops the older, which holds what wasn't used since, and a layout over 4 MiB is kept alone, the last such one; a line without a wrap width is made with its caret pieces, so an editor's width and caret share one layout; emptied when a glyph font goes); a walk over a wrapped paragraph's lines, which asks `wrapPosition` with each line's rest, is answered from the paragraph's one layout; a shaped text `draw::fitText` cut is kept by the core (`draw.fittedTexts`, 1024 at most), so the prefixes its search measures are shaped once, not every frame, registered as `textshaping.layouts` (cap) and `textshaping.glyphFonts` (per state); `faceRemoved`, `shapedCacheSize`, `shapeCount` |
| `imlui.features.textshaping.linked` | The entry, `imlui::textshaping::linkedFeature`: its `registerTypes` sets the shaper and the font library's hook |

A `TextField` and a `TextArea` are imlui's text editor, whose layout (`imlui.text.edit_layout`) measures shaped lines
with the shaper, and which draws each line as it was measured. Rich text (`spans`, `format = "markdown"`, selectable
text, a `ListItem`'s spans) is laid out by `imlui.text.text_layout` part by part: a part the shaper takes is wrapped by
the widths of its clusters (`Shaper::clusterWidths`: a line's caret pieces added up per cluster, in logical order, from
the same cached layout as its drawing and the editor's queries), and each of its fragments on a line is measured,
drawn, hit (`caretX`, `offsetAtX`) and selected (`selectionSpans`) as the shaper draws it alone. The fragments of a
line are placed left to right in their order: there is no reordering across parts. Left for later
([roadmap](roadmap.md#text-shaping)): bidi across a rich text's parts, the layout mirrored for right-to-left, a wrapped
paragraph's direction (each line finds its own), ImGui's own widgets (`Link`), and a terminal's cells.

### Video feature (`src/imlui/features/video/`, target `imlui::feature_video`)

Not in `imlui_core`: linked only by a program that names `video` in its `FEATURES` ([Optional
features](#optional-features)), with `audio`, whose mixer a video's sound goes through. The element talks to a
`Playback`: imlui's `Player` with the platform's decoder, or in a browser the browser's own video. The frame, the conversion, the
queue, the presenter, the drawing and the picture taken are what the [`Camera`](#camera-feature-srcimluifeaturescamera-target-imluifeature_camera) shares.

| Module | Purpose |
|---|---|
| `imlui.features.video.frame` | `Frame`: a picture in its producer's memory (`time`, the visible `width` and `height`, `layout`: `Nv12`, `I420`, `I422`, `I444`, `Yuy2`, `Bgra`, `Rgba`; `bits` of a sample, P010 being `Nv12` with 16; up to three `planes` with strides, `color`: `ColorMatrix`, range, `Transfer` and `peak`, `rotation`, `keepAlive`, which holds the memory). `StoredFrame`: one with its pixels, converted to RGBA or with its planes as they were. `rgbaBytes`, `displaySize` (for pixels that aren't square), `hdrPeak` |
| `imlui.features.video.convert` | `convertToRgba(frame, out)`: BT.601, BT.709 or BT.2020, limited or full range, 8 to 16 bits, in 16.16 fixed point, within 1 of the exact values; odd sizes, padded and bottom-up rows; [HDR](#video-feature-srcimluifeaturesvideo-target-imluifeature_video) to the screen's range. U and V aren't interpolated. Any thread. Plain loops the compiler vectorizes, no intrinsics |
| `imlui.features.video.planes` | The planes a layout has (`planeFormats`), and a frame kept with them: `copyPlanes`, `planesOf` |
| `imlui.features.video.windows_media` | On Windows: Media Foundation, loaded and started once, for the decoder and the [recording feature](#recording-feature-srcimluifeaturesrecording-target-imluifeature_recording)'s encoder |
| `imlui.features.video.linux_ffmpeg` | On Linux: the system's FFmpeg (namespace `imlui::video::ffmpeg`), loaded once, its functions and the table of its offsets, the ways to a GPU's codecs, for the decoder and the recording feature's encoder |
| `imlui.features.video.color` | The numbers of the conversion, for the CPU and the shader alike: the matrices, PQ's curve, `ToneCurve`; `pictureShader` and its `shaderConstants(frame)` |
| `imlui.features.video.picture_shader_code` | `shaders/picture.slang`, compiled: made by the target [`imlui_shaders`](development.md#shaders), not by hand |
| `imlui.features.video.queue` | `FrameQueue`: the frames between a producer's thread and the main one |
| `imlui.features.video.presenter` | `FramePresenter`: a queue's frames, each at its time, in a [`StreamTexture`](#images) or [through the shader](#renderers) |
| `imlui.features.video.decoder` | `Decoder`: what a platform implements. `open(MediaSource)` (a file, a URL or bytes in memory) → `MediaInfo`, `next()` → a `Frame`, a `SoundChunk` (stereo floats at 48 kHz) or `MediaEnd`, in the order of their times, but for sound that goes first by the player's `Pace` (`setPace`: `soundFirst()`, `late()`); `seek` (to a key frame at or before), `seekable` (false: a `seek` changes nothing), `chooseSound` (another of `MediaInfo::soundTracks`, from the next `seek` on), `loadedUntil`, `dropPictures`, `decoding` (`Gpu`, `Software`, or `Unknown` where the platform doesn't tell), `cancel` (any thread, never waiting). Used on one thread of the player's, so it may block |
| `imlui.features.video.platform` | `platformDecoder(DecoderOptions)`: the system's, or why there is none. `gpu = false`: in software alone (on Android with the device's decoder behind it). One implementation unit per platform in `platform/`, chosen in the feature's `CMakeLists.txt`: `windows.cpp` (Media Foundation's source reader), `android.cpp` (the NDK's extractor and codecs), `linux.cpp` (the system's FFmpeg), `other.cpp` (not supported yet); none on the web |
| `imlui.features.video.sound_decoder` | `withOwnSound(platform's decoder)`: a `Decoder` that opens with the platform's, and what that refuses with the audio feature's decoders when its first bytes are a sound's. The platform's comes first: it reads a file as it plays, and an Ogg may hold a video |
| `imlui.features.video.codec_picture` | Where a picture is in an Android codec's buffer: `codecPicture(CodecPictureFormat)` (what the codec says: its color format, stride, slice height, crop, or the exact planes of its `image-data`) → `CodecPicture`, or what it has that can't be shown; `copyCodecPicture` → a `Frame` with its own memory, NV12 (8 bits, or P010) or I420, nothing when the buffer is too short. No Android header, so every machine tests it |
| `imlui.features.video.language` | `languageTag(stored)`: the language a file names (`"ger"`, `"deu"`) as a short tag (`"de"`), by Unicode's table |
| `imlui.features.video.mp4_edits` | `mp4Starts(size, read)`: when an MP4's first picture and each sound's first sample are due, by its edit lists, for Windows, whose decoder leaves them out; and which sound is the default, for Windows and Android, which don't tell. A walk over the boxes that reads a few hundred bytes and trusts no number in them |
| `imlui.features.video.sound_ring` | `SoundRing`: 0.3 s of decoded sound between the decode thread and the audio thread, without a lock, and the clock the picture follows; at another rate (`setRate`) stretched on its way out by `audio`'s `TimeStretch`; `soundSource(ring)`: it as a mixer's `Source` |
| `imlui.features.video.playback` | `Playback`: one video being played, as the element sees it, whoever plays it (`setPlaying`, `setLoop`, `setGain`, `setRate`, `setSoundTrack`, `setDecoder` (`DecoderChoice`), `seek`, `seekable` (the transport's slider is disabled without), `update(now)`, `present()` → the picture's texture and turn, `capture()` → its pixels as they are stored, `status`, `error`, `position`, `loadedUntil`, `decoding`, `soundTrack`, `info`, `takeEnded`, `mustReopen`, `takeStopped`). `openPlayback(source, options)` makes the platform's, `shutdownPlaybacks` ends what they left running. One implementation unit in `playback/`, chosen in the feature's `CMakeLists.txt`: `player.cpp` (a `Player`) or `browser.cpp` (with `web/video.lib.js`) |
| `imlui.features.video.playback_clock` | `PlaybackClock`: the time the pictures follow, on the main thread: the sound's (a `SoundRing`), or without any the app's (`advance`), held while paused (`hold`), at the video's rate. `placeAt(time)`: where in the video that is, by the `Round`s of a loop. `look`, `movedAt`: whether it stands. Knows no decoder and no file |
| `imlui.features.video.decoder_maker` | `DecoderMaker`: which decoder a player gets, by the `DecoderChoice`, `IMLUI_VIDEO_DECODING` and `setDecoderFactory` (tests), as they were when it was opened |
| `imlui.features.video.player_state` | `PlayerState`: what a player's main thread and its decode thread share under one mutex: what the first wants, what the second did. How each tells the other: `tellThread`, `tellThreadToEnd`, `tellMainThread`, `tellError`, and a `Refusal`, when the source can't go to a place (`tellRefusal`: the log's line) |
| `imlui.features.video.feeder` | `runFeeder(state, choice)`: the decode thread's work. Pictures into the `FrameQueue` and sound into the `SoundRing`, each where there is room, one generation after the other; the skipping up to a place, the loop, and what gives way on a slow PC (`pictureGivesWay`, the decoder's `Pace`) |
| `imlui.features.video.source_reader` | `SourceReader`: a source as the decode thread has it open: `open`, `next`, and what a seek, another round of a loop (`startOver`), another sound track (`changeTrack`) and another way to decode (`changeDecoder`) do to its decoder, each done, refused or an error. It tells how far a URL has loaded and what decodes the pictures |
| `imlui.features.video.decode_threads` | The decode threads from their start to their end: `startDecodeThread`, `closeDecodeThread` (never waits), `closingThreadCount`, `shutdownPlayers` (the Engine's end) |
| `imlui.features.video.player` | `Player`, imlui's own `Playback`: a decode thread, a `FrameQueue`, a `FramePresenter`, a `SoundRing` and a voice; `setPlaying`, `seek`, `setLoop`, `setGain`, `setRate`, `update(now)`, `present()`, `status`, `position`, `takeEnded`. A pause holds its clock at once (`PlaybackClock::hold`), where the ring's runs on to the end of what the device had taken. |
| `imlui.features.video.video` | The `Video` element: a ticking element as `AudioPlayer` is, that owns a `Playback`, finds what `source` names, draws the picture (turned, rounded, `Image`'s fill modes) or the `poster` (from the app's image cache) and `audio`'s transport |
| `imlui.features.video.picture_draw` | `MovingPicture` (a presenter's texture or the shader's picture, its turn) and `drawMovingPicture`: it in a rectangle, turned, mirrored, rounded, in `Image`'s fill modes; `Video`'s and `Camera`'s |
| `imlui.features.video.subtitles` | `Subtitles::parse(bytes)`: the cues (`Cue`: start, end, parts that look the same) of an `.srt` or `.vtt`; `at(seconds)`, `nextChange(seconds)`. Knows no element and no file |
| `imlui.features.video.subtitle_file` | `readSubtitles(MediaSource)`: a file, a `content://` address or bytes in memory, read and parsed. Any thread |
| `imlui.features.video.subtitle_view` | `SubtitleView`: the cues of the moment (`follow`), their `text()`, and them drawn over a picture |
| `imlui.features.video.picture` | `ShownPicture` (what is on screen as it is stored: pixels, turn, the size to show) and `makePicture` of it, a `Picture`: upright, that size, opaque. `encodedPicture`, `savePicture`, `plainPng`. Any thread |
| `imlui.features.video.exif` | `exifData(taken, offset)`: the metadata of a photo's file; `localOffset`. Any thread |
| `imlui.features.video.picture_store` | `holdPicture`: a `Picture` with a name (`picture:/3.png`) for as long as it is held, and `pictureMount()`, which serves the held ones |
| `imlui.features.video.picture_object` | A held `Picture` as Lua's value of that name (`LuaConvert`), which `release()` empties |
| `imlui.features.video.full_screen` | `FullScreen`: an element over the whole window and the window over the screen. `enter`, `leave`, `follow` (each tick), `begin` and `end` around what it draws |
| `imlui.features.video.awake` | `ScreenHold`: a video's part in keeping the screen on. The first asks the system (`OsServices::keepScreenOn`, SDL's; in a browser the page's wake lock), the last lets go; `screenHolds` |
| `imlui.features.video.linked` | The entry, `imlui::video::linkedFeature`: `Video`, its Lua part (which stores the creating script as `__base`, as `ui.Image` does), the Engine's shutdown |

**The way of a frame.** The producer's thread waits for room (`waitForRoom`), converts into a buffer the queue got back
and queues it (`pushConverted`). In each frame that renders the picture, `FramePresenter::present(now)` takes the
newest frame whose time has come (`take`), hands its pixels to the `StreamTexture`, gives the buffer that came back to
the queue, and asks for the app's frame at the next one's time (`requestFrameAfter`). So a video of 30 frames a second
has the app render 30 times a second, and nothing is allocated or converted on the main thread. A frame pushed
unconverted (`push(Frame)`) is converted by `present`, on the main thread: for a small preview.

**The colors, on the GPU.** Where the platform's decoder allows it (`MediaInfo::planes`: Windows, Linux, Android) and the
renderer has [pictures through a shader](#renderers), nothing is converted on the CPU. The decode thread copies the planes as they are
into the queue's buffer (1.5 bytes a pixel, 3 with more than 8 bits, where RGBA is 4; the decoder has its own buffer
back at once), the presenter uploads them, and `shaders/picture.slang` converts while the picture is drawn.

- It is `convert.cppm`'s work step by step, [HDR](#video-feature-srcimluifeaturesvideo-target-imluifeature_video)'s curves
  included, with the numbers of `imlui.features.video.color`. The curves are computed where the CPU has tables. The same
  U and V give the same color, within 1 of 255 (2 for HDR). Between them the shader interpolates, which the CPU
  doesn't, so an edge between two colors is smoother.
- **Falling back is automatic.** The presenter tells the queue whether it takes planes (`setTakesPlanes`). A renderer
  that can't make the picture is asked once; what still waits with planes is converted by the presenter, and the decode
  thread converts from then on. Another renderer (after a lost device) is asked again. A layout without planes of
  its own for U and V (`Yuy2`, `Bgra`) is always converted on the CPU.
- The shown planes stay in memory, for a lost device and for `capture()`, which converts them on the CPU in its
  background task: a picture taken is the CPU's in every program.
- **For another platform** a decoder sets `MediaInfo::planes` when its frames are planar with their real `bits`; the rest
  is shared. A browser converts by itself.

- **The clock is the caller's**: `now` is the source's position in seconds (a video's sound decides it). The queue only
  compares.
- **Late frames are dropped, not caught up with**: `take` passes over all but the newest due one (`dropped()`).
- **Bounded**: 4 frames by default (8 MB each at 1920 x 1080), and one buffer more to go round. A full queue refuses
  (`Full`), so a decoder waits; with `dropOldest`, for a camera, the oldest makes room.
- **A seek** is `newGeneration()`: the frames that wait go, and what the producer still pushes for the generation before
  is `Stale`. The shown picture stays until the new place's first frame.
- **Waking**: a frame that finds the queue empty posts one `requestFrame()` to the main thread. An element that isn't
  rendered (culled, hidden) takes nothing, so the queue stays full, wakes nobody, and its decoder waits; rendered again,
  it shows the frame of its time. Paused (`present(now, false)`) asks for no frame either.
- **Ending**: `close()` lets a waiting producer return, before its thread is joined. The queue is shared (`shared_ptr`),
  so either side may go first. The cache registry's `video.frames` counts what waits.

**How a video plays.** Two threads: the main one has the `Player`, the clock and the presenter, the decode thread the
feeder and, in its `SourceReader`, the decoder. The main thread says what it wants (playing, a place, loop, hidden)
under a short lock (`PlayerState`); the decode thread takes items from the decoder in the order of their times and puts
each where there is room, waiting otherwise. The audio thread reads the ring, without a lock.

- **The clock is the sound's.** Each read of the ring by the audio thread tells which seconds it handed out, and the
  ring's `time()` goes through them, never past them: a ring that ran dry (a slow connection), a device that stopped
  and a pause all hold the picture with the sound. A gap in a sound track is filled with silence, so a video goes on
  after its sound's end. Without a sound track or a device the app's clock leads, no further than the pictures came.
- **At another rate** nothing changes for the decoder: every time, the ring's included, is the video's own. The sound is
  stretched as the audio thread takes it from the ring, whose clock then runs through it at that pace, and the app's
  clock runs at the rate where there is no sound. What waits in real time (the next picture's frame, the end's) divides
  by it. So a change is heard with the next buffer, and `position` doesn't jump. A browser does it itself
  (`playbackRate` with `preservesPitch`).
- **Another sound track** while it plays goes on in the same ring and generation: the decoder changes its stream and is
  sent back to where the sound written ends, or to the last picture it gave if that is before; it lands on a key frame,
  and what came already (pictures and sound) is skipped. Meanwhile the ring's 0.3 s of the old sound and the queue's
  pictures play, so nothing is noticed unless the key frame is far or the server slow; then the clock holds. Paused, or
  with all of it decoded, it is a seek to where the video stands.
- **What has loaded** is asked of a URL's decoder by its own thread, four times a second, also while it waits for a paused
  video, until all is there. A paused video asks for a frame of the app's when that moved by a tenth of a second.
- **A slow PC**: a picture whose conversion would take longer than the sound that waits is left out
  (`pictureGivesWay()`), so the sound isn't kept waiting and the video doesn't slow down. Some pictures always come.
- **A decoder slower than the video** would hold the sound back too, whose items come in the order of the times. So the
  player gives it a `Pace` to ask: `soundFirst()` when less than 0.15 s of sound waits in the ring, `late()` for the time
  the sound is at. A decoder that follows it gives its sound then without the pictures before it, and drops the packets
  up to the last key frame that is due already: decoding starts again there. Pictures that are late are shown all the
  same, until better ones come: a few old ones say more than none. A new place's first picture is waited for a second,
  so that a seek doesn't begin with sound alone. When another place is wanted, `soundFirst()` holds too: what comes then
  goes nowhere, and the seek needn't wait for the picture under way. Android's decoder follows; the others are waited
  for, and the clock with them.
- **Sound never goes on over nothing unsaid.** While a place has no picture yet the status is `Buffering`. A decoder that
  reaches the end and gave none of a video's pictures is an error (`takeEnd()`), and so is a picture the presenter
  can't show (larger than the device's textures).
- **A seek** makes a new generation and a new ring, so nothing is reset under the audio thread. The decoder lands on a
  key frame; the player skips to the place. Seeks asked for while one is under way (a slider dragged) leave one behind
  it, the last.
- **A source that can't seek** says so (`Decoder::seekable()`): Media Foundation by the source's characteristics
  (`MFMEDIASOURCE_CAN_SEEK`), FFmpeg by the demuxer's flag (a live HLS list) or a connection without ranges. Then `seek()`
  and `setSoundTrack()` do nothing, a line in the log aside, and nothing that waits is lost. On
  Android the server is asked for a part of the file as it is opened (below). A generation that was started all the same (that seek, a video shown again) is
  answered with a `Refusal`, the place where what the decoder gave ends; the player starts the next one there, with
  no seek, and the sound track goes back. A `seek()` that fails on a source that can seek is an error, as before. At its
  end such a video is opened again to play again (`mustReopen()`, the element's part). In a browser a place outside of
  what `seekable` holds isn't asked for: Chrome would go to the start.
- **A loop** is one unbroken stretch of the clock: the decoder starts over while the end still plays, and the rounds say
  which place in the video a time is. A source that can't seek is opened again by another decoder meanwhile
  (`SourceReader::startOver()`), unless its length isn't known: then the video ends, and the log says why. A `seek()` to
  the start that fails otherwise is an error, and so is a source that doesn't open again. A loop turned off when the
  next round is decoded ends at that round's start for such a source, which can't go back
  (`PlaybackClock::nextRound()`), and one turned on when all is decoded goes on from the end. A full queue or ring keeps
  the thread from running ahead; where neither is filled (a silent video in a terminal, whose decoder has nothing to
  give) it waits for the clock (`waitForClock`).
- **Hidden** (two updates without a `present()`): with sound, pictures are thrown away unconverted and the app renders
  no frames for it, but for one at the end. Without, the clock goes on alone and the player seeks when it's seen again;
  one that can't seek waits instead.
- **Closing never waits.** `cancel()` makes a stalled decoder return, and the thread is joined by a later frame, when it
  is done (`video.closing`). At the program's end `shutdownPlayers` waits a second at most and leaves a thread that
  hangs in the OS to the process's end, with a warning.

**Subtitles.** The file is read and parsed on a background thread (`readSubtitles`), by one lenient reader for both
formats: a cue is a line with `-->` between two times and the lines up to an empty one; what stands before it is a number,
a name, a note or a style, and left out. Files come from anywhere, so all of it is bounded: 8 MB a file, 4 KB a cue, 8 cues
at once, each byte looked at a fixed number of times. A cue's time is the video's, so the element asks for the cues at
`position` in each update, by a binary search and a look back that ends where no earlier cue lasts long enough
(`m_endsBy`), and for a frame at `nextChange` while it plays: with a slow video, or none in a terminal, a text still
comes and goes on time. They are drawn by `RichText` after the picture, in the same window, so full screen and the
rounded box's clip apply, and what overlays the picture (full screen's transport) moves them up.

**A picture taken.** `capture()` copies what is shown at once, on the main thread (the presenter keeps its pixels in
memory; in a browser `readPixels` of the video's texture, which can't be tainted: a video of another site only plays with
its leave), so it is the picture that was on screen. The turn, the stretch and the encoding are a background task's. To an
`Image` it is a resource like any: the feature brings a mount for `picture:/`, whose files are PNGs without compression
made when they are read, so the image cache needs to know nothing of it. The name lives as long as Lua's value; the
cache may keep the decoded image longer, as any. Lua sees a few bytes where there are megabytes, so the store counts them
and has Lua collect its garbage for every 64 MB newly held. That bounds what piles up, loosely: a script that keeps the last picture
and releases none has up to four of 48 MB at a time, three of 100 MB. `release()` (and `<close>`) is exact: Lua's value (`PictureValue`) lets go of
its `shared_ptr` and keeps the number and the size. Each task that encodes has a `shared_ptr` of its own, so it needs no word of
a release; whoever else keeps one keeps the pixels, a settled `Promise` too, so `Camera` drops those of its own photos when they
are taken.

**When it was taken.** Who takes a photo sets `ShownPicture::takenAt` (`Camera::takePhoto`, the moment it copies the
picture; one lit by the flash is copied when the light is on; of a photo the camera took itself, `Still::takenAt`, the moment Android says that it is exposed, as the
file comes later), and `Picture` keeps it; a video's picture has none.
`encodedPicture` then puts one block of fixed fields into the file (`exifData`, a constant whose times are filled in: 4 KB of code on Windows, where one put together at run time was 17), after a JPEG's JFIF segment and in an `eXIf` chunk after a
PNG's header: a few lines beside stb_image_write, which writes no metadata, so there is no EXIF library. The time is the local one with its offset
from UTC, which is asked for when the file is made. The files for an `Image` (`picture:/`) have none. Not every reader looks
into a PNG: Android 16 does, Android 10 and Windows don't. (Windows would take a `Creation Time` text in EXIF's form, which isn't the one PNG asks for.)

**Another decoder** (`Video`'s `decoder`, `Player::setDecoder`) is a seek to where the video stands: a new generation,
at whose start the decode thread makes the other decoder, opens the source with it, chooses the sound track, seeks,
and only then lets the old one go. So the picture stays until the next one is there, nothing the element shows
(`duration`, the size, the tracks) is lost, and one that can't take the video changes nothing but a line in the log. For
that moment there are two; `cancel()` reaches both. `IMLUI_VIDEO_DECODING` is read when a player is made
(`DecoderMaker`).

**Full screen** is a top-level ImGui window over the main viewport, as a modal bottom sheet's: not a popup, a layer of
keys of its own (`key_layers::noteModal`), the focus taken and given back. The element keeps its place in the app with an
empty item and draws the same texture there. The window's own full screen goes through `requestWindowAction`, as a
caption button's. It ends by itself when the window left full screen, and when its element had no render in ImGui's last
frame: a frame that leaves it out may be the last one asked for, so each `begin` posts a look at that. Its place may be
scrolled away or culled, which `cull::noteNonVisual` keeps from happening.

**The screen** is held by a video that plays, has pictures and was rendered since the tick before the last: a minimized
window ticks without rendering. The hold asks for one more tick when it may be over.

**Windows' decoder** (`platform/windows.cpp`):

- `mfplat.dll` and `mfreadwrite.dll` are loaded at the first video, so an app starts on Windows N. Media Foundation and
  COM's multithreaded apartment then stay for the program's life: taken down with a video's thread, the next URL
  crashed in Windows' network components.
- Pictures are NV12, or P010 for 10 bits, with their decoder's padding (1080 rows come as 1088), cut by the media type's
  aperture; the matrix, range and transfer are the file's, else BT.709 from 720 rows up and BT.601 below. The rotation is
  the clockwise turn.
- **Which layout a decoder is asked for depends on the codec** (`pictureLayouts`): AV1's gives 8 bits of 10 when asked
  for NV12, and for P010 goes over to NV12 by itself for a video of 8 bits. VP9's is the other way round: asked for P010
  with a video of 8 bits it never answers, asked for NV12 it goes over to P010. H.264's takes a video of 10 bits,
  4:2:2 or 4:4:4 and fails at its first picture, so its profile is an error at the open.
- Opening is asynchronous with a wait that `cancel()` ends. A read or a seek waits for the media source's events, so
  `cancel()` queues an error in the source (`QueueEvent(MEError)`), which every wait of the reader takes, on a
  thread of the system's pool, as that may take its time (a new thread each time left a few KB of Media Foundation's in
  the process). The source is shut down after the reader is released, never while it reads: a
  shutdown drops the events and wakes nobody, and the read, or the reader's release, could hang for good. Not all can
  be cut short: a decoder that is made, or a new reader's first read, which takes the error only late. So `cancel()` is
  looked for before each such step of an open, a read and the change to software (`goesOn()`), and at most the one under
  way is waited for: that read some 10 to 40 ms, 5 s were seen with every core of the PC taken.
- **It decodes on the GPU where it can.** The reader gets a Direct3D 11 device, with which Windows' own decoders use the
  GPU's. It is one for all open videos, apart from the renderer's, made when the first opens (`d3d11.dll` is loaded then)
  and gone with the last. The pictures come back to memory through a staging texture that is kept for the next ones, so
  what follows the decoder is the same either way. `IMF2DBuffer::Lock2D` does the same with a new texture each time: 600
  pictures of 1920 x 1080 took 3.2 s with it, 0.45 s so.
- **Software takes over by itself**, where the GPU isn't there, is only Windows' basic driver (WARP), doesn't take the
  video (its codec, its size), fails, or is lost while the video plays (a driver's update). A new reader without the
  device goes on with the same media source, from where the pictures and the sound given end, so nothing comes twice or
  is missing, and an error is one only when software has it too. That video stays in software; the next one that opens
  tries the GPU again. The log says for each video what decodes it, and why it isn't the GPU (`video: 'a.mp4' is decoded
  in software: ...`); `Decoder::decoding()` tells the player, which asks it at each picture, and the element's
  `decoding` says it to scripts.
- **Two failures of the GPU's show no error**, so they are looked for: a decoder that takes the device and then decodes in
  software, seen by its textures, which are no decoder's; and a lost device, with which the reader goes on, leaves
  pictures out and ends early (the device is asked after each picture). After an error the reader isn't read again until a
  seek: it may never answer.
- **An MP4's edit list is left out by Media Foundation**: a sample comes at the time it is stored with. A video with
  B-frames has its first picture up to two later (67 ms at 30 a second), AAC its first sound 21 to 23 ms, a cut starts at
  its key frame, a stream that is to begin late doesn't. `imlui.features.video.mp4_edits` reads when the first sample of each
  stream is due; what the reader gives it instead is the distance the whole stream is moved by (`correctTimes`), so
  nothing depends on which part of the list Windows applies (with two edits it does take the second's start off). What
  is before 0 then is left out. Where the list isn't there, or the samples are in fragments, the times stay as they
  come.
- **Sound tracks**: the reader lists an MP4's from the last to the first, so the list is turned round. Which one it selects
  by itself isn't the file's default (its `tkhd` flag, read with the edit lists). After another is selected its samples
  come from the start, or not at all, until the reader is sought.
- **How much has loaded** is the byte stream's cache (`IMFByteStreamCacheControl2::GetByteRanges`): the bytes that have
  come from where the source reads on, as a part of the file, are taken for the same part of its length.
- **A URL is opened in two steps** for that, its bytes and then the media source on them, over one connection. The
  edit list is only read where it is before the pictures and sounds (a file made for the web): behind them a jump to
  the file's end and back would cost seconds on a slow server. A video of a server whose index is at the end keeps the
  67 ms.

**Android's decoder** (`platform/android.cpp`): `AMediaExtractor` takes the file apart, an `AMediaCodec` per stream
decodes it, on the decode thread and into memory. There is no surface, so the window going to the background ends
nothing.

- **The order of the times.** One extractor gives both streams' packets, and a codec holds pictures back until it got
  more, so the packets the other stream isn't ready for wait in a queue. A stream shorter than the other gets its
  codec's end as soon as the file is read past it; one with a gap of more than 10 s is taken for silent until it goes
  on.
- **Pictures** are copied out of the codec's buffer at once: a device has few of them, and a seek takes them all. The
  copy is NV12 where U and V are interleaved in that order, else I420, 8 bits or P010's 16, so every layout imlui reads
  goes to the shader. The
  layout differs per device, so each buffer is asked for its own (`image-data`, else color format, stride, slice height
  and crop). 4:2:0 only. A video of more than 8 bits (by its profile or transfer) is asked for as P010 from Android 13 on;
  before, and from a codec that refuses that, as 8 bits, which an HDR video's transfer still says how to show. The
  matrix without the file's word is BT.709 from 720 rows up.
- **Sound** goes through `imlui.features.audio.converter`, and its time is counted: files round theirs.
- **A seek** starts the sound 0.1 s early, as a codec's first packet after one only primes it. The start is reached by
  choosing the tracks again: a seek to 0 leaves the priming packet, which is before 0, out. An Ogg's and an MPEG-TS's
  stay where they were then, so those are sought to 0. Android 10 doesn't
  apply an MP4's edit list, so there AAC begins 21 ms late, and a loop has a gap that long.
- **No Java of imlui's**, but the system reads URLs through its own, so those threads are attached to the VM
  (`SDL_GetAndroidJNIEnv`). It tries an address that doesn't answer for half a minute and doesn't say why, so
  `HttpURLConnection` asks for it first, through JNI: "the server answers 404" is its answer.
- **Whether a URL can seek** that request tells too: it asks for the file from its second byte on, as the system does
  after a seek, and anything but a 206 means that the server gives no parts. The system itself only tells by an
  `AMediaExtractor_seekTo` that returns what it does at the end of a file (`AMEDIA_ERROR_END_OF_STREAM`), and the
  extractor has no place any more then, so nothing could go on. Up to about 20 MB of a file stay in the system's memory,
  where it can seek without the server; that isn't relied on. Another codec that is tried, or one that was taken back,
  still goes back to its place that way (`goTo()`). A file and a `content://` address can always seek: a pipe isn't opened.
- **A `content://` address** goes the same way, on the opening's thread: `ContentResolver.openFileDescriptor` through
  JNI (`platform::ContentFile`, which images, sounds, subtitles, `readFile` and `writeFile` use too), whose number the
  extractor gets (`AMediaExtractor_setDataSourceFd`). What Java throws (no permission, no such file) is the error's text.
  Never SDL's own way (`SDL_IOFromFile`, `SDL_LoadFile`, `SDL_SaveFile`; SDL 3.4.20): its Java part catches only the
  `FileNotFoundException`, and its C part doesn't look for another. For an address the app may not open (a
  `SecurityException`: a photo in the gallery that isn't the app's any more) JNI then gives 0, which SDL reads and closes
  as the file's descriptor. The process's 0 is free from then on, the graphics driver's fences take it, the next address
  closes it under them (the exception stays pending on the worker, where each later open gives 0 too), and Android ends
  the app: `fdsan: attempted to close file descriptor 0`, in `vkQueuePresentKHR`, `fdopen` or a binder thread, seconds
  later. Fixed upstream on SDL's main ([PR #15691](https://github.com/libsdl-org/SDL/pull/15691), for 3.6); the
  workaround stays while imlui vendors SDL 3.4 ([roadmap](roadmap.md#next)). Tests: `ContentAddress.*` in the [Android
  test app](development.md#running-tests-on-an-android-emulator), as only an app has Java;
  `FileAddress.OnlyContentFileOpensAContentAddress` looks for SDL's functions in the sources.
- **Another sound track** gets a codec of its own before the old one goes, so one there is no codec for changes nothing.
  The extractor doesn't tell the default; an MP4's is read by `mp4_edits`, not from a server.
- **How much has loaded** is `AMediaExtractor_getCachedDuration`, the system's estimate, added to where the file is read.
- **`cancel()`** leaves an opening to the thread it runs on, and ends a stalled read by closing its data source, on
  another thread. A codec that is made, started or flushed can't be cut short, nor can the read of a file: `cancel()` is
  looked for before each such step of an open, a seek and a change of decoder (`goesOn()`), and at most the one under
  way is waited for. A codec's next item is waited for 10 ms at a time. A connection that ends looks like the video's end: it is lost when more than 2 s are
  missing.
- **Codecs are taken back** by the system when another app needs them, which a background app loses first. The decoder
  makes new ones, seeks back and leaves out what it gave before.
- **The ways to the pictures** (`m_ways`) are a list, tried in turn: the device's codec and Android's own in software
  (`c2.android.*`, `OMX.google.*` on Android 10), for a video of more than 8 bits each asked for 10 and for 8. `gpu =
  false` puts Android's own first, and the device's behind it, with a warning when that is what plays. A device has a few
  hardware decoders for all its apps (the emulator's run out at three or four), so the first may not start. One makes
  way for the next, for this video, when it
  - doesn't start, fails before its first picture, or a second time after it;
  - has a layout imlui can't read;
  - **takes the packets and gives neither a picture nor an error**, as codecs do with what they can't decode: 64 packets
    or the whole file without one, or 2 s in which it doesn't move (5 s once it gave one, or with none behind it).

  With none left it is an error. The log says why each made way, and names the codec of the pictures
  (`video: its pictures are decoded by c2.android.avc.decoder (software)`).
- **Behind the sound** (`Pace`, above) `catchUp()` drops the packets before the last key frame due and flushes the codec.
  Within a long group of pictures there is nothing to skip to, so those pictures come late.
- **Whether that codec is hardware** (`decoding`): the names `c2.android.` and `OMX.google.` are Android's own, in
  software. Another name proves nothing, as makers ship software codecs too, so Java's `MediaCodecList` is asked for its
  `isHardwareAccelerated`, through JNI when the codec starts. That is what the maker declared; Android doesn't test
  it. Without an answer it is `Unknown`, never a guess.
- **In the background** the app's audio device is closed, so a video's clock stops, its ring fills and the decode thread
  waits.

**Linux' decoder** (`platform/linux.cpp`): the system's FFmpeg, `libavformat` to take the file apart (files, bytes, its
own http and https) and a `libavcodec` decoder for each stream, the pictures' on the GPU where that works.

- **Loaded, not linked, and no header of it**: `dlopen` when a video opens, on the decode thread (a distribution's build
  brings some fifty libraries along, the better part of a second from a cold disk). Without them an open fails with what to
  install, and the next one looks again.
- **A table of offsets per major version** (`platform/linux_ffmpeg.cppm`, which the recording feature's encoder shares; what
  the encoder alone calls it finds itself, so an app that only plays doesn't have it). The functions are called by their names; the fields that no function gives
  are read where `layouts` has them for that major (libavcodec 58 to 63, FFmpeg 4 to 9, 64-bit). FFmpeg promises not to
  move them within one. The newest installed is taken, a major that isn't in the table is refused, and a library whose
  version isn't its file name's too. **A new major** needs a row: `tools/ffmpeg/offsets.c`, compiled with its headers,
  prints it and the encoder's, and doesn't compile when something moved that they have as a constant.
- **Pictures are decoded on the GPU by default, software is the backup** it falls to by itself. FFmpeg gets a device
  (`av_hwdevice_ctx_create`) with the codec, decodes there, and each picture is copied back to memory
  (`av_hwframe_transfer_data`: NV12, or P010 for 10 bits), from where on all is as in software.
  - **The ways, in order**: VA-API on each `/dev/dri/renderD*` the user may open (of two GPUs one may have no driver for
    it, or not the codec), without any the one FFmpeg finds itself (through the X server); then FFmpeg's `cuda`, as
    NVIDIA's own driver has no VA-API. Not VDPAU, which is on its way out, nor Vulkan's video, which only new FFmpegs
    and drivers have.
  - **What moves on to the next way**: FFmpeg built without it, no device or driver, no permission, a picture in
    another format than the device's (FFmpeg goes on in software by itself when the GPU has no decoder for a profile
    or a size, on one thread), an error, a picture that can't be copied or has a format imlui can't show, 100 packets or
    a whole file without a picture. After the last way: software, on up to 8 threads. Once a picture came, a failure
    (a driver that was reset) goes to software at once, for the rest of the video; packets the file has damaged are left
    out as in software, up to 100 in a row.
  - **Nothing is missing and nothing is read again**: the packets since the key frame the last picture needs are kept
    (up to 32 MB; with more, the pictures go on at the next key frame), given to the next decoder, and what was shown
    before is left out.
  - **Which it is, and why software**, is in the log at `info`: `video: its pictures are decoded on the GPU, by vaapi on
    /dev/dri/renderD128`. A test has each step fail through `imlui.features.video.linux_gpu`, a module of the Linux
    build alone.
- **The order of the times** as on Android: the packets the other stream isn't ready for wait in a queue, a stream
  shorter than the other gets its end once the file is read past it, one with a gap of more than 10 s is silent.
- **Pictures** aren't copied but for the GPU's: a `Frame` holds the decoder's `AVFrame`, its rows as FFmpeg pads them,
  and [the shader](#video-feature-srcimluifeaturesvideo-target-imluifeature_video) gets the planes of all but YUY2, BGRA
  and RGBA. Planar YUV 4:2:0, 4:2:2 and 4:4:4 in 8, 10 and 12 bits, NV12, P010, YUY2, BGRA and RGBA, known by their names, as the numbers move with FFmpeg's versions; anything
  else (gray, planar RGB) is an error at the open, and so is Dolby Vision without a picture for other screens. Up to 8 threads decode a video's pictures, one
  when they last longer than 0.2 s, as each thread holds a picture back.
- **Sound** is interleaved and goes through `imlui.features.audio.converter`, its time counted, so libswresample isn't
  needed.
- **A seek** is `av_seek_frame` by the pictures. A file without an index (MPEG-TS) is entered at the place, not at a key
  frame, so the first key frame is looked at, and one after the place has it go further back. The start is reached from a
  second before it: the packet that primes a sound's codec is before 0. The file's own start is the video's 0.
- **Sound tracks** are the file's streams of sound, those not chosen discarded by the demuxer (`AVStream::discard`); the
  default is FFmpeg's best stream. Where the file has programs (each quality of an HLS list is one, each channel of a
  broadcast) they are those that share one with it, and those in none. A new one gets a decoder of its own. Their language and title are in the stream's
  metadata; of an MP4, FFmpeg up to 9 doesn't give the title.
- **`cancel()`** sets a flag that FFmpeg's interrupt callback reads, about every 100 ms of a stall. Not while the system
  resolves a server's name, which nothing interrupts. A server that is silent for 30 s is an error; a dropped connection
  is made again (`reconnect`), for some 4 s.
- FFmpeg's own log is turned off (it writes to stderr, a terminal app's screen), unless the program has set its level.

**HDR on any screen** (`convert.cppm`). imlui draws in 8 bits for a screen without HDR, so a picture in PQ (HDR10), HLG
or BT.2020's colors goes through linear light on its way to RGBA, on the decode thread:

1. To light, by the transfer's curve; HLG's then by its system gamma of 1.2, for a screen of 1000 nits.
2. Its luminance into the screen's by BT.2390's EETF: as it is up to a knee (about 90 nits for a video of 1000), and
   what is brighter bent so that the video's peak becomes the screen's white. The screen's white stands for 203 nits,
   BT.2408's paper white, so what isn't a highlight is about as bright as in the same video without HDR; paper white itself comes
   out at 229 of 255. The peak is the video's own word: its brightest pixel (MaxCLL), else the screen it was made on,
   else 1000 nits. HDR10+ and Dolby Vision's data for each scene isn't used.
3. From BT.2020's primaries to BT.709's; a color the screen hasn't is cut off, not brought near.
4. To the screen's numbers by a gamma of 2.2.

BT.2020 without HDR takes 1, 3 and 4. The shader (above) does the same. On the CPU the curves are tables, made once for a video. A 1920 x 1080 picture takes about
11 ms on a desktop PC (a release build), where one without HDR takes 2.6, in 8 bits as in 10: 4K at 60 a second is too much.

**In a browser** (`playback/browser.cpp`, `web/video.lib.js`) nothing of the above runs but the element: the browser
fetches, decodes, sounds and keeps the time, which is why the seam is `Playback` and not `Decoder` (a page has no
threads either). `Player` and what is under it are compiled and not linked: nothing there imports them.

- **A `<video>` element per `Playback`**, never in the document. C++ says what it wants through a few functions
  (`imlui_web_video_*`) and reads the element's state once a tick; the element's events only ask for a frame
  (`imlui_web_video_changed`). News (ended, stopped) are kept until that read, so nothing calls into Lua from an event.
- **Pictures**: `requestVideoFrameCallback` marks a new one and asks for a frame of the app's; `present()` then puts it
  into a WebGL texture of its own with `texImage2D(video)`, which never brings the pixels to the app. The texture is made
  in Emscripten's table (`GL.textures`), so its number is an `ImTextureID` and ImGui's OpenGL backend draws it as any
  other. It isn't a `StreamTexture`, which holds its pixels in memory. Let go, it is deleted after the frame that may
  still draw it; a lost WebGL context takes it, and the next picture makes another. The browser hands a turned recording
  over upright, so `rotation` is always `None`.
- **Unseen** (as `Player`: two updates without a `present()`) new pictures wake nobody and aren't uploaded; the end does.
- **Stopped by somebody else**: a `play()` the browser refuses and a `pause` the app didn't ask for are `takeStopped()`,
  and `playing` turns `false`. While the document is hidden they are the browser's housekeeping: the video is held and
  plays again when the page is seen.
- **Why it fails**: an element says only "source not supported" for a missing file, a refusing server and a strange
  codec alike. So a URL that didn't open is fetched once more, no further than the answer's head: its HTTP status, or
  with `no-cors` whether there is a server at all, tells a 404, a missing `Access-Control-Allow-Origin` and no connection
  from a video that can't be decoded. Every URL is asked for with CORS (`crossOrigin`): without it another site's video
  would play, but WebGL may not read it.
- **Sound tracks** are the element's `audioTracks`, where the browser has them; one is enabled at a time. **What has loaded**
  is the range of `buffered` that the place is in, read when a `progress` event asked for a frame.
- **Bytes** become a `Blob` with an address of its own (`blob:`), revoked with the `Playback`; so do files of the page's
  file system. Its type comes from its first bytes (`mediaType`: MP4, WebM, Ogg, WAV, FLAC, MP3), as Safari wants to be
  told; an unknown one gets none, and the browser looks for itself.
- **Letting go**: the listeners go with an `AbortController`, the frame callback is cancelled, and the element loses its
  source, which frees the decoder and the connection at once.

### Microphone feature (`src/imlui/features/microphone/`, target `imlui::feature_microphone`)

Linked only by a program that names `microphone` in its `FEATURES`, with `audio`, whose converter makes the mixer's format
of what a microphone gives. An app that only plays sound has none of it: of what they share, miniaudio's capture devices
are compiled in for both (`ma_device_init` reaches them, and miniaudio has no switch for them), and `dsl.deviceList`, the
microphones' and the cameras' lists for the DSL, is in audio's Lua part.

A microphone is asked for by its id (`MicrophoneUse`), a service turns it on once for all that want it, a platform's
`MicrophoneBackend` has it running, and its samples go through a `SoundSink` to a meter and to any number of
`SoundReader`s, each emptied by a thread of its own: an encoder's.

| Module | Purpose |
|---|---|
| `imlui.features.microphone.backend` | What a platform implements: `MicrophoneBackend` (`unsupported`, `watch(found)`, `setForeground`, `open(id, sink)` → what turns it off, `shutdown`), `MicrophoneDevice` (`id`, `name`, `isDefault`). No call waits for a device |
| `imlui.features.microphone.sound_sink` | `SoundSink`: the device's end (`asking`, `starting`, `opened(format, channels, rate, device)`, `samples(bytes, now)`, `failed`; any thread) and the app's (`state()`: `Asking`, `Starting`, `Running`, `Failed` with a `MicrophoneFailure`: `Busy`, `Unplugged`, `Denied`, `Failed`; `takePeak`, `listen`, `close`). Everything becomes the mixer's format by the `StreamConverter`. `SoundReader::read(wait)` gives audio's `SoundBlock`s (`time`, `frame`, `frames`, `samples`) in the `SoundWish`'s format (floats or 16 bits, 1 or 2 channels, 48 kHz), nullopt when none came, or why there won't be more, after all that came before; `cancel()` ends a wait. It holds ten seconds, then leaves out the oldest, which `frame` shows |
| `imlui.features.microphone.recorded_microphone` | `captureMicrophone(device)`: a microphone for a recording, permission and all, which `linked.cpp` hands to audio (`setSoundCapturer`) as the program starts |
| `imlui.features.microphone.microphones` | The service, main thread: `setMicrophoneBackend`, `microphones()`, `microphonesVersion`, `chooseMicrophone(all, wanted, inUse)` (what `device` means), `MicrophoneUse` (`state`, `level`, `listen`, `id`), `setMicrophonesForeground`, `microphonesOn` |
| `imlui.features.microphone.microphone` | The `Microphone` element: a ticking one that holds a `MicrophoneUse` while it renders, and `microphonePermission()`, the app's one question (`imlui.app.permission_question`, the camera's too) |
| `imlui.features.microphone.lua_functions` | `native.microphoneDevices`, `microphoneVersion`, and `microphoneNone` for the UI tests |
| `imlui.features.microphone.linked` | The entry, `imlui::microphone::linkedFeature` |
| `imlui.features.microphone.backends.gui`, `.platform` | The part for a window ([Backends](#backends)): `use()` sets the platform's microphones, unless `IMLUI_MICROPHONE=none` or the run takes a screenshot (`isScreenshotRun()`). `backends/gui/miniaudio.cpp`, in a browser `web.cpp` with `web/microphone.lib.js` |

- **Time.** A sound card's samples come in blocks, late by whatever the system was doing, and without a time. The time of
  a sample is its place in the stream, moved onto the steady clock by the least late blocks of the last second; it follows
  slowly, so jitter isn't heard as gaps, and a sound card whose clock is a little off stays in step. What a device left out
  (more than 0.1 s) is a jump of `frame`. The device's own delay, a few milliseconds and with Bluetooth more, isn't known
  to miniaudio, so the times are late by it.
- **With a camera's pictures**: `video::Frame::time` is on the camera's own clock (Media Foundation's or V4L2's, from the
  first picture on; Android's, which is another one per device). A recorder gives a second `CaptureClock` each picture's
  `time` as its `position` and `captureNow()` when it arrived; then both are on the steady clock. In a browser neither
  comes to C++ for a recording: `MediaRecorder` takes the two streams. The way to the microphone's is a number,
  `SoundCapture::State::stream`, of its `MediaStream` in `$imluiSoundStreams` (audio's `web/streams.lib.js`).
- **The recording feature doesn't know this one**: audio has the way between them. `imlui.features.audio.capture`: `SoundCapture` (a
  microphone being turned on, `state()`, `listen(channels)`), `SoundFeed` (its `SoundBlock`s) and `soundCapturer()`, null in a
  program without this feature; `imlui.features.audio.capture_clock`: `captureNow()`, the clock sound is timed on
  (`steady_clock`), and `CaptureClock`: the time of a sample from how many came and when.
- **miniaudio.cpp** has everything done on one thread of its own (listing, opening and closing block, a Bluetooth headset for
  seconds), and the list read again every two seconds while someone wants it. A device is opened in its own format.
  miniaudio reports a loss as `stopped`; Android's goes over to another microphone by itself (`rerouted`), which counts as
  a loss too, so that nobody records with another one than was asked for. Its error for an id that is gone is a general
  one: the list, read again, tells the two apart.
- **Android** has no list in AAudio, and miniaudio tries by turning the input on: Java is asked instead
  (`AudioManager.getDevices`). The number of a device is a new one each time it is plugged in; the id is made of its kind,
  name and address. The input preset is the camcorder's. With OpenSL ES (before Android 8.1) an id isn't followed: it is
  the default one.
- **A browser**: miniaudio's own way knows one microphone and reports no error, so imlui has its own: an `AudioContext`
  for each, whose worklet posts 512 frames at a time to the page's thread. The worklet is a script from a `blob:` address,
  which a page's Content-Security-Policy has to allow (`script-src blob:`).
- **No test reaches a real microphone**: the platform's come with a window alone (`usePlatformMicrophones()`), a UI test in one calls
  `native.microphoneNone()` first, and neither replaces a backend the program chose (`setMicrophoneBackend()`); the tests' are made up
  (`imlui.testing.fake_microphone`, for apps behind [`MadeUpMicrophones`](ui-tests.md#made-up-cameras-and-microphones)), and
  `miniaudio.cpp` runs on miniaudio's null device (`nullMicrophones()`).

### Camera feature (`src/imlui/features/camera/`, target `imlui::feature_camera`)

Linked only by a program that names `camera` in its `FEATURES`, with `video` (and so `audio`). The element asks for a
camera, a service turns it on once for all that want it, a platform's `Backend` runs it, and its frames go the video
feature's way: `FrameQueue` with `dropOldest`, `FramePresenter`, the shader or the CPU.

| Module | Purpose |
|---|---|
| `imlui.features.camera.backend` | What a platform implements: `Backend` (`unsupported`, `watch(found)`, `open(Device, Wish)` → `Stream`, `shutdown`) and `Stream` (`state()`: `Asking`, `Starting`, `Running` with the size and rate, or `Failed` with a `Failure`, and which `device` it turned out to be; `present(maxTextureSize)` → a `MovingPicture`; `capture()` → a copy of the picture shown as a `ShownPicture`, or why there is none; `control(Controls)`: its zoom, light and focus; `takeStill(flash, taken)`: a photo of the camera's own, a `Still` (a file's bytes and when it was exposed), from any thread, or never once the stream is gone; its destructor turns the camera off without waiting). `Abilities` and `Exposure`, in the state: what this camera can do, whether it is too dark, whether it is used to its light. `Device` (`id`, `name`, `Facing`, `Format`s), `Wish` (0: any), `Problem` (`Busy`, `Unplugged`, `Denied`, `Failed`) |
| `imlui.features.camera.formats` | `chooseFormat(formats, wish)`, `chooseDevice(devices, "front")`, `keepDevice` (the same while one is on), `listed(formats)`: sorted, each once |
| `imlui.features.camera.frame_stream` | `FrameStream`: a `Stream` for frames in memory, and its `FrameSink`, where a thread puts them (`opened`, `frame`, `failed`) |
| `imlui.features.camera.driver_backend` | `driverBackend(Driver)`: a `Backend` made of a system's calls that block: a `Driver` lists the cameras and waits for a change, a `Reader` opens one and reads it, each on a thread of its own |
| `imlui.features.camera.callback_context` | `CallbackContext`: what a system's callbacks get in place of an object's address when they may still come after they were taken back; `CallbackContext::use<T>(context, note)` finds the object, or nothing once it is gone. Android's alone so far |
| `imlui.features.camera.raw_picture` | `frameOf(RawPicture)`: a camera's bytes (NV12, I420, YV12, YUY2, RGBA, Motion JPEG) as a `Frame`, or why they are none: every size is checked against the bytes there are |
| `imlui.features.camera.phone_camera` | What a phone's camera says, in the feature's terms, with nothing of Android's: `pictureTurn(sensor, display, facing)`, `phoneFormats` and `rangeFor` (sizes, their shortest times and the ranges of rates), `nameByFacing`, and `frameOf(SampledPicture)`: planes with any step from sample to sample (Android's YUV_420_888) as a `Frame`; `zoomedArea` and `focusArea` on the sensor, `stillSize`: which of its photos goes with a stream, and `LightWatch` and `FlashWatch`: when a light that went on has settled, and when a flash is worked out |
| `imlui.features.camera.still_picture` | `stillPicture(still, shape)`: a photo the camera took itself as a `Picture` that shows what the stream showed: its middle in those proportions, mirrored, zoomed |
| `imlui.features.camera.motion_jpeg` | `decodeMotionJpeg`: a webcam's JPEG, which leaves out its Huffman tables |
| `imlui.features.camera.cameras` | The service: `setBackend`, `devices()`, `devicesVersion()`, `setForeground`, and `CameraUse`, a hold on a camera, which is on while there is one |
| `imlui.features.camera.permission` | `permission()`: the app's one question for the `camera` permission (`imlui.app.permission_question`, the microphone's too), asked by itself, once |
| `imlui.features.camera.camera` | The `Camera` element |
| `imlui.features.camera.recording` | What a camera has to do with a recording, in declarations alone: `RecordingPlan` (path, quality, sound, `finished`), `Recording` (`end(EndedBy, message)`, `going`, `time`), `RecordedVideo`, and `FrameTap`, which takes a camera's frames |
| `imlui.features.camera.frame_receiver` | What the camera needs to know of an app that listens, all a preview carries of it: `FrameReceiver` (`follow`, `leave`), a `Camera`'s `frameListener`, and the `PictureTap` it gives, a `FrameTap` that says when a picture is due and how small |
| `imlui.features.camera.frame_listener` | `FrameListener` and `CameraFrame`, for an app's own C++ ([Extending](extending.md#reading-a-cameras-pictures-in-your-own-c)). Imported by the app alone, so linked only then |
| `imlui.features.camera.upright_picture` | `makeUpright(frame, longestSide, color, out, scratch)`: a frame turned, made smaller, as grey from 0 to 255 and RGBA. The listener's alone |
| `imlui.features.camera.lua_functions` | `native.cameraDevices`, `cameraVersion`, and `cameraNone` for the UI tests' watch mode |
| `imlui.features.camera.linked` | The entry, `imlui::camera::linkedFeature` |
| `imlui.features.camera.backends.gui` | The [part for a window](#optional-features): the platform's `Backend` (`platformBackend()`), set when the window opens and taken back when it is gone. `backends/gui/sdl.cpp` for Windows and Linux, `android.cpp`, `web.cpp` for a browser, `other.cpp` ("isn't supported on this platform yet") for the rest |

- **On only while seen.** A `Camera` ticks; one that wasn't rendered on screen for two ticks lets go of its `CameraUse`, and so do one
  that isn't `active`, a dropped one, and all of them in the background (`LinkedFeature::foreground`). A minimized window has only ticks, for which the
  element asks until its camera is off; a camera is taken only after a frame showed the element. The last use gone, the stream is destroyed.
- **Turning off never waits.** The stream's queue is closed and its thread told to stop; what it still gives goes nowhere, and a later
  frame joins it (`camera.threads`). A camera turned on again meanwhile waits, in its own thread, until the one before let go
  of the device, so a device is open once. `shutdown` (the window's end) waits a second at most and leaves a thread
  that hangs in the system to the process's end, with a warning.
- **One picture for all.** Uses of one device share its stream; `CameraUse::present` takes a picture once a frame of
  ImGui's. The longest use's wish is the format's; another wish that means the same format changes nothing.
- **A photo** is the video feature's [picture taken](#video-feature-srcimluifeaturesvideo-target-imluifeature_video): `Camera::capture`
  copies the stored picture at once on the main thread (`FrameStream` from its presenter, with the frame's own turn; a browser's
  `Stream` from its texture, as `Video` there), so `fillMode` has no part in it. `makePicture` converts, turns and then
  mirrors it on the pool. A camera that is `Running` may not have been drawn yet (`onStatusChanged` comes before the frame's
  rendering): the photo then is of the newest frame in the queue (`FrameQueue::newest`), or in a browser of the texture made for it.
- **Zoom is the camera's own times a crop.** `SharedCamera::steer` asks the camera for the least zoom any of its uses wants, within what
  it can, and each use shows the middle of that, `CameraUse::crop()` times larger: 1 for a phone with one `Camera` on it, all of
  the zoom for a webcam, whose `Abilities` say 1 to 1 and which gets `mostCrop` (4) instead. The crop is at the picture's middle, so it is the same before
  and after a turn or a mirroring, and each place applies it to what it has: `drawMovingPicture` (`PicturePlace::zoom`), `makePicture`
  (`ShownPicture::zoom`), the recorder (`Recording::setZoom`, told each tick by the session). None starts the stream again. A phone's
  zoom arrives a few frames after it was asked for, in the preview, the photo and the recording alike.
- **`focusAt`** is told to a camera that focuses or measures the light at a point (`Abilities::focus`, `meter`), and the backend does what the camera can. It undoes what the drawing did (`pointInPicture`: the fill mode, the mirroring, the crop), and `FrameStream` turns the point to the stored
  picture (`inStored`), as the camera's sensor lies. The backend gets 0 to 1 across what the camera sees with its own zoom. The service ends it after
  `focusStays`.
- **`exposure`** is the longest use's, clamped to the camera's range (`SharedCamera::steer`); a backend takes the nearest of its steps. Nothing is
  done to the pixels, so the preview, a photo and a recording have it by themselves.
- **A flash is the light, on for a photo.** `capture { flash }` holds the light on in the element (`LitPhoto`), waits until the frame shown says
  `Exposure::lit`, 3 s at most, takes the photo as any other and lets go. `Exposure` comes with
  each frame through `FrameSink`, as the light's change is seen in the frames that follow it.
- **A photo of the camera's own** (`photoResolution = "full"`) is `Wish::stills`: part of what a camera is opened with, as a second output can't be
  added to a running session without a break in its pictures; without the wish the session has the pictures' output alone. So for a `Device` with `stills` a change of it opens the camera again.
  `Abilities::stills` says what became of it; without it `capture()` takes the picture shown. A camera whose `Device` has no `stills` (a webcam, a browser's) is opened and photographed as if the prop weren't there. With it, `Camera::takeOwnPhoto` asks for a file (`Stream::takeStill`), and
  `stillPicture` makes the `Picture` on the pool, from the shape, mirroring and crop of when it was asked for. Of the file only the pixels are kept, so the phone's own metadata ends there. The element keeps the promises (`OwnPhoto`) to reject
  them when its camera goes; the file of one that went is dropped with the stream.
- **A recording is another feature's** ([Recording](#recording-feature-srcimluifeaturesrecording-target-imluifeature_recording)),
  which this one doesn't know. What it has for it, and what every preview carries, is little: `Stream::tappable`/`tap` (a
  `FrameSink` gives each frame to its `FrameTap`s) and `Stream::cannotRecord`/`record` (for a stream that records itself),
  `CameraUse::stream`/`endWithStream`, the list of a stream's recordings, which `SharedCamera::closeStream` ends before
  the stream goes, and the element's `leaving(why, message)`, called when its camera goes off or becomes another.
- **An app's own C++ gets the pictures** by a `FrameListener`, the value of `Camera`'s `frameListener`. In each tick the element
  gives its stream a tap of the listener's (`Stream::listen`), beside a recording's if there is one, and lets go of it when
  the stream is another. The tap decides on the camera's thread whether a picture is due; only then it is copied, once,
  turned and made smaller on the way, into a place for one from which the listener's thread takes it. A copy is needed
  in any case, as the camera's memory is good during `FrameTap::frame` alone. The end of a stream is noticed by its taps being destroyed
  (`~FrameStream`), so also in the background, where nothing ticks. The thread is the listener's own and not the pool's, whose
  threads an app's long jobs may all have.
- **What fails.** `Busy` and `Unplugged` are tried again every 2 s, all of them when the list of cameras changes. A camera
  that gives no picture for 10 s after it was turned on is an error.
- **Windows and Linux: SDL's drivers without SDL's camera subsystem.** `external/imlui_sdl_camera.c` includes SDL's
  `SDL_camera_mediafoundation.c` or `SDL_camera_v4l2.c`, unchanged, with a small core of imlui's in place of
  `SDL_camera.c`: it hands the driver's own picture to the reader's thread, without a copy or a conversion, and tells why
  something failed. SDL itself is built without cameras, so other programs have nothing of it, and without YUV: of what
  the drivers call, nothing may make, measure or convert a YUV surface (`frame_for`, `enough_room`); Motion JPEG and the
  colors are imlui's too. It leans on SDL's internals (`SDL_syscamera.h`): *look at that file again with every new SDL*.
  SDL's drivers don't tell of cameras plugged in here, so `sdl.cpp` listens itself: `CM_Register_Notification` on
  Windows, inotify on `/dev` on Linux.
- **In a browser** (`backends/gui/web.cpp`, `web/camera.lib.js`) `getUserMedia`'s stream plays in a `<video>` nobody sees,
  whose pictures go into a WebGL texture by the video feature's own code (`imluiVideo.picture`, [above](#video-feature-srcimluifeaturesvideo-target-imluifeature_video)):
  a `Stream` of its own, no `FrameStream`, no thread and no pixel in the app. Everything comes by events, which ask for a
  frame (`imlui_web_camera_changed`); the state is read in the next tick.
  - *The list.* Until its user allowed a camera a browser lists one without a name or an id. It is "Camera 1", id
    `"default"`, a word `Camera`'s `device` takes for the first one afterwards too. Allowed, it turns out to be one with an id: were
    the list told alone, the element would see its camera gone and open another, and the user might be asked again. So no
    list is told while a camera is being opened, and the new one comes in the same event with `Stream::State::device`, by
    which the service renames the camera that is on (`SharedCamera::identify`). `"front"` and `"back"` share the unnamed one;
    `keepDevice` parts them once it is known where they look. Before that the wish for one goes along in the opened
    `Device`'s `facing`, as `facingMode`.
  - *What is asked for* is `ideal` (size, rate, `facingMode`), so no wish keeps a camera from opening; but the id is `exact`: as
    one wish among others the browser could weigh it against the size and open another camera. There are no `formats`, so
    each other `resolution` or `frameRate` opens it again.
  - *The permission* is the browser's: `imlui.app.permissions` says "granted" there. `Asking` unless
    `navigator.permissions` says it is granted; where that says denied, nothing is asked for at all. A change of it lists the cameras
    again, which has a denied `Camera` try once more.
  - *An app's `frameListener`* has no frame to be given: `present` asks each tap whether one is due, has the `<video>` drawn into a small
    `OffscreenCanvas` (2D, `willReadFrequently`) at the size the listener gets, and reads that into the heap as an RGBA `Frame`; the
    rest is the same code. Not as a photo is read (the whole texture by `readPixels`), as that is the full size each time.
  - *A track that ended* was unplugged, unless the camera is still listed and the permission gone: then it was taken back
    (`Denied`, not tried again by the clock).
  - *Zoom, light, focus, brightness* are `applyConstraints` on the track, as far as `getCapabilities` has them; the browser is asked for no more than it
    gives by itself (`zoom` in `getUserMedia` would turn its question into one for moving the camera too). Each call
    replaces the one before, so all of them go in one set, the last alone while one is under way. Nothing tells when a
    camera is used to its light: a second counts as that. `exposureCompensation` is in EV there too. `pointsOfInterest` is no
    capability: Chrome on Android sets the regions of the focus, the light and the white together where the camera has any, and doesn't say which. So
    `Abilities::meter` is true for a camera that focuses on a point, and for one that knows where it looks (`facingMode`), as only a phone's does.
  - *A page nobody sees* renders no frames, so nothing would tick a camera off: `visibilitychange` calls the service's
    `setForeground` itself. A question the browser still shows can't be taken back; allowed after nobody waits for it
    any more, the camera's tracks are stopped at once.
- **Android: the NDK's camera API** (`ACameraManager`, a capture session, `AImageReader`), as a `Driver`: opening and
  closing a camera blocks for up to a second. The NDK's callbacks come on the system's threads and leave a note for the
  reader's. The only Java is `Display.getRotation()`, asked for each picture, as the NDK doesn't tell it; with the sensor's
  orientation it gives `Frame::rotation`, so a picture taken as the phone is turned has its own turn. The front camera's
  turn counts the other way round; the element mirrors the upright picture. Colors are BT.601 in full range, what this
  format means on Android. Most phones give NV21 (V before U), whose chroma is sorted into NV12 on the reader's thread;
  I420 and NV12 are taken as they are. `onDisconnected` doesn't say why: a camera that is still listed was taken by another
  app (`Busy`), otherwise it is `Unplugged`. One that was taken isn't opened again while the other app has it, since
  Android would take it back for this one, unless Android says that the apps' priorities changed. Nothing tells that
  the camera service is there again after it ended: a list with a camera that couldn't be asked about is read again after
  2 s.
  - *Callbacks that come late.* Turning a camera off makes it available again, which Android tells on a thread of its own, one for the
    process. `ACameraManager_unregisterExtendedAvailabilityCallback` doesn't wait for what is on its way there: not at all on Android 10,
    5 ms at most from 11 on. So an app that ended with its camera on, whose `Manager` was destroyed right after the camera, aborted now and
    then ("pthread_mutex_lock called on a destroyed mutex" on `C2N-mgr-looper`). As nothing tells when the last callback has come,
    the manager's callbacks get a `CallbackContext`, a number that is never given twice, and find nothing once the `Manager` is gone; its
    destructor waits for one that is running. The table of those that live is the one thing kept until the process ends. The images'
    callbacks have one too: `AImageReader_delete` leaves the last reference, and the end of its thread, to whoever has it on
    Android 10. The camera's and its session's need none: `ACameraDevice_close` ends their thread and waits for it.
  - *Zoom, light, focus, brightness* change the repeating request of the running session, on the reader's thread between two pictures. Zoom is
    `CONTROL_ZOOM_RATIO` where the camera has a range for it (Android 11 and later: below 1 with a wide lens), else
    `SCALER_CROP_REGION`. The light is `FLASH_MODE_TORCH`. `focusAt` is one request with the focus's trigger, in `AF_MODE_AUTO`, with
    regions for the focus and, where there are some, the exposure; back to the continuous mode afterwards. A camera with regions for the exposure alone
    gets those and no trigger. `exposure` is `CONTROL_AE_EXPOSURE_COMPENSATION`, a count of the camera's steps. With a zoom by the ratio
    regions are told in the zoomed picture's coordinates, with a crop in the sensor's. The results' `AE_STATE` says when it is dark
    (`FLASH_REQUIRED`) and, with the light on, when the exposure has settled.
  - *A photo of its own* is a JPEG from a second `AImageReader`: a still in YUV beside the preview isn't promised by simpler cameras, a JPEG is.
    The largest that `stillSize` allows; a session that Android refuses with it is made again without. The request is `TEMPLATE_STILL_CAPTURE` with the
    preview's zoom, focus, regions and exposure, and `JPEG_ORIENTATION`: Android turns the picture or notes the turn in its EXIF data, which
    the decoder follows. For a flash the preview's mode becomes `ON_ALWAYS_FLASH`, one request triggers the precapture, `FlashWatch` waits until `AE_STATE` was
    `PRECAPTURE` and is something else (3 s at most; half a second for a camera that never says it), then the photo is taken and the mode is as before. One photo at
    a time, the others wait. Sizes that need the sensor's own full mode (`SENSOR_PIXEL_MODE`, 48 megapixels and more) aren't used.
- **For another platform**: a unit next to `sdl.cpp` with `platformBackend()`, chosen in the feature's `CMakeLists.txt`.
  Where the system's calls block, a `Driver`; where there are callbacks alone, a `Backend` that gives `FrameStream`s and
  feeds their sinks; where the picture is a texture already (a browser), a `Stream` of its own.
- **No test reaches a real camera**: `SdlCamera.*` runs the glue and SDL's own driver, from the list to the frame, on a
  made-up device (`tests/features/camera/made_up_device.c`, in place of the calls that make one); the
  platform's `Backend` comes with a window alone (`usePlatformBackend()`), a UI test in one calls `native.cameraNone()` first, and
  `IMLUI_CAMERA=none` shuts it out of any program. None of them replaces a backend the program chose (`setBackend()`): the
  tests' made-up cameras (`imlui.testing.fake_camera`, for apps behind
  [`MadeUpCameras`](ui-tests.md#made-up-cameras-and-microphones)).

### Recording feature (`src/imlui/features/recording/`, target `imlui::feature_recording`)

Linked only by a program that names `recording` in its `FEATURES`, with `camera` (and so `video` and `audio`). It has no
files and no Lua names of its own: its `registerTypes`, which runs after the camera feature's, registers `RecordingCamera`,
derived from `camera::Camera`, as `Camera`. So the element, its editor definitions and `RecordedVideo` have `record()` only
in a program with the feature; in one without it the camera's Lua part gives a `Camera` the two methods as the "isn't
linked" error.

| Module | Purpose |
|---|---|
| `imlui.features.recording.recording_camera` | `RecordingCamera`: `record`, `stopRecording`, `recording`, `recordedTime`, and what they take and give in Lua |
| `imlui.features.recording.session` | `RecordingSession`: one from the element's `record()` to its future: waits for the microphone, and for a camera that went off while the user was asked. `cannotRecord(use)` |
| `imlui.features.recording.recorder` | `startRecording`: a `Recording` of frames in memory, on a thread of its own, and the `FrameTap` that takes them. `waitForRecordings`, `shutdownRecordings`, `setEncoderMaker` and `setFreeSpace` (tests; an app's have [`RecordingTrouble`](ui-tests.md#recordings-that-fail) over them) |
| `imlui.features.recording.sound_track` | `SoundTrack`: sound without a gap made of blocks with times |
| `imlui.features.recording.nv12` | `zoomedNv12`: the middle of one, at the whole one's size. `toNv12(frame, mirrored)`: a frame as an encoder takes it, NV12 at an even size in the colors a player expects of a file (`encodedColor`: BT.601, from 720 rows on BT.709, limited range), without RGB in between |
| `imlui.features.recording.bit_rates` | `bitRates(quality, width, height, frameRate)` |
| `imlui.features.recording.encoder` | `Encoder`: what writes the file, for a platform to implement: `open(EncoderPlan)`, `picture`, `sound`, `finish(duration)`, `rescue()`, `onGpu()`, `full()` |
| `imlui.features.recording.platform_encoder` | `platformEncoder({ gpu, breaksAt })`: the system's, or why there is none: `platform/windows_encoder.cpp` (Media Foundation's sink writer), `android_encoder.cpp` (the NDK's codecs and muxer), `linux_encoder.cpp` (the system's FFmpeg), `other_encoder.cpp` ("isn't supported on this platform yet") |
| `imlui.features.recording.codec_input` | `fillCodecInput(frame, layout, buffer)`: an NV12 picture into an Android encoder's buffer, in the layout the codec says it has (the video feature's `codecPicture`). Tested on every machine |
| `imlui.features.recording.whole_mp4` | `isWholeMp4(size, read)`: whether a written file is all there, by its outermost boxes, for a muxer that doesn't say that a write failed. `lengthOfMp4(file)`: how long a whole one is, by its index |
| `imlui.features.recording.linked` | The entry, `imlui::recording::linkedFeature` |
| `imlui.features.recording.backends.gui` | On the web alone: the browser's recordings, with `web/recording.lib.js`; `use()` sets the camera's `StreamRecorder` |

- **Two ways to have a `Recording`**, by what the camera's `Stream` says (`tappable()`).
  - *Frames in memory* (`FrameStream`): the recorder. The camera's thread copies each frame as NV12,
    mirrored and zoomed if it is to be, into a queue of six, and goes on; a frame that finds it full is left out. The recording's
    thread takes them from there, reads the microphone's blocks and gives both to the `Encoder`, which may take as long as
    it likes. The clock is the steady one: a `CaptureClock` of the recording's own puts the camera's times on it, and
    sound has its own already. The first picture after `open()` is 0, and one that comes
    less than a millisecond after the one before, or not after it at all, is left out. Sound is one unbroken track: a gap of more than
    50 ms is silence, a drift of a sound card's clock is a sample more or less in a block, and it is never more than half
    a second away from the pictures, so that an encoder that holds one stream back for the other isn't stuck.
  - *A stream that records itself* (a browser's, whose frames never are in C++): its `Stream` has `cannotRecord()` and
    `record(plan)` of its own and returns its own `Recording`; no recorder and no `Encoder`. It keeps `RecordingPlan`'s
    promises: `finished` once with a file or a message, nothing left after `cancelled`. A browser program has no
    recorder in it (`session.cppm`).
- **Sound** comes from whoever captures it (`imlui.features.audio.capture`): the
  [microphone feature](#microphone-feature-srcimluifeaturesmicrophone-target-imluifeature_microphone), if the program links
  it; without it a recording that asks for sound fails and names the feature.
- **It ends once**, by whoever says so first (`EndedBy`): the element (stopped, off, another device), the camera service
  (another format, a failure, the background), the recorder (another size, the sound's end). What waited is still written,
  then `finish()`, and `<path>.partial` gets its name. The feature's
  `foreground` hook turns the cameras off and waits 2 s for files to be finished, as Android may stop the app afterwards;
  its `shutdown` waits 5 s.
- **An encoder that fails** (`picture`, `sound` or `finish` gives an error) ends the recording as `EndedBy::Failed`, also one that
  was stopped and only then failed. `rescue()` closes the file with what reached it; the recorder reads the file's boxes and its length
  (`lengthOfMp4`), so a file that isn't whole is never left: then it is removed and the future fails with both reasons.
  - *Another encoder can't go on with the file*: an MP4's index has the parameters (SPS, PPS) of one, which the muxers get as the file
    begins, and a file with another's between its pictures is left to each player. So there is no switch in the middle, nor a second file.
  - *In the first second* the GPU's (`onGpu()`) is replaced: `platformEncoder({ gpu = false })` makes the file anew, and the next picture
    is its 0, as if opening had taken longer. The last half second of sound is kept for that.
  - *A full disk* leaves no room for the index, which comes last. So the recorder looks at the free space once a second and ends the
    recording while there are 16 MB, 5 kB for each second recorded (the index) and two seconds of the bit rate left. When others fill
    the disk faster than that, there is no file, and the message says so.
  - *An encoder that hangs* instead of failing isn't covered: the recording waits for it (Android's is given up after 8 s).
- **Media Foundation**: `MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS` has it take the GPU's encoder; what that refuses is
  opened again in software. No B pictures: with them Windows' software encoder has the first picture start a frame late,
  and the file doesn't say so. The turn is the video track's matrix (`MF_MT_VIDEO_ROTATION`), so no pixel is turned. After an
  encoder's error the sink writer refuses every call, `Finalize()` too, but not the MP4 media sink behind it, which is asked for when the
  writer opens (`MF_SINK_WRITER_MEDIASINK`): `rescue()` has it finish by itself (`IMFFinalizableMediaSink`).
- **Android** (`AMediaCodec`, `AMediaMuxer`; no Java), all on the recording's thread.
  - *The encoder* is the device's (`createEncoderByType`), then Android's own in software; each is asked for interleaved
    chroma, for planes, then for what it chooses itself ("flexible"). The first that takes the size and says how its
    buffer lies (`getInputFormat`: stride, slice height) is used. None takes it: an error; the size is never changed.
  - *The muxer* starts once both encoders told their formats; what one gave before waits in memory, half a second of it
    at most, as the recorder keeps the two together. An empty last sample says how long the last picture is seen; Android 10's
    muxer ignores it and repeats the step before. `rescue()` ends the file so too, without asking the encoders again: Android may take a
    codec away at any time for another app.
  - *Sound* is encoded by Android's own AAC encoder, whose first two packets only prime a decoder. Neither it nor the muxer
    says so, and all the sound would be 43 ms late: they are left out, and the others' times are counted.
  - *A full disk*: Android 10's muxer doesn't check its writes, so the file's boxes are looked at in the end.
  - *4 GB* is where the muxer stops writing (32-bit offsets, and the NDK can't ask for others). `Encoder::full()` says so before,
    and the recorder ends the recording with its file.
  - *In the background* the file took 0.3 s on an idle emulator, camera included. Where it takes longer than the hook's 2 s, the thread
    goes on for as long as Android lets the app run: 21 s later on an emulator starved of the processor, whole.
- **Linux' encoder** (`platform/linux_encoder.cpp`): the system's FFmpeg, by the loader and the table of offsets of the
  [video feature](#video-feature-srcimluifeaturesvideo-target-imluifeature_video)'s decoder, with three more offsets of its
  own. `platformEncoder()` loads it, on the main thread at the first `record()`, so that the call can say at once what is
  missing. Most of what an encoder is told goes through FFmpeg's options and `AVCodecParameters`, not through offsets.
  - **The ways, in order**: `h264_vaapi` on each `/dev/dri/renderD*` the user may open, `h264_nvenc`, `libx264`
    (`veryfast`, up to 8 threads), `libopenh264` (which takes I420, so U and V are parted for it). The first three get the
    recorder's NV12 as it is, VA-API's copied to the GPU. A driver that has VA-API's low-power entry alone is asked for
    that. Not `h264_qsv` (an Intel GPU has VA-API), nor `h264_vulkan`, nor `h264_v4l2m2m`.
  - **A GPU's encoder is proven before the recording begins**: it encodes three black pictures at the recording's size, all
    of which must come out, the first a key frame, and starts again. A test has it fail through
    `imlui.features.video.linux_gpu`. One that fails later: `rescue()` writes what the encoders that still work hold, has the last picture
    stand while there is sound, and the trailer.
  - **Times** are in 1/90000 s, without B pictures, as on Windows. The last packet of the pictures is held back until its
    duration is known. AAC's first packet, which only primes the decoder, is before 0: the file's edit list leaves it out.
  - **The turn** is the display matrix, side data of the stream, which the MP4 has in its video track.
  - **The index is at the file's end** (no `faststart`), as Media Foundation writes it: FFmpeg would write the whole file
    a second time to put it first, while the app may be closing. Players of files don't mind; a server's should have it
    first.
- **Where a new platform's goes.**
  - *With frames in memory* (as Windows, Android and Linux have them): a unit in this feature's `platform/` with `platformEncoder()`, chosen in its
    `CMakeLists.txt`, with the libraries it links there. It says at once, without opening anything, when there is none;
    `open()` writes to the path it gets (which doesn't end in `.mp4`), at the plan's size, bit rates and `rotation`, 48 kHz
    sound with one or two channels; a picture's `time` is to come out as it is, beginning at 0, the last seen until
    `finish(duration)`; `full()` where a file can't get larger; `rescue()` after an error, with a file that is
    whole up to there, and `onGpu()`; `breaksAt` breaks it for the tests; what fails says why in words for the user. Its tests are there: `By/PlatformEncoderTest.*`
    reads its files again with the video feature's decoder.
- **The web**: the browser's `Stream` asks `camera::streamRecorder()`, which this feature's `backends/gui.cppm` sets with the
  window (`setStreamRecorder`), so a page that only shows a camera has nothing of it. `web/recording.lib.js` gives
  `MediaRecorder` the camera's `MediaStream` (`$imluiCamera`) and the microphone's.
  - *The type*: the first that `isTypeSupported` takes of `video/mp4;codecs="avc1,mp4a.40.2"`, `video/webm;codecs="vp9,opus"` and
    `"vp8,opus"` (without sound the first codec alone). `avc1` without a profile is Constrained Baseline in Chrome, which
    every H.264 encoder has; High would be a little better for its size, and fail where the encoder has none.
  - *Mirrored or zoomed*: a canvas that isn't in the page gets each picture flipped, or its middle (`requestVideoFrameCallback`), and its `captureStream()` is
    recorded. That is a draw and a copy back from the GPU for each picture, on the page's thread; encoded it is once either way.
    While the page is seen it has the camera's rate; hidden, the recording has ended. A recorder's track can't be exchanged while it runs, so the
    canvas is there from the start unless the camera zooms by itself, whose stream is zoomed already.
  - *Memory*: `start(1000)` hands over pieces, `Blob`s, which the browser keeps outside the page's heap and moves to its disk; the file is a `Blob` made of
    them, without a copy. Chrome gives an MP4's piece only every hundred pictures (a fragment, from one key picture to the next). The
    last byte is read before the download, as a `Blob` that didn't fit fails only then.
  - *The length*: Chrome's MP4 has it in its header. A WebM written in pieces doesn't (in one piece Chrome's would, at the cost of all of it in the page's
    process); imlui doesn't write into the file. `duration` is what a muted `<video>` finds in the file, else the clock's.
  - *An error of `MediaRecorder`'s* ends it as `Failed`: the pieces until then, which come before its `stop`, are the file, unless there are none or a
    `<video>` finds no picture in it.
  - *The ends*: the element's and the service's come through `Recording::end()`. A camera's track that ended stops the recorder by itself, before
    the app knows why: the file waits up to a second for the reason. The microphone's failure is looked for in `going()`; `resize` of the camera's
    `<video>` is `Changed`. After `use(false)` what isn't finished still becomes a download.

### Gallery feature (`src/imlui/features/gallery/`, target `imlui::feature_gallery`)

Linked only by a program that names `gallery` in its `FEATURES`. It depends on no other feature: a `Picture` is, to its Lua part,
a userdata with `encode()`, and a recording a table with a `path`.

| Module | Purpose |
|---|---|
| `imlui.features.gallery` | `saveToGallery(NewItem, Source)`: the future, on the background runner: a file read 1 MiB at a time or the bytes of a picture, into the platform's `ItemWriter`; progress, cancelling, removing a moved file. `kindOf(name)`. `setInjected`, `injectedItems` (UI tests) |
| `imlui.features.gallery.platform` | What a platform implements: `makeItem(NewItem)`, an `ItemWriter` (`write`, `finish`; destroyed before `finish`, nothing is left), and `moveIn(file, item)`, which may decline: `platform/folders.cpp` (Windows, Linux), `android.cpp`, `web.cpp` |
| `imlui.features.gallery.user_folders` | `userFolder(kind)`: Windows' known folders, or `user-dirs.dirs`, read by `xdgUserFolder` (tested on every machine) |
| `imlui.features.gallery.lua_functions` | `native.saveFileToGallery`, `savePictureToGallery` and what checks their arguments; `injectGallery`, `savedToGallery` |
| `imlui.features.gallery.linked` | The entry, `imlui::gallery::linkedFeature` |

- **Folders**: the name is taken first, by an empty file that only one can create (`std::ios::noreplace`), numbered while
  it is taken; the contents go to a hidden `.partial` next to it, which is flushed to the disk (`platform::flushToDisk`) and
  renamed over the empty one. So two apps never get the same name, and a gallery that watches the folder sees no half.
  `move` renames the file itself where the drive is the same, else it is copied and then removed.
- **Android**: MediaStore through `org.imlui.gallery.ImluiGallery`: `insert` with `RELATIVE_PATH` and `IS_PENDING`, `open` (the
  file's descriptor, written from C++), `publish` (no longer pending, and the name Android gave it) or `discard`. The size, the length
  and what a photo (EXIF) or a video says of its date are read by Android itself when it is published: the row's
  `DATE_TAKEN`, which it takes from nobody else (one given with `insert` is dropped). An app that is killed in between
  leaves a pending item that only it sees, and Android removes after a week. imlui's oldest Android is 10 (API 29), so
  there is no way for the ones before it (`WRITE_EXTERNAL_STORAGE`, a media scan).
- **Not built**: a recording written straight into a MediaStore item. The NDK's muxer takes a file descriptor, so it could be; it
  would save the copy, but the recorder checks and renames its file when it is whole, and the two features would have to
  know each other.
- **No test reaches the user's folders**: `IMLUI_GALLERY_DIR` moves them, and the UI test runner gives `injectGallery` a temporary folder for each test (`NewItem::testFolder`).

### The tui feature (`src/imlui/features/tui/`, target `imlui::feature_tui`)

A [backend](#backends) (namespace `imlui::terminal`), on desktops only.

| Module | Contents |
|---|---|
| `imlui.features.tui.cells` | `Cell`, `Rgb`, `Grid` (the terminal's picture; `text()`), `cellWidth` and `cellHeight` (8 x 16 dp) |
| `imlui.features.tui.colors` | `ColorDepth` (16, 256, true color), `colorDepth()` from the environment, `nearestColor`, the color codes, `readableOn` (text never in its background's color) |
| `imlui.features.tui.cell_font` | `useCellFonts`: an `ImFontLoader` whose every glyph is one or two cells wide, for every face |
| `imlui.features.tui.cell_renderer` | `drawCells`: ImGui's draw data into a `Grid` |
| `imlui.features.tui.screen` | `Screen`: the terminal itself (raw mode, size, reading, `present`, given back however the process ends), `encodeFrame` |
| `imlui.features.tui.input` | `InputParser` (the terminal's bytes into events), `TimedInput` (the same on the clock: a lone ESC is the Escape key once 20 ms passed without another byte), `sendToImGui`, `EventQueue` (what was typed in one burst key by key, a long one as a paste) |
| `imlui.features.tui.window` | `TerminalWindow`, the Engine's window; `watchTerminal`, who is asked about its input (`CharacterScreen::watch`) |
| `imlui.features.tui.linked` | The entry, `imlui::terminal::linkedBackend`, with its `characterScreen` for the UI tests |

### Docking feature (`src/imlui/features/docking/`, target `imlui::feature_docking`)

Not in `imlui_core`: linked only by a program that names `docking` in its `FEATURES`. ImGui's docking code is in
every program (`imgui.cpp`).

| Module | Purpose |
|---|---|
| `imlui.features.docking.docking` | The named dock areas (namespace `imlui::docking`): `spaceId` (a dock space's ImGui ID from its name, app-wide), `enabled`, `publish` (a `DockSpace` publishes its name and its layout's areas every frame it renders; a name another DockSpace published on the same frame is refused), `find` (a name published on this frame or the last: its dock node, its layout generation and whether its DockSpace has rendered yet this frame; a node the user merged away falls back to the central one), `nextGeneration`; a layout's places for windows by name (`place`, `placement`), the live `Window`s by `layoutName` or title (`nameWindow`, `forgetWindow`, `namedWindows`), `withdraw` (a destroyed DockSpace's names), `undockClosed` (a dock space's closed windows, before its nodes go), `collectSpaces` (removes the dock spaces no DockSpace has any more) |
| `imlui.features.docking.dock_layout` | `DockLayout`: a DockSpace layout as data (splits, areas with their windows and selected tab, the floating windows), read from Lua leniently (`readDockLayout`, errors collected), read from its text form (`readDockLayoutText`: `imlui.lua.literal`, no code runs; `DockSpace` writes the text), `LuaConvert<DockLayout>` (a table or the text, from Lua) and `DockLayoutText` (pushed as the table) |
| `imlui.features.docking.dock_chrome` | The dock look (namespace `imlui::dock_chrome`): `install` (once per ImGui context: the context hooks below), `hostColors` with `pushHostStyle`/`popHostStyle` (ImGui's own drawing of a dock host made transparent, around `ImGui::DockSpace()`), `gap`, `CellFit` (areas of whole cells for a look that has them), `moveWindow` (a window into another area at the start of the next frame, so that it never floats in between), the end-of-frame pass drawing the skin's panes, tabs, indicators, floating frames and splitter handles, and its geometry for tests (`areaLook` + `AreaLook`, `indicatorRect`, `splitterRect`, `splitterId`, `handleRect`, `drawsTab`) |
| `imlui.features.docking.look` | `DockChrome`, `DockTab`, `DockGap`, `DockLook` (`chrome`, `tab`, `floatingFrame`, `gaps`, which a floating group's frame is given to as well): a skin's dock look |
| `imlui.features.docking.areas` | The areas of a dock tree for the keyboard, on a dock space's ImGui ID: `focusedArea`, `hasFocus`, `shownWindow`, `neighbour`, `following`, `followingTab`, `moveBorder`: what `DockSpace`'s `focusArea`, `selectTab`, `resizeArea` and `moveWindow` do |
| `imlui.features.docking.neutral` | `NeutralDockLook` (panes of the skin's Window surface, its focus ring, scheme roles and the shared tokens), `dockLook()`, `dockLookOf(skin)` |
| `imlui.features.docking.dock_space` | The `DockSpace` element |
| `imlui.features.docking.window_dock` | `makeWindowDock`: a Window's `WindowDock` (`imlui.ui.window_docking`), its docking state and the order checks |
| `imlui.features.docking.looks.fluent` | Fluent's dock look (`FluentDockLook`, target `imlui_feature_docking_look_fluent`): `chrome` (`neutralBackground1` panes with the overlay radius on `neutralBackground3`, which a DockSpace paints under its areas (`dockSpace`), the TabList indicator), `tab` (a `subtle` TabList tab: the subtle fills, the pending indicator, the Semibold selected label, the focus rectangle), `floatingFrame` (`shadow28`), `fluentDockHandleLength`, `fluentDockHandleActiveLength` |
| `imlui.features.docking.looks.terminal` | `TerminalDockLook` (target `imlui_feature_docking_look_terminal`): the tabs' rows and the lines between areas, in characters, with a floating group's border, which the lines join |
| `imlui.features.docking.looks.material` | `MaterialDockLook` (target `imlui_feature_docking_look_material`): Material 3's pane layout |
| `imlui.features.docking.linked` | The entry, `imlui::docking::linkedFeature`: `DockSpace` and the Windows' factory, the kit's dock tabs and floating frame, the files (its Lua part, its definitions file) |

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
| `imlui.tools.lua_tokens` | `tools/lib/` | `tokenize(source)`: a Lua script as tokens, and `stringValue(literal)`; what the two scans below read |
| `imlui.tools.translation_scan` | `tools/lib/` | `translationUses(source)`: the texts a script gives `tr()`; `translatedTexts(source)`: the ones a translation file has |
| `imlui.tools.feature_scan` | `tools/lib/` | `featureNameUses(source, names)`: the first use in a Lua script of each name of a feature the program doesn't link (`FeatureNameUse`: name, line, later uses), from its tokens: not in comments or strings, not another table's field, not a name the script makes its own (the build's check of an app's scripts, [Optional features](features.md#the-build-checks-the-scripts)) |
| `imlui.tools.shader_rules` | `tools/lib/` | `checkPictureSpirv`, `checkDxilPlaces`, `publicNumbers(source)`: what `imlui_shader_pack` [refuses in a shader](development.md#writing-a-shader), and the constants of one that its module gets |
| `imlui.tools.rc` | `tools/lib/` | `runRc(args)`: the `imlui_rc` tool (writes the blob, the generated module and the dependency file; `--list`; `--check-features`: the check of an app's scripts; `--translations`: what its translations lack) |
| `imlui.tools.pack` | `tools/` | `runPack(args)`, `packFiles(mountPoint, files, error)`, `mergeGroups(manifest, error)`: the `imlui_pack` tool |

The tools are built from `tools/` with the same toolchain. `imlui_rc` doesn't link the library, which is embedded with
it: only `imlui_lua` (the Lua wrapper) and `imlui_glob` (the patterns). `imlui_pack` links `imlui_core` for the archive
format, not the library's files, so editing them never rebuilds it or re-packs the `.pak` archives.

### Binary size

Every target imlui builds, its own and the vendored ones, is compiled with a section per function and per variable
(`-ffunction-sections -fdata-sections`, `cmake/ImluiSections.cmake`, included before `external/`). Without them clang
gives each file's ordinary functions one `.text` section on Windows, so a program that used one function of a file
kept the whole file and everything it calls. Outside Debug the linker drops what no code reaches and folds identical
code: with lld-link `/OPT:REF` and `/OPT:SAFEICF`, on Linux `--gc-sections`, and `--icf=safe` too where the program
links with lld (GNU ld, Linux's default, has no folding). Nothing is added on Android, whose toolchain file passes them
itself, with safe folding ([Android](#android)), or under Emscripten, whose wasm-ld keeps only what it reaches by
itself. The link options are a usage requirement of Dear ImGui's target, which every program links, so an app's
executable gets them too, from an installed package as well. The compile flags are a usage requirement too (of `imlui_lua`, like `-ftrapv` and the
sanitizer flags), so every target that links imlui, the app's own included, is compiled with them: a module imported
with other flags than it was built with is built again for the importer (CMake's `<target>@synth` BMIs), and the two
`import std` BMIs that then meet in one program collide ("Disagreement of the location of the 'std' module").

`SAFEICF`, not lld-link's default `ICF`: full folding merges any two identical functions and, once each variable has
a section of its own, any two identical constants, even where the program compares their addresses (a constant used
as a Lua registry key, two C functions that Lua tells apart); safe folding merges only what clang marks as not
address-significant. Measured on `imlui_smoke_host` (`clang-ship`, Windows), from 8.72 MB with one section per file:
8.23 MB with `SAFEICF` (Dear ImGui -233 KB, imlui's core -136 KB, spdlog -81 KB, zstd -20 KB, Lua -15 KB), 8.08 MB
with full `ICF`, 8.73 MB with no folding. The audio feature adds 440 KB to a program that links it, none to one that
doesn't ([Audio feature](#audio-feature-srcimluifeaturesaudio-target-imluifeature_audio)). The other eight
features together add 971 KB (`imlui_smoke_host` with them 8.35 MB, relinked with none 7.35 MB).

Where the work started (December 2026, a small app's `clang-ship` build on Windows, Material only): 10.07 MB, of
which imlui's core 5.35 MB, SDL 1.69 MB, Dear ImGui 0.97 MB, the Material skin and icons 0.79 MB (mostly font and
icon data), Lua 0.35 MB, spdlog with its fmt 0.32 MB. 1.85 MB was `TypeBuilder<T>::property<...>`: each of the 738
element properties instantiated its own functions, about 2.5 KB each (Spacer, 62 lines of source, was 9.7 KB; the
median element 34 KB), which properties as data took to about 215 KB. With that, SDL without its dynamic API and a
section per function, `imlui_smoke_host` went from 11.07 to 8.23 MB (-26%), and relinked with no feature it is
7.35 MB, a third smaller than the start ([changelog](changelog.md)).

How to measure: relink a program with its link command (`ninja -t commands <program>`, the last line) and a map.

- **Windows** (lld-link): `-Xlinker /LLDMAP:<file>` (the size of every input section) and `-Xlinker /MAP:<file>` (the
  library each public symbol came from), joined by address.
- **Linux and Android** (ELF, lld): `-Wl,-Map=<file>` lists every input section with its size and the archive and
  object it came from (GNU ld's `-Map` too, in another layout): sum them per library. `llvm-size -A` gives the output
  sections, `llvm-nm --size-sort -S -C` the largest symbols. Measure the stripped library or executable
  (`llvm-strip --strip-unneeded`, as the APK's is): the symbol table is a quarter to a third of an unstripped one.
- **The web** (wasm-ld): `-Wl,-Map=<file>` the same way, but before `wasm-opt`, which then shrinks the code by about
  a sixth: for the size `wasm-opt` leaves, relink with `--profiling-funcs` and read the function sizes of the
  `.wasm` (they keep their names).

A build folder can hold object files of sources that no longer exist; take the current ones from `build.ninja`.

spdlog, which `imlui.log` wrapped until December 2026, was about 230 KB of every program even after fmt's size mode,
mostly its pattern formatter (a class for each of its flags, built by every sink). imlui's own logger (`imlui.log`, a
fixed line format built with `std::format_to`, `std::FILE*` outputs) took its place: the size probes' core went from
7,074,816 to 6,839,808 bytes (-229.5 KB) and the program with every feature from 8,636,416 to 8,401,920 (-229 KB);
what each feature adds didn't change (within 1.5 KB).

The sizes are checked, so they can't grow unseen: the [size budget](development.md#size-budget) weighs the smallest
app in a ship build with no feature, with each feature alone and with all of them, on Windows, Linux, Android and the
web, and fails when the core or a feature is heavier than `tests/size/budget.cmake` allows. Their sizes, December
2026 (the probes: `probe.cpp` with Material and its icons, made by `imlui_add_app`):

#### Windows

`clang-ship`, the executable (lld-link, the MSVC runtime and standard library as DLLs, no debug information). The
core, `colorpicker` and all twelve measured again with imlui's own text editor and color picker (the core grew by
about 55 KB; `colorpicker` no longer links ImGui's color editor and `InputText`), and the core again with the text
fields' Lua API (+44 KB).

| Probe | Executable |
|---|---|
| core (no feature) | 6.57 MB |
| `notifications` | +174 KB |
| `charts` | +58 KB |
| `audio` | +465 KB |
| `filedialogs` | +102 KB |
| `markdown` | +12 KB |
| `calendar` | +284 KB |
| `colorpicker` | +43 KB |
| `table` | +97 KB |
| `docking` | +203 KB |
| `keyhints` | +78 KB |
| `twemoji` | +638 KB |
| `textshaping` | +428 KB |
| all twelve | 9.02 MB |

#### Linux

`clang-linux-ship`, the executable: stripped (`-s`), libc++ and libc++abi linked in statically (the program needs
glibc and the system's libraries only), GNU ld, SDL with X11 alone (WSL2 with the X11 dev files). gzip as it would
travel in an archive. The core, `colorpicker` and all twelve measured again with imlui's own text editor (its Lua API
included) and color picker.

| Probe | Executable | gzip -9 |
|---|---|---|
| core (no feature) | 6.70 MB | 3.31 MB |
| `notifications` | +96 KB | +42 KB |
| `charts` | +56 KB | +22 KB |
| `audio` | +497 KB | +236 KB |
| `filedialogs` | +92 KB | +43 KB |
| `markdown` | +12 KB | +5 KB |
| `calendar` | +212 KB | +92 KB |
| `colorpicker` | +44 KB | +18 KB |
| `table` | +84 KB | +41 KB |
| `docking` | +164 KB | +66 KB |
| `keyhints` | +64 KB | +29 KB |
| `twemoji` | +640 KB | +633 KB |
| `textshaping` | +449 KB | +202 KB |
| all twelve | 9.03 MB | 4.70 MB |

What the core holds (its link map, relinked with lld): imlui's core 2.52 MB, Dear ImGui 649 KB, SDL 625 KB (X11
and the dummy and offscreen drivers, Vulkan and the GPU API), Material's fonts and icons 656 KB (the embedded data),
libc++ 405 KB and libc++abi 148 KB, Lua 347 KB, zstd 122 KB (its x86-64 decoders twice, with and without BMI2), and
the unwind tables and other linker sections. Unstripped, the executable is 8.48 MB: the symbol table.

The linker matters: on the core (stripped, before the text editor) GNU ld gives 6.59 MB, lld 6.56 MB, lld with
`--icf=safe` 6.42 MB (-179 KB; with every feature -207 KB), lld with full `--icf=all` 6.38 MB.
`cmake/ImluiSections.cmake` adds `--icf=safe` to a program that links with lld (`CMAKE_LINKER_TYPE=LLD`, or a clang
whose default linker is lld). The preset keeps GNU ld: the LLVM release archive's `ld.lld` needs `libxml2.so.2`,
which a newer distribution (Ubuntu 26.04) no longer has.

#### Android

`android-arm64-size` and `android-x86_64-size`: the stripped `libmain.so` (as `ImluiAndroidApk.cmake` stores it in the
APK: `llvm-strip --strip-unneeded`), its gzip (about what a store download carries, as an APK's library is stored
uncompressed so that it can be mapped in place) and the APK, signed with the debug key. The APK is the library plus
about 120 KB: `classes.dex` (SDL's Java and imlui's, 103 KB; the notifications feature adds 3 KB), the manifest, the
icon and the signature. On arm64-v8a the core, `colorpicker` and all twelve measured again with imlui's own text
editor (its Lua API included) and color picker; the x86_64 columns are from before.

| Probe | arm64-v8a `libmain.so` | gzip -9 | APK | x86_64 `libmain.so` | APK |
|---|---|---|---|---|---|
| core (no feature) | 6.01 MB | 3.08 MB | 6.13 MB | 6.18 MB | 6.30 MB |
| `notifications` | +62 KB | +26 KB | +76 KB | +64 KB | +80 KB |
| `charts` | +50 KB | +22 KB | +48 KB | +51 KB | +52 KB |
| `audio` | +449 KB | +229 KB | +448 KB | +501 KB | +500 KB |
| `filedialogs` | +80 KB | +38 KB | +80 KB | +83 KB | +84 KB |
| `markdown` | +11 KB | +6 KB | +8 KB | +13 KB | +12 KB |
| `calendar` | +195 KB | +89 KB | +196 KB | +212 KB | +212 KB |
| `colorpicker` | +39 KB | +19 KB | +36 KB | +96 KB | +96 KB |
| `table` | +83 KB | +41 KB | +84 KB | +87 KB | +88 KB |
| `docking` | +147 KB | +64 KB | +148 KB | +159 KB | +160 KB |
| `keyhints` | +59 KB | +29 KB | +60 KB | +64 KB | +64 KB |
| `twemoji` | +637 KB | +634 KB | +636 KB | +637 KB | +636 KB |
| `textshaping` | +418 KB | +190 KB | +420 KB | +434 KB | +432 KB |
| all twelve | 8.17 MB | 4.43 MB | 8.30 MB | 8.52 MB | 8.65 MB |

What the core holds (arm64-v8a, the library's link map; each library's share counts its unwind entries): imlui's core
2.41 MB, Dear ImGui 603 KB, libc++ 569 KB (static, with libc++abi; 122 KB of it the tables and code `std::format` and
`std::to_chars` print floating-point numbers with), SDL 470 KB (Vulkan's GPU driver 130 KB, video, events, the
Android glue and EGL), Material's fonts and icons 656 KB, Lua 368 KB, zstd 67 KB, stb_image 60 KB. Of the whole, the
unwind tables are 753 KB (`.eh_frame` 559 KB, `.eh_frame_hdr` 86 KB, `.gcc_except_table` 108 KB): exceptions carry
Lua's errors, and `-funwind-tables` gives every function, C ones included, its entry.

What a ship build has there, and why:

- A section per function and per variable, `--gc-sections`, and since December 2026 **safe identical code folding**:
  `--icf=safe`, as Windows' `/OPT:SAFEICF`. It needs `-faddrsig`, the tables that mark what may not be folded, which
  clang (on a Windows host) doesn't write for ELF by default: without it `--icf=safe` folds nothing. Core library
  6.10 → 5.98 MB (-124 KB), with every feature -152 KB; the probes still start on the emulator (API 36). Full folding
  (`--icf=all`) would take 64 KB more, and fold what Lua tells apart by address.
- Stripped (`--strip-unneeded`, in the APK only): the build folder's library keeps its symbol table, 2.5 MB of 8.4.
- libc++ static, hidden inside the library (`--exclude-libs`); `libmain.so` exports `main`, `JNI_OnLoad` and imlui's
  JNI methods only (`android/libmain.map`), so the rest can go. Packed relative relocations (RELR) are the NDK's
  default at API 29.
- Exceptions and RTTI on: Lua's errors are C++ exceptions.
- SDL as on Windows: no dynamic API (Android has none), `SDL_LEAN_AND_MEAN`, and without its copy of stb_image
  (`SDL_DISABLE_STB`, -52 KB: [Third-party code](#third-party-code)). Joystick and gamepad stay (about 47 KB, through
  Dear ImGui's SDL backend), so does SDL's Vulkan GPU driver (130 KB), which the SDL_GPU renderer uses.
- No LTO: ThinLTO (`IMLUI_LTO=ON`) makes it bigger at `-O3`: core library 5.92 → 6.18 MB (+262 KB), every feature
  +325 KB, as it inlines across libraries.

#### The web

`web-size`: `index.wasm` and `index.js` (the page and the icon are the same for every probe), raw and as a
browser downloads them, gzip -9 and brotli -11 (a server compresses them so; resources travel inside the `.wasm`,
embedded as everywhere else, so there is no `.data` file to fetch). The core, `colorpicker` and all twelve measured
again with imlui's own text editor (its Lua API included) and color picker.

| Probe | `.wasm` | `.js` | Together | gzip | brotli |
|---|---|---|---|---|---|
| core (no feature) | 4.67 MB | 180 KB | 4.85 MB | 2.28 MB | 1.87 MB |
| `notifications` | +44 KB | — | +44 KB | +16 KB | +11 KB |
| `charts` | +39 KB | — | +39 KB | +11 KB | +8 KB |
| `audio` | +335 KB | +6 KB | +341 KB | +130 KB | +99 KB |
| `filedialogs` | +61 KB | +2 KB | +62 KB | +26 KB | +21 KB |
| `markdown` | +10 KB | — | +10 KB | +5 KB | +3 KB |
| `calendar` | +167 KB | — | +167 KB | +58 KB | +40 KB |
| `colorpicker` | +31 KB | — | +31 KB | +11 KB | +10 KB |
| `table` | +68 KB | — | +68 KB | +25 KB | +19 KB |
| `docking` | +133 KB | — | +133 KB | +41 KB | +30 KB |
| `keyhints` | +53 KB | — | +53 KB | +18 KB | +14 KB |
| `twemoji` | +638 KB | — | +638 KB | +634 KB | +630 KB |
| `textshaping` | +400 KB | — | +400 KB | +139 KB | +108 KB |
| all twelve | 6.58 MB | 187 KB | 6.76 MB | 3.37 MB | 2.83 MB |

What the core holds (the link map before `wasm-opt`: 5.39 MB, then 4.60 MB): imlui's core 2.42 MB, Dear ImGui 622 KB,
Material's fonts and icons 656 KB, Lua 346 KB, libc++ 297 KB (107 KB of it `std::format`'s floating-point tables,
94 KB locales), SDL 272 KB (video, events, the Emscripten glue; its GPU API 20 KB, unused in a browser, and joystick
and gamepad 41 KB, through Dear ImGui's backend), libc 86 KB, zstd 64 KB, stb_image 53 KB. The JavaScript glue is 179
KB (39 KB brotli), minified but not by Closure.

What a web build has, and why:

- `-O3`, the Release default everywhere, compiling and in the link (Emscripten runs `wasm-opt -O3`). Dead code goes
  at link time (wasm-ld keeps only what it reaches, every function apart) and in `wasm-opt`.
- Native WebAssembly exceptions (`-fwasm-exceptions`), the smallest and fastest kind (JavaScript-based exceptions
  would add a call through JavaScript to every `invoke`). Emscripten links its legacy-proposal libc++ for them.
- No threads, no `pthreads` runtime.
- The file system stays: imlui's JavaScript and pre-JS use `FS` (the pref path, dropped and picked files), and so do
  apps (one may write a script there). `-sFILESYSTEM=0` doesn't link.
- SDL as on Windows (`SDL_LEAN_AND_MEAN`, `SDL_DISABLE_STB`; no dynamic API there).

Measured, not applied (the core; the numbers are what each saves; *Proposals* below):

| Change | `.wasm` | `.js` | brotli, together | Cost |
|---|---|---|---|---|
| `-Oz` compiling and linking | -1.02 MB (-22%) | -0.7 KB | -149 KB (-7.7%); every feature -195 KB | Less inlining: slower code, not measured |
| `-Oz` in the link only (`wasm-opt -Oz`) | -174 KB | -0.7 KB | -7.6 KB | Slower code, not measured |
| `-Os` in the link only | -64 KB | -0.3 KB | -2.3 KB | |
| `-O2` in the link only | -9.7 KB | +10.5 KB | | The glue isn't minified |
| `--closure 1` (the glue through Closure) | — | not measured | | Doesn't build: `imlui.lib.js` calls `matchMedia` without `window.`, which Closure rejects |
| `-sMALLOC=emmalloc` | -7.1 KB | — | -1.1 KB | A simpler allocator, slower with many small blocks |
| `-sENVIRONMENT=web` (no Node or worker glue) | — | -2.6 KB | -0.6 KB | The program no longer loads in Node.js or a worker |

*Proposals* (measured, for the owner to decide): `-Oz` for the web build is the one large saving, 1.02 MB of the
`.wasm` and 149 KB of the download, at a cost in speed this measurement doesn't show; a frame-time comparison in
Chrome would decide it. ThinLTO isn't one on Android (it grows). A Linux ship build with lld saves 179 KB. The
floating-point tables of libc++ (`std::format` with a precision, about 100 KB on every platform with libc++) are
reached by the core's formatting of numbers; SDL_GPU's 20 KB on the web could go if the GPU renderer weren't linked
there (a change to the renderer's code, not a flag).

## Third-party code

Vendored code in `external/` is built as ordinary static libraries, with module scanning turned off. Project code
never includes their headers directly. Only the wrapper modules above do, in their global module fragment.

- The targets are named `imlui_ext_<name>` and reached through the aliases `ext::lua`, `ext::imgui`, `ext::sdl3`,
  `ext::stb_image`, `ext::zstd`, `ext::zstd_compress` and `ext::gtest_main`, so they don't clash with an app's own
  copies when imlui is a subproject.
- SDL3 is the exception: it keeps its upstream names (`SDL3-static`, `SDL3_Headers`, the aliases `SDL3::SDL3`,
  `SDL3::SDL3-static`, `SDL3::Headers`).
- When the parent project already has `SDL3::SDL3` or `GTest::gtest_main`, imlui uses those (`imlui_ext_<name>`
  becomes an INTERFACE target over the app's). `IMLUI_INSTALL=ON` then stops the configure for SDL3, since an install
  can't carry the app's copy.

See `external/CMakeLists.txt` and [Getting started](getting-started.md#1-adding-imlui-to-your-project).

Not vendored, and in no program: the shader compilers (Slang, DXC, SPIRV-Cross, glslang), which the target
`imlui_shaders` fetches for who [changes a shader](development.md#shaders).

- **Dear ImGui 1.93.1, docking branch** (`v1.93.1-docking`, the core files and both backends unchanged from that tag;
  docking and multi-viewports are compiled in, each turned on by a root prop: `docking`, `viewports`), plus
  `imgui_impl_sdlgpu3` (`.cpp`, `.h` and `_shaders.h`) from the same tag. Built with the SDL3 (`imgui_impl_sdl3`),
  OpenGL 3 and SDL_GPU backends, `IMGUI_DISABLE_OBSOLETE_FUNCTIONS`, and a user config (`external/imlui_imconfig.h`);
  with `IMLUI_IMGUI_DEMO=OFF` (the default where `IMLUI_DEV_PATHS` is off) also `IMGUI_DISABLE_DEMO_WINDOWS`, a
  public definition like the others, so the demo window's functions are empty stubs. The config routes `IM_ASSERT` to a handler that reports the failing expression and the ImGui window, then aborts.
  ImGui (since 1.92) rasterizes glyphs on demand, so every text and icon size stays sharp. Since 1.93 its `ImDrawList`
  coordinates describe shape outlines: `AddLine` adds no half pixel, `AddRect`/`AddCircle` stroke inside the shape, a
  filled rect's fractional edges are anti-aliased; imlui's own drawing goes through the `draw::` shape helpers, which
  snap and place their strokes themselves, and the few direct calls give whole-pixel or outline coordinates.
- **Lua 5.5.1**, compiled as C++ in one translation unit (`external/lua_cxx/imlui_lua.cpp` includes Lua's
  `onelua.c`), without the `lua`/`luac` executables.
  - The vendored sources are unchanged: the `v5.5.1` tag of Lua's GitHub mirror (`lua/lua`) without `manual/` and
    `testes/`, that is the release tarball's `src/` (`lua-5.5.1.tar.gz`) plus `onelua.c`, `ltests.*`, `makefile`, `all`
    and the mirror's `README.md`. Its license is the MIT notice at the end of `lua.h`, which
    `external/lua_cxx/LICENSE.txt` copies for the install (`share/imlui/licenses/lua.txt`). `luaconf.h` keeps its
    defaults, so `LUA_COMPAT_GLOBAL` is on: `global` is a declaration only where one can start, a name elsewhere.
  - The file sets the error-handling hooks (`LUAI_THROW`/`LUAI_TRY`), so Lua throws `imlui_lua_error`
    (`external/lua_cxx/imlui_lua_error.h`, `lua::Raised` in the wrapper) and maps a `std::bad_alloc` to a memory
    error. The exception names the protected call it's for, and a try block rethrows one meant for an outer call:
    Lua 5.5 throws past the innermost one when a coroutine closes itself (`coroutine.close()`).
  - The API has C++ linkage: `src/wrap/lua.cppm` includes the headers without `extern "C"`.
  - After `onelua.c`, the file adds functions that need Lua's internals (`external/lua_cxx/imlui_lua_state.h`):
    `imlui_lua_newstate` (another allocator; warnings off, as in 5.4, where 5.5's `luaL_newstate` turns them on),
    `imlui_lua_reservehash`, `imlui_lua_tablestamp` (5.5's array part: values and tags apart), `imlui_lua_intkeys`
    (a table's largest integer key: where a children walk ends, how long a `std::vector<T>` is), and the fast field
    reads of the render path (`imlui_lua_rawgetfield`, `imlui_lua_rawgetkey` for `lua::Key`, `imlui_lua_strid`). It
    also tunes the string cache and `strcmp` (details: comments in `external/lua_cxx/imlui_lua.cpp`). A protected
    call that a foreign C++ exception ended returns `IMLUI_LUA_ERRFOREIGN` (`lua::errForeign`).
  - The fields imlui reads for every element every frame (`visible`, `enabled`, `tooltip`, `width`,
    `opacity`, `offsetX`, `scale`, ..., `__children`, `__native`, each property's name, ...) are `lua::Key`s (`luaui::keys`). `luaui::Node` takes a Key
    wherever it takes a name for the hot reads. `tooltip`'s text is read only while its element is hovered.
- **SDL 3.4.20** (`external/SDL`, zlib license, tag `release-3.4.20`), built via `add_subdirectory` as a static
  library only.
  - The tree is trimmed to what that build needs (no `test/`, `examples/`, `docs/`, `build-scripts/`, `VisualC*/`,
    `Xcode/`, `src/test/`; of `android-project/` only its Java sources, `app/src/main/java/org/libsdl/app/`, as
    released, which `imlui_add_app` compiles into an app's APK: SDL's `SDLActivity` and the classes it uses, the
    other half of SDL's Android port, so they come from the same release as the C side).
  - Only video (with OpenGL and Vulkan), events, GPU (SDL_GPU: Direct3D 12, Vulkan and Metal, where the
    platform has them) and the file dialogs are used. Audio, the 2D renderer, camera, joystick and gamepad, haptic,
    HIDAPI, power and sensor are off (their functions exist and fail; audio because SDL's init and event pump would
    link it into every program, the audio feature plays through miniaudio). Vulkan needs no SDK: SDL carries the headers and loads the
    loader (`vulkan-1`) at run time.
  - Android (in progress: runs on the emulator): the same options, plus OpenGL ES (SDL's default) for EGL.
    `SDL_ANDROID_JAR` is off: `imlui_add_app` compiles SDL's Java sources with the app's instead of an `SDL3.jar`.
  - `SDL_REVISION` is set, as the archive has no `REVISION.txt`.
  - No dynamic API, and a section per function like every target ([Binary size](#binary-size)), so a program
    links only the SDL code it reaches. SDL's dynamic-API table refers to every SDL function, which kept all
    of SDL in every program, the subsystems that are off included. SDL refuses `SDL_DYNAMIC_API` from the command
    line; imlui defines `SDL_THREAD_SAFETY_ANALYSIS` for SDL's own files, SDL's documented flag for clang's
    thread-safety analysis, under which SDL turns the dynamic API off itself (it is already off on Android and
    Emscripten; its other effects: attributes nothing reads without `-Wthread-safety`, three internal lock variables
    not `static`). The cost: the `SDL3_DYNAMIC_API` environment variable can't swap in another SDL at run time.
    SDL's own code keeps surface conversion reachable whatever imlui calls (`SDL_PostInitMouse` makes a 1x1 color
    cursor at every video init, and each platform's `CreateCursor` converts the cursor's pixels; on Windows imlui sets
    the window icon itself), so `SDL_LEAN_AND_MEAN`, SDL's own footprint switch, is defined for its files: no
    optimized blitters (`SDL_blit_auto/N/A/0/1.c`), RLE or YUV surfaces, and no software 2D renderer. Every
    conversion takes the generic `SDL_Blit_Slow`, which is enough for a cursor's or an icon's few pixels, once;
    imlui blits no surfaces and draws through SDL_GPU. On `imlui_smoke_host` (`clang-ship`) that is -420 KB. Its copy
    of stb_image is left out too (`SDL_DISABLE_STB`, SDL's own switch): `SDL_LoadPNG` and the conversion of camera
    (MJPG) frames, which imlui never asks for (it decodes images with its own stb_image) but surface conversion keeps
    reachable, then fail with an error; -56.5 KB on Windows, -52 KB on Android. Still
    linked: the generic conversion (about 45 KB), and the joystick and gamepad core (about 50 KB), through Dear
    ImGui's SDL backend asking for gamepads.
  - imlui sets `SDL_HINT_VIDEO_ALLOW_SCREENSAVER` and `SDL_HINT_NO_SIGNAL_HANDLERS` (a UI app leaves the screen saver
    and Ctrl+C alone), defines `SDL_MAIN_HANDLED` and calls `SDL_SetMainReady()`, so apps keep their plain `main`, and
    routes SDL's log to imlui's (tag `[sdl]`).
- **GoogleTest 1.17.0** (`googletest/` only, for the tests: `IMLUI_BUILD_TESTS`), built from `gtest-all.cc` and
  `gtest_main.cc`.
- **stb_image 2.34** (`external/stb/`, public domain or MIT), compiled as C in `external/imlui_stb_image.c` with only
  the PNG and JPEG decoders, no stdio and a 16384-pixel size limit.
- **miniaudio 0.11.26** (for the audio feature only, `ext::miniaudio`; `external/miniaudio/miniaudio.h`, mackron/miniaudio
  at tag 0.11.26, public domain or MIT-0, stock) with **stb_vorbis 1.25** (`external/stb/stb_vorbis.c`, nothings/stb at
  21866938, public domain or MIT, stock), compiled as C in `external/imlui_miniaudio.c` the way miniaudio documents
  (stb_vorbis's declarations, miniaudio, then stb_vorbis). The output devices and the WAV, FLAC and MP3 decoders
  (miniaudio carries dr_libs), Ogg Vorbis through miniaudio's stb_vorbis glue. Compiled out (`MA_NO_*`, PUBLIC): the
  engine, node graph and resource manager, the encoders, the generators, and the DirectSound, WinMM, JACK, sndio,
  audio(4), OSS and custom backends. Capture stays (the device layer has it). Linked by no other target.
- **HarfBuzz 15.2.0** (for the textshaping feature only, `ext::harfbuzz`; `external/harfbuzz/`, the release archive's
  `src/` alone, "Old MIT" license `COPYING`, the tables generated from Microsoft's USE data MIT `src/ms-use/COPYING`,
  stock), without the subsetter, tests, generators and the integrations with CoreText, DirectWrite, GDI, Uniscribe,
  FreeType, GLib, Graphite2 and WebAssembly; compiled in one file, `external/imlui_harfbuzz.cc` (HarfBuzz's
  amalgamation less those), with `HB_TINY`: the OpenType shaper for every script and its own Unicode data, no AAT,
  legacy `kern`, variations, glyph names, drawing, color or thread safety. Linked by no other target.
- **SheenBidi 3.1.0** (for the textshaping feature only, `ext::sheenbidi`; `external/sheenbidi/`, Tehreer/SheenBidi
  at tag v3.1.0, `Headers/` and `Source/`, Apache License 2.0 with a `NOTICE`, stock), compiled as its unity build
  (`SB_CONFIG_UNITY`, `external/imlui_sheenbidi.c`). The Unicode bidirectional algorithm's levels.
- **zstd 1.5.7** (BSD, `external/zstd/LICENSE`): only `lib/common`, `lib/compress` and `lib/decompress`, single
  threaded, without the hand-written assembly or the legacy formats. The library links only the decompressor
  (`ext::zstd`); the build-time tools also link the compressor (`ext::zstd_compress`).
- **Fonts**: for the Material skin, Roboto Regular and Medium, and for its icon pack Material Icons Round with its
  `.codepoints` file (Apache 2.0); for the Fluent skin, Selawik Regular and Semibold 1.01 (SIL OFL 1.1,
  `LICENSE-Selawik.txt`), the letters it lacks from Noto Sans 2.015 (SIL OFL 1.1, `LICENSE-NotoSans.txt`), for both the arrows
  from Inter 4.001 (SIL OFL 1.1, `LICENSE-Inter.txt`), and for Fluent a subset
  of Fluent UI System Icons Regular with its `.codepoints` file (MIT,
  `LICENSE-FluentSystemIcons.txt`; see [Fluent fonts and icons](#fluent-fonts-and-icons)).
