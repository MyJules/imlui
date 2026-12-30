---@meta
-- Editor definitions for imlui's own scripts only, of names its generated definitions (.lua-definitions/, written by
-- the editor host beside this file: tests/CMakeLists.txt) don't have: the DSL's internals that the UI test runner and
-- the tests read (`ui.__*`, out of the scripts' sight: src/resources/imlui.lua), and what the UI test runner
-- (imlui_testing, imlui.testing.ui_tests) registers from C++ for its own scripts (src/testing/resources/uitest/). A
-- workspace file of imlui's repo: an app's editor never sees it (its .luarc.json names its own definitions folder, and
-- ignores a copy of imlui inside its folder), so `ui.__load` isn't offered to app scripts. Not embedded, never loaded.
-- Hand-written: keep it in step with what it describes (the whole-repo check of `lua_check` reports a member used but
-- missing here).

-------------------------------------------------------------------------------
-- The DSL's internals (src/resources/imlui.lua: members named `__...`, which `require "imlui"` returns)
-------------------------------------------------------------------------------

---@class ui
---Internal: runs the UI script `name` (a full resource name, `app:/main.lua`) in its environment and returns what it
---returns (the root); its folder becomes `ui.__dir`. Raises on a load or run error (imlui/_dsl/scripts.lua).
---@field __load fun(name: string): any
---Internal: the folder of the script `ui.__load` ran (`app:/`), where `require` finds its components; nil before.
---@field __dir string?
---Internal: a container prop's value as the DSL reads it: a binding called, a `bind` read (imlui/_dsl/containers.lua).
---@field __resolve fun(self: table, v: any): any
---Internal: the elements the engine draws above the root: the snackbar, a file dialog, the UI tests' watch overlay.
---@field __overlays Element[]
---Internal: what the engine calls at the start of every frame (imlui/_dsl/frame.lua); nil: no tick (smoke.no_tick).
---@field __tick (fun(now: number): number?)?

-------------------------------------------------------------------------------
-- The UI test runner's (imlui_testing)
-------------------------------------------------------------------------------

---The headless runner's host (imlui.testing.runner_host), in every test's Lua state; absent in the watch mode.
---@class UiTestRunnerHost
__uitest_host = {}

---Seconds of the real (steady) clock since the host was made.
---@return number
function __uitest_host:realTime() end

---The watch mode's session (`--watch`, imlui.testing.watch_session), the singleton its driver
---(imlui:/uitest/watch.lua) uses: which test runs now, the options, the console report, the real input.
---@class UiTestWatchSession
---@field testId string The test's id, `file::name`.
---@field testFile string
---@field testName string
---@field index integer 1-based, of `count`.
---@field count integer
---@field entry string The app's entry script.
---@field slow number Milliseconds an action is held (`--slow`).
---@field maxWait number The longest a t:wait sleeps, ms (`--max-wait`): the rest of a longer one is skipped.
---@field step boolean Space steps from action to action (`--step`).
---@field pause boolean A failure pauses until the user continues (not `--no-pause`).
---@field maxFrames integer
---@field width number The display size, dp (`--size`).
---@field height number
---@field cellWidth number A character's size in a terminal; 0 in a window.
---@field cellHeight number
---@field shownWidth number How much of the app the terminal shows (dp) after resizeTerminal(); 0: all.
---@field shownHeight number
---@field platform string `--platform`; "" for none.
---@field language string `--language`; "" for none.
---@field gallery string The folder in place of the user's gallery.
__uitest_watch = {}

---The current test starts: reported, the storage folder emptied, the real input held off.
function __uitest_watch:begin() end

---The current test ended after `frames` frames: reported.
---@param passed boolean
---@param message string
---@param frames integer
function __uitest_watch:finish(passed, message, frames) end

---Moves to the next test to run. False when there is none: the run is over.
---@return boolean
function __uitest_watch:advance() end

---The script errors reported so far, as the headless runner reports them; "" for none.
---@return string
function __uitest_watch:errors() end

---The test that just ended fails after all, with `message` (script errors reported after its verdict).
---@param message string
function __uitest_watch:lateFailure(message) end

---The hotkey not taken yet: "next", "stop", or "".
---@return "next"|"stop"|""
function __uitest_watch:takeHotkey() end

---"block": no real input reaches the app (a test runs); "pass": the mouse does (a failure is shown).
---@param mode "block"|"pass"
function __uitest_watch:setInputMode(mode) end

---Keeps the OS pointer at the test's pointer (window pixels) while the window has the focus.
---@param x number
---@param y number
function __uitest_watch:placeCursor(x, y) end

function __uitest_watch:releaseCursor() end

---In the terminal: lays the app out at that size (dp) until the next test. False in a window.
---@param width number
---@param height number
---@return boolean
function __uitest_watch:resizeTerminal(width, height) end

---The app quits, as far as its script can tell (`t:quit`): done by the next frame.
function __uitest_watch:quit() end

---The user stopped the run (Escape).
function __uitest_watch:stop() end

---Moves the app clock `seconds` forward at once: the rest of a t:wait longer than `maxWait`, skipped.
---@param seconds number
function __uitest_watch:skipAhead(seconds) end

---What the UI tests' watch mode draws over the app (imlui.testing.watch_overlay): the pointer, the target, a caption.
---Positions are window pixels.
---@class UiTestOverlay: Element<UiTestOverlay>
---@field testId string
---@field progress string "3/7"
---@field caption string The action.
---@field status ""|"passed"|"failed"
---@field hint string The hotkeys.
---@field failure string The message; "" for none.
---@field pointerVisible boolean
---@field pointerX number
---@field pointerY number
---@field pressed boolean
---@field targetVisible boolean
---@field targetX number
---@field targetY number
---@field targetWidth number
---@field targetHeight number
---@field cellWidth number A character's size; 0: the window has pixels.
---@field cellHeight number
---@field shownWidth number In a terminal, how much of the app it shows from the top left; 0: all.
---@field shownHeight number
---@field onContinue? fun(self: UiTestOverlay) The failure panel's Continue button was clicked.

---@param props table
---@return UiTestOverlay
function UiTestOverlay(props) end
