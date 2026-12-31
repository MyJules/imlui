---@meta uitest
-- LuaLS (lua-language-server) definitions of what a UI test file sees (docs/ui-tests.md): `test`, `expect`, the test
-- object `t` and the expectations. Not loaded at run time: imlui_add_ui_tests copies it into the app's Lua definitions
-- folder (the one imlui_add_lua_definitions writes and the app's .luarc.json reads), next to imlui.lua and types.lua.
-- Hand-written: keep it in step with src/testing/resources/uitest/init.lua (lua_check.uitest checks the sample app's
-- tests against it).
--
-- The editor shows `test` and `expect` in every script of the workspace, the app's too: LuaLS has no per-folder
-- globals. Only test files (`*_test.lua` under test:/) have them at run time.

---What an action takes as its target: an element, the id of an element in the app scope (`"save"`), or a query
---(`{ type = "Button", text = "Play" }`).
---@alias uitest.Target table|string|uitest.Query

---A query: finds elements by what they are and show, wherever a target is taken (`t:click({ text = "Play" })`) and
---with `t:find`, `t:findAll`, `t:count`. A plain table (an element table has a `__type`); every key is optional, at
---least one of type, id, text, textContains, within, has or where. Elements are matched in tree order from the app's
---root and the overlays (a delegate's elements included); only those rendered on the last frame, unless `hidden`.
---A target picks one element: the query waits until exactly one matches (or `index` picks one).
---@class uitest.Query
---@field type? string the element's type (`"Button"`, `"Text"`)
---@field id? string the element's `id`, in whatever scope it was given (app level, a component's, a delegate's)
---@field text? string the text it shows, exactly: its `text` (a binding is called) or its first positional string
---@field textContains? string a plain substring of the text it shows
---@field within? uitest.Target only elements under this one (an element, an app-level id, or a query)
---@field has? uitest.Query only elements with an element under them that this query (no `within`, no `index`) matches
---@field where? fun(el: table): boolean only elements for which this returns true
---@field index? integer the `index`th match (1-based) in tree order, instead of the only one
---@field hidden? boolean also elements not on screen (an If's other branch, a hidden page, a ListView's cached rows)
---@field part? string a named piece of the element, its rect instead of the element's: the snackbar's `"action"`, `"close"`, a list item's `"trailing"`

---Where an element is: dp from the window's top-left.
---@class uitest.Rect
---@field x number
---@field y number
---@field width number
---@field height number

---Options of the pointer actions.
---@class uitest.PointOptions
---@field x? number dp from the target's left edge (default: its center)
---@field y? number dp from the target's top edge (default: its center)
---@field timeout? number how long to wait for the target to be on screen, in ms (default `t.timeout`)

---Options of `t:drag`.
---@class uitest.DragOptions: uitest.PointOptions
---@field steps? integer moves between press and release, a frame each (default 5)
---@field touch? boolean with a finger instead of the mouse
---@field hold? number how long it holds still before it moves, in ms (default 0; 500 with `touch`, which picks up an element with `dragValue` in a scroll view)
---@field during? fun() called after the moves, before the release: to look at what shows meanwhile, or to cancel the drag

---Options of `t:drop`.
---@class uitest.DropOptions: uitest.PointOptions
---@field during? fun() called while it is over the target, before the drop

---Options of `t:snapshot`.
---@class uitest.SnapshotOptions
---@field target? uitest.Target compare only this element's rect (more robust than the whole window)
---@field timeout? number how long to wait for the target to be on screen, in ms (default `t.timeout`)
---@field tolerance? number how far a channel may be off before the pixel differs, of 255 (default 2)
---@field maxDiffRatio? number the share of pixels that may differ, 0..1 (default 0.001)

---The test being run: `fn(t)` drives the app through it. Every action renders a frame first and waits for its target
---to be on screen (up to `t.timeout`). Call its methods from the test function itself, not from a timer, a handler or
---an async function.
---@class uitest.T
---@field name string the test's name
---@field timeout number how long actions and `:visible()` / `:hidden()` wait for their target, in ms (default 1000)
local T = {}

---Renders `n` frames (default 1).
---@param n? integer
function T:frames(n) end

---Lets `ms` milliseconds of the app's clock pass without rendering (timers due by then fire), then renders a frame.
---@param ms number
function T:wait(ms) end

---Renders frames until `fn()` returns a truthy value, and returns it. Fails after `timeoutMs` (default 2000) of the
---app's clock, naming `message` (what was waited for) when given.
---@generic V
---@param fn fun(): V
---@param timeoutMs? number
---@param message? string
---@return V
function T:waitUntil(fn, timeoutMs, message) end

---The target's rect, waiting up to `timeoutMs` (default `t.timeout`) for it to be on screen.
---@param target uitest.Target
---@param timeoutMs? number
---@return uitest.Rect
function T:rect(target, timeoutMs) end

---The screen as text, in the terminal (`--backend tui`, `inTerminal`): a line per row, without
---trailing spaces, after a frame. With `target`, the rows and columns its rect covers. An error in a window.
---@param target? uitest.Target
---@param timeoutMs? number
---@return string
function T:screen(target, timeoutMs) end

---The element a query (or an app-level id) names: renders a frame, then waits up to `timeoutMs` (default `t.timeout`)
---until the query picks exactly one element (or its `index`th), or the id's element is on screen.
---@param target uitest.Target
---@param timeoutMs? number
---@return table
function T:find(target, timeoutMs) end

---Every element the query matches, in tree order: renders a frame and looks once (no wait). Takes no `index`.
---@param query uitest.Query
---@return table[]
function T:findAll(query) end

---How many elements the query matches: `#t:findAll(query)`.
---@param query uitest.Query
---@return integer
function T:count(query) end

---A left click on the target: its center, or `opts.x`, `opts.y` dp from its top-left.
---@param target uitest.Target
---@param opts? uitest.PointOptions
function T:click(target, opts) end

---Two left clicks on the target.
---@param target uitest.Target
---@param opts? uitest.PointOptions
function T:doubleClick(target, opts) end

---Moves the mouse over the target.
---@param target uitest.Target
---@param opts? uitest.PointOptions
function T:hover(target, opts) end

---Presses on `from`, moves to `to` (a target, or a distance in dp) and releases.
---@param from uitest.Target
---@param to uitest.Target|{ dx?: number, dy?: number }
---@param opts? uitest.DragOptions
function T:drag(from, to, opts) end

---Drops files or text from another program on the target: over it for a frame, then the drop. `content` nil: it leaves
---the window again without a drop. The files needn't exist.
---@param target uitest.Target
---@param content? { files: string[] }|{ text: string }
---@param opts? uitest.DropOptions
function T:drop(target, content, opts) end

---Turns the mouse wheel over the target by `dy` notches (positive scrolls down).
---@param target uitest.Target
---@param dy number
---@param opts? uitest.PointOptions
function T:scroll(target, dy, opts) end

---Presses and releases each key combination in turn: `"Enter"`, `"Ctrl+S"`, `"Shift+Tab"`. Keys are ImGui key names
---(as for `native.injectKey`); modifiers `Ctrl`, `Shift`, `Alt`.
---@param ... string
function T:press(...) end

---Types `text` into the focused item, or clicks `target` first.
---@param target uitest.Target
---@param text string
---@overload fun(self: uitest.T, text: string)
function T:type(target, text) end

---Replaces the text of the field `target`: clicks it, selects all and types `text`.
---@param target uitest.Target
---@param text string
function T:fill(target, text) end

---The value of prop `name` as the element shows it: a binding is called, as the renderer calls it. For a prop whose
---value is itself a function (`onClicked`, a `model` function), read the field instead. Doesn't wait or render (a query
---that doesn't pick one element yet is waited for).
---@param target uitest.Target
---@param name string
---@return any
function T:prop(target, name) end

---The text an element shows: `t:prop(target, "text")`, or its first positional string (`Text { "Hi" }`).
---@param target uitest.Target
---@return any
function T:text(target) end

---Runs `fn(t)` (actions, frames) and one more frame, expecting the app to report a script error containing `text`
---(plain text): a handler or binding that raises, `ui.reportError`. Those errors don't fail the test; any other
---error does, and so does none at all. Returns the expected errors' messages.
---@param text string
---@param fn fun(t: uitest.T)
---@return string[]
function T:expectError(text, fn) end

---What the app does when it quits: runs its `onQuit` callbacks in order, then writes every `savedState`. The window and
---the app's state stay, so the test goes on: read what was saved with `ui.storage`. An error in a callback fails the
---test (`t:expectError` expects one), and so does a second call in the same test: an app quits once.
function T:quit() end

---Resizes the window to `width` x `height` dp and renders until the app shows that size, laid out: the headless
---display, or in watch mode the real window. Fails when the window can't get that size (larger than the screen in
---watch mode). Watched in the terminal, the app alone gets it: what doesn't fit in the terminal isn't seen.
---@param width number
---@param height number
function T:resize(width, height) end

---Takes a screenshot (a frame drawn on the CPU, whole or `opts.target`'s rect) and compares it with its golden image,
---`__snapshots__/<file>/<test>-<name>.png` next to the test files. Fails when it differs (writing the image taken and
---a diff in the build tree) or is missing; `--update-snapshots` writes it instead. Skipped in watch mode. In the terminal
---the frame is text, compared exactly with `<test>-<name>.txt`.
---@param name string letters, digits, `.`, `-`, `_`
---@param opts? uitest.SnapshotOptions
function T:snapshot(name, opts) end

---Options of `t:setDate`.
---@class uitest.DateOptions
---@field utcOffset? integer the time zone from now on, seconds east of UTC (`3600`: UTC+1); os.date's local time is UTC plus it
---@field zone? string the zone's name os.date's `%Z` shows (default `"UTC"`, `"UTC+01:00"`, ...)

---Sets the wall clock that `os.time()` and `os.date()` read (pinned in every test, moving with the app's clock): `when`
---is the Unix time, or a date `"YYYY-MM-DD[THH:MM[:SS]]"` in the zone's local time (or with `"Z"` / `"+HH:MM"` after
---it), nil to keep the instant. Each test starts at 2026-01-15 12:00:00 UTC, in UTC.
---@param when? integer|string
---@param opts? uitest.DateOptions
function T:setDate(when, opts) end

---Logs its arguments at info level, prefixed with the test's name.
---@param ... any
function T:log(...) end

---Fails the test with `message`.
---@param message? string
function T:fail(message) end

---An expectation on a value: a failing matcher fails the test, pointing at the test file's line, with both values.
---Matchers return the expectation, so they chain.
---@class uitest.Expectation
local Expectation = {}

---The value equals `x` (tables compared by content).
---@param x any
---@return uitest.Expectation
function Expectation:eq(x) end

---The value doesn't equal `x`.
---@param x any
---@return uitest.Expectation
function Expectation:ne(x) end

---The value is neither nil nor false.
---@return uitest.Expectation
function Expectation:truthy() end

---The value is nil or false.
---@return uitest.Expectation
function Expectation:falsy() end

---The value is a number within `eps` (default 1e-6) of `x`.
---@param x number
---@param eps? number
---@return uitest.Expectation
function Expectation:near(x, eps) end

---@param x number|string
---@return uitest.Expectation
function Expectation:gt(x) end

---@param x number|string
---@return uitest.Expectation
function Expectation:ge(x) end

---@param x number|string
---@return uitest.Expectation
function Expectation:lt(x) end

---@param x number|string
---@return uitest.Expectation
function Expectation:le(x) end

---The value is a string containing `x`, or a table holding an item equal to `x`.
---@param x any
---@return uitest.Expectation
function Expectation:contains(x) end

---The value is a string matching the Lua pattern.
---@param pattern string
---@return uitest.Expectation
function Expectation:matches(pattern) end

---The value is a function that raises when called, with `text` (plain text) in its message when given: an error the
---test's own call raises (an error the app reports while it renders or handles input is `t:expectError`'s).
---@param text? string
---@return uitest.Expectation
function Expectation:raises(text) end

---The value is a target on screen, waiting up to `timeoutMs` (default `t.timeout`) for it.
---@param timeoutMs? number
---@return uitest.Expectation
function Expectation:visible(timeoutMs) end

---The value is a target not on screen, waiting up to `timeoutMs` (default `t.timeout`) for it to go.
---@param timeoutMs? number
---@return uitest.Expectation
function Expectation:hidden(timeoutMs) end

---Registers a test, at the top level of a test file: `fn(t)` runs it, in a fresh Lua state with the app loaded.
---@class uitest.test
---@overload fun(name: string, fn: fun(t: uitest.T))
test = {}

---Registers a test that doesn't run.
---@param name string
---@param fn fun(t: uitest.T)
function test.skip(name, fn) end

---Registers a test that runs alone: when a file has any, only those run.
---@param name string
---@param fn fun(t: uitest.T)
function test.only(name, fn) end

---An expectation on `value`; `label` prefixes its failure messages.
---@param value any
---@param label? string
---@return uitest.Expectation
function expect(value, label) end

-- What an app's setUp registers for its tests of a camera, a microphone and recordings, under names of its own
-- (docs/ui-tests.md, "Made-up cameras and microphones", "Recordings that fail"). Its definitions file names them: `---@type uitest.MadeUpCameras`.

---A camera to plug in.
---@class uitest.MadeUpCamera
---@field id string
---@field name? string For the user to read; else the id.
---@field facing? "front"|"back"|"unknown"
---@field formats? { width: integer, height: integer, frameRate: number }[] 1280 x 720 at 30 when unset.
---@field minZoom? number What it zooms by itself; both 1 when unset: it doesn't.
---@field maxZoom? number
---@field hasTorch? boolean
---@field canFocus? boolean
---@field canMeter? boolean
---@field minExposure? number EV; both 0 when unset: its pictures can't be made brighter or darker.
---@field maxExposure? number
---@field photoSize? { width: integer, height: integer } Of the photos it takes itself with `photoResolution = "full"`, as an Android camera does; unset, a photo is always the picture shown.

---The computer's cameras in a test, none at first (C++: imlui::testing::MadeUpCameras). An id that was never plugged in is an error.
---@class uitest.MadeUpCameras
local MadeUpCameras = {}

---Plugs one in. One of the same id is replaced.
---@param camera uitest.MadeUpCamera
function MadeUpCameras:plug(camera) end

---@param id string
function MadeUpCameras:unplug(id) end

---Another program has it: it can't be turned on. One that is on stays on.
---@param id string
---@param busy boolean
function MadeUpCameras:setBusy(id, busy) end

---It is dark where it looks: its pictures are nearly black until its light is on, and `flash = "auto"` uses it.
---@param id string
---@param dark boolean
function MadeUpCameras:setDark(id, dark) end

---@param id string
---@return boolean
function MadeUpCameras:isOn(id) end

---What the app has told it since it was turned on. `zoom` is the camera's own (1 where the element enlarges its
---pictures), `focus` a place of the picture, from (0, 0) at its top left to (1, 1), where it focuses and measures the
---light, `exposure` in EV, `photos` how many it took itself (`photoResolution = "full"`), `flashes` how many of them with
---its flash.
---@param id string
---@return { zoom: number, torch: boolean, focus?: { x: number, y: number }, exposure: number, photos: integer, flashes: integer }
function MadeUpCameras:controls(id) end

---A microphone to plug in.
---@class uitest.MadeUpMicrophone
---@field id string
---@field name? string For the user to read; else the id.
---@field default? boolean The one an app gets that doesn't choose; without any, the first.
---@field loudness? number Of the tone it hears, from 0 (silence) to 1; 0.5 when unset.

---The computer's microphones in a test, none at first (C++: imlui::testing::MadeUpMicrophones). An id that was never
---plugged in is an error.
---@class uitest.MadeUpMicrophones
local MadeUpMicrophones = {}

---Plugs one in. One of the same id is replaced, which changes its loudness.
---@param microphone uitest.MadeUpMicrophone
function MadeUpMicrophones:plug(microphone) end

---@param id string
function MadeUpMicrophones:unplug(id) end

---Another program has it for itself: it can't be turned on. One that is on stays on.
---@param id string
---@param busy boolean
function MadeUpMicrophones:setBusy(id, busy) end

---@param id string
---@return boolean
function MadeUpMicrophones:isOn(id) end

---What goes wrong with the app's recordings (`camera:record()`) in a test, nothing at first (C++:
---imlui::testing::RecordingTrouble). A recording that goes on ends `"failed"` with a file of what was recorded; one that
---begins meanwhile, or has no picture yet, leaves no file, and its future fails.
---@class uitest.RecordingTrouble
local RecordingTrouble = {}

---The encoder fails, until it is told otherwise: "the encoder failed".
---@param broken boolean
function RecordingTrouble:setEncoderBroken(broken) end

---The disk is full, until it is told otherwise: "the disk is full". A recording that goes on ends within about a second.
---@param full boolean
function RecordingTrouble:setDiskFull(full) end
