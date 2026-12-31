# UI tests

An app's UI tests are Lua scripts that drive the real UI: they click elements by id or by what they show, type, press
keys and check what the app shows. They run without a window or a GPU, on a simulated clock, so they are fast, give the same
result every time and run on any platform imlui builds on. Each test runs in a fresh Lua state with the app loaded.
To see what a test does, run it [in a window](#watching-tests) (`--watch`); to check how it looks, compare a
[screenshot](#screenshots) with a golden image (`t:snapshot`).

```lua
-- tests/ui/counter_test.lua
test("counts clicks", function(t)
    t:click("increment")
    t:click("increment")
    expect(t:text("label")):eq("Count: 2")
end)

test("a name can be typed", function(t)
    t:type("name", "Ann")
    expect(counter.name):eq("Ann")
end)
```

Nothing of it reaches the app you ship: the runner, the harness and the test library are a separate library
(`imlui::testing`) that only the test executable links, and the test scripts are embedded only in it. The app's
only part in it is [`rectOf`](lua-api.md#element-ids), which costs it three stores per element and frame into a
cache entry it writes anyway.

## How it runs

The test executable is the app without a window: the same scripts, the same C++ element types, rendered through the
same renderer into real Dear ImGui frames that nothing draws. Input is fed into ImGui the way the platform layer feeds
it (`native.injectMouse`, `injectKey`, `injectText`), so a click goes through hit testing, focus and the element's
handler exactly as in the app. What isn't covered: the GPU renderers and the translation of the OS's events into
ImGui's (see [Development](development.md#building-and-testing) for the tests that open a window).

For every test the runner:

1. creates a fresh harness and Lua state (the built-in elements, then the app's types), with `ui.storage` in a new
   temporary folder, removed afterwards. The folder is empty when the app loads, so each test sees the app's first
   run: its [`savedState`](lua-api.md#savedstatefile-defaults---proxy)s have their defaults (a `setUp` can
   [store files](#setting-it-up-in-an-app) for a test of the app's next run). What one saved can be
   read with `ui.storage.read("settings.lua")` after [`t:quit()`](#t) (the app quits), after `t:wait(1100)` (a change
   is saved 1 second after the last one)
   or after `native.injectLifecycle("background")` and `t:frames(1)`. `ApplicationWindow { persist = true }` does
   nothing: the harness has no window;
2. mounts the app's files and the test files (in a packed build their own archives next to the executable, the
   `ResourcePackage::archive` of each package, and no other `.pak` there: another test program's archives are not
   mounted);
3. pins the wall clock (`os.time`, `os.date`: see **Time** below) and turns on the stand-ins for `openAppSettings()`
   and the file dialogs (`native.injectOpenAppSettings(true)`, `native.injectFileDialogs(true)`: nothing in a test opens
   the OS's settings or a dialog), and gives the test an empty clipboard of its own (`native.injectClipboard(true)`:
   the user's is neither read nor changed). What the app saves to the user's gallery goes to a temporary folder
   ([`native.injectGallery`](lua-api.md#native)). A URL (a `Link`, `openUrl()`) is not opened, in `--watch` too. The date pickers
   get no preferences from the OS (`native.injectDatePreferences({})`), so they write English dates, `MM/dd/yyyy` and
   the 12-hour clock unless the app sets its own ([`dateLocale`](lua-api.md#datelocalet---locale)). Sounds play
   unheard, on the app's clock (see **Sound** below);
4. drops the designs an earlier load registered from Lua (`registerDesign`: listing a file's tests loads the app and
   the file too), so every load starts from the designs of a new process, those registered in C++, as a reload does;
   the theme is the default (a test's `theme {}` goes with it);
5. loads the app's entry script (`app:/main.lua`), whose result is the root it renders, with the snackbars and other
   overlays, in a 1280 x 800 display at a DPI scale of 1;
6. loads the test file (its top level runs again for every test, so it serves as a "before each") and runs the test.

A test fails when an expectation fails, when it raises an error, when the **app** reports a script error during the
test (a handler that raises, a binding that fails) or on the frame after it (a test that leaves the app broken), unless
the test expects it (`t:expectError`), or when it renders more than 100 000 frames.

A prop an element's type doesn't take (`Button { onClick = f }`) fails no test, but the run logs it as a dev build of the
app does, with the line of the constructor's call, whatever the build: each once per run, though every test loads the
app again ([`element`](lua-api.md#elementname---constructor)). The watch mode logs none.

**Time.** The app's clock is simulated: every frame advances it by 1/60 s, and `t:wait(ms)` advances it without
rendering, but for a frame the app asked for right away (a handler changed its state, the settle period after input, an
animation under way), which a wait of a frame or more renders first, within the wait, as the app's loop does before
it sleeps: a transition it starts runs at the frame rate and is over by the end of the wait (a `BottomSheet` closed by
its own button has slid away, not kept its scrim over the page for the next clicks). Timers, animations, `ui.time()`
and frame requests all run on it, so a 2-second timeout takes no real time. Work done on worker threads (C++ [`runAsync`](extending.md#threading-and-frame-requests)) still takes real time;
what it posts back runs between frames, so wait for its result with `t:waitUntil`. A wait (`t:waitUntil`, the
actions' wait for their target, `:visible()`) gives up only when its time has passed on **both** clocks: once the
simulated budget is spent (60 frames for a second, a few milliseconds headless), it goes on for the same time of real
time, rendering a frame every 10ms (the app's clock barely moves meanwhile). So a slow or busy machine doesn't fail a
test whose background work just took longer, and a wait that never succeeds costs its timeout in real time.
imlui's own waits for a device or a worker thread need both clocks too: a [`Camera`](elements.md#camera)'s 10 seconds for
its first picture and the 3 for its light, a recording's 5 seconds for the microphone's first sound and 10 for the
camera to be back after a permission prompt, and the 0.3 seconds after which a `Video` is `"buffering"`. So a
`t:wait(10000)` doesn't make a camera fail that has had no real time to start. What goes wrong is best tested with a
made-up device that says so (below) rather than by waiting for one to give nothing.

**The wall clock** is pinned too, so an app that shows a date or a clock shows the same one on every run and machine
(screenshots included): `os.time()` starts at **2026-01-15 12:00:00 UTC** (`1768478400`) in every test and moves with
the app's clock (each frame, `t:wait`), and the time zone is UTC, so `os.date`'s local time is UTC. `t:setDate(when,
opts)` sets it: `t:setDate("2026-12-06T13:07:30", { utcOffset = 3600 })` is 13:07:30 local time in UTC+1 (12:07:30
UTC). `os.date` (formats, `"*t"` and `"!*t"`, `%z` and `%Z` of the pinned zone) and `os.time(table)` (local time in
that zone, normalized and written back) behave as Lua's do in a zone of that fixed offset, without daylight saving
time. `os.clock()` isn't pinned: it is CPU time, which code measures work with (a loop waiting for it to move would
never end). Only the test executable pins it (`imlui:/uitest/clock.lua`, installed before the app's entry script
runs); the app's own build is untouched. In watch mode it starts at the same date and moves with the real clock.

**Sound.** With the [audio feature](features.md#audio) linked, a test makes no sound and opens no sound device, headless
and in `--watch`. Everything else works as in the app, on the app's clock: a frame or `t:wait(ms)` moves what plays by as
much, so a position goes on, a sound ends and `onEnded` runs, in no real time:

```lua
test("the bell stops by itself", function(t)
    local ended = false
    local bell = assert(playSound("app:/bell.ogg", { onEnded = function() ended = true end }))
    t:wait(200)
    expect(bell.playing):eq(true)
    t:waitUntil(function() return ended end)
    expect(bell.playing):eq(false)
end)
```

A [`Video`](elements.md#video)'s sound and picture follow the same clock, but a worker thread decodes them in real time:
wait for them with `t:waitUntil`, not with one long `t:wait`. `audio.outputs()` lists nothing. A test can leave the
default, for itself alone (the next test starts silent again):

- `native.audioOffline(true)`: the clock moves no sound any more, `native.audioRenderOffline(frames)` does (48 000 a
  second), and returns the left and right peaks: for a test of what is heard;
- `native.audioOffline(false)`: the real device, heard, in real time (wait with `t:waitUntil`). Call it at the top of
  the file or of the test, before the sound starts. A computer without a sound device plays nothing.

**Microphones.** With the [microphone feature](features.md#microphone) linked, a test never reaches a real one either:
`microphones()` is empty and a `Microphone`'s `status` is `"missing"`, until it is given
[made-up ones](#made-up-cameras-and-microphones).

**Cameras.** With the [camera feature](features.md#camera) linked, a test never reaches a real one, headless or in
`--watch`: `cameras()` is empty and a `Camera`'s `status` is `"missing"`, until it is given
[made-up ones](#made-up-cameras-and-microphones). The permission is
[`native.injectPermission`](lua-api.md#native)'s.

## Setting it up in an app

Two additions to the app's CMake project, next to the app's own executable, and a three-line `main.cpp`:

```cmake
# The test scripts: every *_test.lua under tests/ui/ becomes test:/...
#   tests/ui/resources.lua:  return { { prefix = "test", include = "**/*.lua" } }
add_executable(myapp_uitests tests/ui/main.cpp)
imlui_add_resources(myapp_uitests src/resources/resources.lua NAME myapp)        # the app's own files
imlui_add_resources(myapp_uitests tests/ui/resources.lua NAME myapp_uitests)    # the tests
imlui_add_ui_tests(myapp_uitests APP myapp)                                     # the app's skins and icon packs
```

```cpp
// tests/ui/main.cpp
import imlui.testing;
import imlui.embedded.myapp;
import imlui.embedded.myapp_uitests;
import myapp.elements; // the app's C++ element types, if it has any

int main(int argc, char** argv) {
    imlui::testing::UiTests tests{imlui::testing::defaultConfig(argc, argv, imlui::embedded::myapp::packages(),
                                                                imlui::embedded::myapp_uitests::packages())};
    tests.registerType<myapp::Gauge>("Gauge"); // as with the Engine
    return tests.run();
}
```

`imlui_add_ui_tests(<target> [LABELS ...] [LUA_DEFINITIONS <dir>|NONE] [SNAPSHOTS <dir>] [BACKENDS <backend>...] [APP <app-target> | [SKINS <skin>...] [ICONS <pack>...]])`
links
`imlui::testing` and registers every UI test as a CTest test of its own, named `<target>/<file>::<test name>` and labelled `uitest` (plus `LABELS`): when CTest starts, it asks the
executable for its tests (`--list`), so adding a test needs no CMake change. A test's name may hold any character,
CMake's list characters `;`, `[` and `]` included. Run them with `ctest -L uitest`, or the
executable directly. `SNAPSHOTS <dir>` (relative to the current source folder) passes `--snapshots <dir>` to every
CTest: the folder of the [golden images](#screenshots), for builds that don't know the test files' source folder.
`BACKENDS tui gui` runs every test in each ([In the terminal](#in-the-terminal)).
`APP <app-target>` makes the test executable link the skins and icon packs the app's target chose, in the same order
([Designs](theming.md#designs), [Icons](theming.md#icons)), so the tests draw with the skins, the default design and
the icons the app ships, and the list is written once, in the app's `imlui_add_app(... SKINS ...)` or
`imlui_set_skins`. The app's target may be made before or after this call, in this folder or another: if it hasn't
chosen yet, the tests take its choice when it chooses. `APP` may name another UI test executable that takes its own
app's skins with `APP`: the choice passes along. The configure stops when `APP` comes with `SKINS` or `ICONS` (`APP`
is the one list), when no target of that name exists by the end of the configure, when the app chose no skins (the
error follows a chain of `APP`s to its end, and names a cycle), or when it chose `none` (a program that draws no UI). Without `APP`, `SKINS` are the skins the test
executable links, as `imlui_add_app`'s: give the app's list, in the same order (`SKINS material` for an app built with
`SKINS material`), and `ICONS` the icon packs it links besides its skins': give the app's choice too, so an icon the
app's packs lack draws as the same placeholder in the tests. Without `APP` or `SKINS` the executable keeps the skins
`imlui_set_skins` gave it before, else takes `IMLUI_SKINS` (empty by default: then the configure stops and says to add
`APP` or `SKINS`); without `ICONS`, `IMLUI_ICONS`. `SKINS none` is a configure error: UI tests draw.

`UiTests` takes the app's types like the `Engine`: `registerType<T>(name)` and `registerSingleton(name, object)` (one
object serves every test). `defaultConfig` reads the command line; the `UiTestsConfig` it returns can be changed
before constructing `UiTests` (`entry`, `width`/`height`, `maxFrames`, `storageRoot`, `snapshotDir`,
`updateSnapshots`, `snapshotOutputDir`).

What the app's host does besides registering types (creating its backend, mounting resources of its own) goes in
`setUp(fn)`: `fn(host)` runs for every test before the app loads, so every test gets a new backend and no test sees
what another left in it. The `TestHost` it gets has the `Engine`'s names (`resources()`, `registerType<T>(name)`,
`registerSingleton(name, object)`), so the app's install code can be one template both mains call, and a type or
singleton the app adds is registered in one place. `host.test()` is the id of the test being set up
(`search_test.lua::clears the search`), for the tests that need other data (an empty data folder for the tests of
one file):

```cpp
// the app's backend module
export template <class Host> void install(Host& host) {
    host.registerType<Gauge>("Gauge");
    auto backend = std::make_shared<Backend>();
    host.resources().mount("data:/", backend->dataMount());
    host.registerSingleton("backend", backend);
}

// main.cpp:          imlui::Engine engine{...}; install(engine); return engine.run();
// tests/ui/main.cpp: tests.setUp([](imlui::testing::TestHost& host) { install(host); });
```

**The app's next run.** Every test starts with an empty `ui.storage`, the app's first run. `host.store(file, contents)`
in a `setUp` puts a file there before the app loads, as an earlier run left it, so a test sees what the app does with
what it saved (a [`savedState`](lua-api.md#savedstatefile-defaults---proxy) restored, a draft shown again):

```cpp
tests.setUp([](imlui::testing::TestHost& host) {
    install(host);
    if (host.test().starts_with("next_run_test.lua::")) host.store("settings.lua", "{\n    dark = true,\n}\n");
});
```

`file` is a name as `ui.storage.write` takes it; one it would refuse fails the test. In watch mode too.

In watch mode the tests share one window: `setUp` still runs before every test (a new backend each time), and its
`host.resources()` reads what the window has mounted (the app's files, the tests', what the first test's `setUp`
mounted), so a backend that reads its fixtures in `setUp` gets them in every test. Only the first call's mounts are
kept: a later call's mounts go into a copy of the window's resources that only that `setUp` reads (the window's images
load from its resources on the background pool, so nothing is mounted while it runs). A later `setUp` that mounts what
the first didn't (another folder, another mount point) is logged once as a warning (`watch mode: setUp mounted
data:/ <- directory '...' for <test>, which isn't applied: ...`); mounting the same folder at the same point in every
`setUp`, as an app's install code does, is the normal case and silent.

### Made-up cameras and microphones

An app with a [`Camera`](elements.md#camera) or a [`Microphone`](elements.md#microphone) is tested with ones that aren't
there. Two libraries have them, apart from `imlui::testing` as each brings its feature:

```cmake
target_link_libraries(myapp_uitests PRIVATE imlui::testing_camera imlui::testing_microphone)
```

```cpp
import imlui.testing.made_up_cameras;
import imlui.testing.made_up_microphones;

tests.setUp([](imlui::testing::TestHost& host) {
    install(host);
    host.registerSingleton("madeUpCameras", std::make_shared<imlui::testing::MadeUpCameras>());
    host.registerSingleton("madeUpMicrophones", std::make_shared<imlui::testing::MadeUpMicrophones>());
});
```

Every test then starts with none and plugs in what it needs:

```lua
test("the light has a switch where there is one", function(t)
    madeUpCameras:plug { id = "back", facing = "back", maxZoom = 8, hasTorch = true, canFocus = true,
                         formats = { { width = 640, height = 480, frameRate = 30 } } }
    t:waitUntil(function() return camera.status == "running" end, 10000) -- it works in real time
    t:click("light")
    t:waitUntil(function() return madeUpCameras:controls("back").torch end)
    madeUpCameras:unplug("back")
    t:waitUntil(function() return camera.status == "missing" end, 10000)
end)
```

| `MadeUpCameras` | |
|---|---|
| `plug { id, name, facing, formats, minZoom, maxZoom, hasTorch, canFocus, canMeter, minExposure, maxExposure, photoSize }` | Plugs one in; one of the same `id` is replaced. All but the `id` may be left out: `name` is the `id`, `facing` `"unknown"`, `formats` 1280 x 720 at 30, and it can do nothing else: no zoom by itself, no light, no focus, no `exposure`, no photos of its own: `capture()` always gives the picture shown, as on a desktop. `photoSize = { width, height }` has it take them itself with `photoResolution = "full"`, as an Android camera does. |
| `unplug(id)` | |
| `setBusy(id, busy)` | Another program has it: it can't be turned on (`status` `"busy"`). One that is on stays on. |
| `setDark(id, dark)` | It is dark where it looks: `capture { flash = "auto" }` uses its light, and the picture is nearly black (see below). |
| `isOn(id)` | Whether it is on. |
| `controls(id)` | What the app has told it since it was turned on: `{ zoom, torch, focus = { x, y }, exposure, photos, flashes }`. `zoom` is the camera's own, 1 for one that doesn't zoom by itself; `focus` is the place of the picture where it focuses and measures the light, from (0, 0) at the top left to (1, 1), nil for none; `exposure` is in EV; `photos` counts those it took itself, `flashes` those of them with its flash. |

| `MadeUpMicrophones` | |
|---|---|
| `plug { id, name, default, loudness }` | Plugs one in; one of the same `id` is replaced, so this changes its `loudness` too: of the steady tone it hears, from 0 (silence) to 1, and 0.5 when it isn't said. Nobody else hears it. |
| `unplug(id)`, `setBusy(id, busy)`, `isOn(id)` | As a camera's. |

An `id` that was never plugged in is an error. The pictures have a dark left half and a light right half, at the format's
rate, so a mirrored preview is told from one that isn't; what takes them, and records them, is what runs in the app. How bright
they are, of 255, for an app that looks at them itself (a [`frameListener`](extending.md#reading-a-cameras-pictures-in-your-own-c)):

| | Left half | Right half |
|---|---|---|
| As plugged in | 60 | 180 |
| After `setDark(id, true)` | 5 | 15 |
| With its light on (`torch`, a flash), dark or not, from the fourth picture | 230 | 230 |

Without the light on, each EV of `exposure` makes them twice as bright, up to 255.

In C++ the words for `facing` and `focus` are `imlui::testing::Facing` (`Front`, `Back`, `Unknown`) and
`imlui::testing::PicturePoint`, from the same module.

**In a program with a window** (the app with made-up cameras, to look at it or to take its pictures) one object made before
`run()` does the same: the system's cameras stay out for as long as it is there. A `RecordingTrouble` too, whose methods
the program calls on the main thread.

```cpp
imlui::Engine engine{...};
imlui::testing::MadeUpCameras cameras;
cameras.plug({.id = "desk", .name = "Desk camera"});
return engine.run();
```

For cameras that these can't make up (pictures of your own, a camera that stalls) write a `camera::Backend`
([how](architecture.md#camera-feature-srcimluifeaturescamera-target-imluifeature_camera)) and give it to
`camera::setBackend()` in the `setUp`: it stays too, for the tests after it as well, until another is set or null is.

### Recordings that fail

An app that [records](features.md#recording) is tested with the system's own encoder: `camera:record()` on a made-up camera
writes a real file. That one fails is made by `RecordingTrouble`, in a library of its own that brings the recording feature:

```cmake
target_link_libraries(myapp_uitests PRIVATE imlui::testing_camera imlui::testing_recording)
```

```cpp
import imlui.testing.recording_trouble;

host.registerSingleton("recordingTrouble", std::make_shared<imlui::testing::RecordingTrouble>()); // in the setUp
```

```lua
test("what was recorded is kept when the encoder fails", function(t)
    madeUpCameras:plug { id = "desk" }
    t:waitUntil(function() return camera.status == "running" end, 10000)
    t:click("record")
    t:waitUntil(function() return camera.recordedTime > 1 end, 10000)
    recordingTrouble:setEncoderBroken(true)
    t:waitUntil(function() return t:text("message") == "The recording ended early, its video is saved" end, 10000)
end)
```

| `RecordingTrouble` | A recording that goes on | One that begins meanwhile |
|---|---|---|
| `setEncoderBroken(broken)` | Ends at its next picture: `ended` is `"failed"`, `message` `"the encoder failed"`. | The future fails: `Camera:record: the encoder failed`. |
| `setDiskFull(full)` | Ends within about a second: `ended` is `"failed"`, `message` `"the disk is full"`. | The future fails: `Camera:record: the file can't be written: the disk is full`. |

Both are as said until they are said to be `false`, and every test starts with neither. A recording that goes on leaves a
file that plays, with all that was recorded (a real encoder that fails takes up to about a second of it along); one that
begins meanwhile, or that has no picture yet (wait for `camera.recordedTime > 0`), leaves none. A GPU's encoder isn't replaced
by the one in software here, as a real one that fails in the first second is: the recording always fails. The real disk's
free space isn't looked at while there is a `RecordingTrouble`. On a system without an encoder (Linux without
FFmpeg) `RecordingTrouble` changes nothing: every `record()` fails and says what is missing, as in the app. In a browser it does nothing: the browser records there.

The library `imlui::testing` exists whichever way imlui is added: with `add_subdirectory` or `FetchContent` (as a
subproject it is built only when a target links it), and from an installed imlui (`find_package`), which ships it with
its files and the helpers.

In a file that has `using namespace imlui;`, `testing::` is ambiguous with GoogleTest's `::testing`: write
`imlui::testing::`.

### Editor support

Test files get completion, hover docs and diagnostics in the editor like the app's scripts (lua-language-server, see
[Editor support](extending.md#editor-support-lua-definitions)): `imlui_add_ui_tests` copies `uitest.lua`, the
definitions of `test`, `expect`, `t`'s methods and the matchers, into the folder of the app's Lua definitions, the one
`imlui_add_lua_definitions(<app> ... LUARC ...)` writes and the app's `.luarc.json` reads. So when the app sets up its
definitions before calling `imlui_add_ui_tests`, nothing else is needed but the names your `setUp` registers, in a file of
your own that isn't embedded (`---@meta`, then `---@type uitest.MadeUpCameras` over `madeUpCameras = nil`): a misspelled `t:clik`, a matcher that doesn't
exist or `t:wait("soon")` is underlined, and the app's own globals, ids and singletons (from `types.lua`) are known in
the test files as in the app. `LUA_DEFINITIONS <dir>` names another folder, `LUA_DEFINITIONS NONE` copies nothing.

LuaLS has no per-folder globals, so `test` and `expect` are offered in the app's scripts too, where they don't exist
at run time.

### Command line

| Option | |
|---|---|
| `--list` | Prints the tests, one id per line (`counter_test.lua::counts clicks`), and exits. |
| `--filter <pattern>` | Runs the tests whose id is `<pattern>`, matches it as a glob (with `*` or `?`), or contains it. |
| `--size <W>x<H>` | The display size in pixels (default 1280x800); with `--watch`, the window's size in dp; in the terminal, in its cells (default 80x24). Not with `--watch` in the terminal, which has a size of its own. |
| `--backend <name>` | Runs the app in a window (`gui`) or in the terminal (`tui`), of the backends the program links (default: the first). See [In the terminal](#in-the-terminal). |
| `--language <tag>` | Loads the app in that language, as `setLanguage(tag)` before its entry script would ([Translations](lua-api.md#translations)); a language the script starts with doesn't replace it. Default: English, whatever the machine's is. |
| `--platform <name>` | Loads the app as `windows`, `macos`, `linux`, `android`, `ios` or `web`: `ui.platform` is set to it before the app's entry script runs, so the app builds that platform's UI ([Platform](lua-api.md#platform)), and the test sees the same value. `native.platform()` still gives the build's own. Default: the build's own. Headless and with `--watch`. |
| `--repeat <n>` | Runs every selected test `n` times, each in a fresh state. A test that passes on some runs and fails on others is reported `[  FLAKY   ] <id> (failed k of n runs)` with its first failure, and counts as failed. Not with `--watch`. |
| `--snapshots <dir>` | The folder of `t:snapshot`'s golden images (default: `__snapshots__` in the test files' source folder). See [Screenshots](#screenshots). |
| `--update-snapshots` | Writes the golden images instead of comparing: the missing ones and those that don't match. Not with `--watch`. |
| `--watch` | Runs the tests in a window, or with `--backend tui` in the terminal, to watch them: see [Watching tests](#watching-tests). |
| `--slow <ms>` | With `--watch`: how long each action is held before it runs (default 300; `0` full speed). |
| `--max-wait <ms>` | With `--watch`: the longest a `t:wait` sleeps (default 2000). A longer wait sleeps that long, then skips the app's clock ahead by the rest: see **The clock** in [Watching tests](#watching-tests). `0` skips every wait at once; a large value sleeps every wait in full. |
| `--step` | With `--watch`: each action waits for Space or Enter. |
| `--no-pause` | With `--watch`: a failure doesn't stop the run (unattended runs). |

Exit code 0 when every test passed (or there are none), 1 when one failed, a filter matched nothing or a watched run
was stopped, 2 for a bad option (`--slow`, `--max-wait`, `--step` and `--no-pause` without `--watch` are, and `--size`
with `--watch` in the terminal). The output reads like GoogleTest's:

```
[==========] Running 3 UI tests.
[ RUN      ] counter_test.lua::counts clicks
[       OK ] counter_test.lua::counts clicks (10 frames)
[ RUN      ] counter_test.lua::the label follows the count
test:/counter_test.lua:19: expected "Count: 2", got "Count: 1"
[  FAILED  ] counter_test.lua::the label follows the count (9 frames)
```

### Test files

Every `test:/**/*_test.lua` is a test file; other `.lua` files there are not, and serve as helpers: `require "steps"`
in a test file finds `steps.lua` (or `steps/init.lua`) next to it, then at the root of `test:/`, before the app's
modules. A helper is loaded once per test, with the test files' globals (`expect`, the app's names). Test ids are the
file's path below `test:/` and the test's name. A file that doesn't load is reported as one failing test named after
the file.

## Writing tests

A test file's free names resolve like a UI script's: the app's globals (`counter` when the app's script assigned
`counter = state { ... }`), its app-level element ids, `ui.*`. Globals the test file assigns stay in the test file.

| | |
|---|---|
| `test(name, fn)` | Registers a test: `fn(t)` runs it. Names are unique in a file. Only at the file's top level. |
| `test.skip(name, fn)` | A test that doesn't run. |
| `test.only(name, fn)` | When a file has any, only those run. |
| `expect(value, label?)` | An expectation; `label` prefixes its failure messages. |

### Targets and waiting

A **target** is an element, the id of an app-level element (`"increment"`), or a [query](#finding-elements)
(`{ type = "Button", text = "Play" }`), which finds an element by what it is and shows, also one a delegate or a
component built (`ids.save`, where the component's `ids` are reachable, works too).

Every action renders a frame first, so the screen shows what the test just changed, and then **waits** for its
target to be on screen, up to `t.timeout` (1000 ms of the simulated clock, settable per test): an element that a
click makes appear can be clicked by the next line. A target that doesn't appear fails the test with
`element 'save' is not on screen (no app-level element has this id) after 1000 ms`. "On screen" means
[`rectOf`](lua-api.md#element-ids) has a rect for it: rendered on the last frame, not culled out of view nor on a
hidden page.

### `t`

| Method | |
|---|---|
| `t:frames(n?)` | Renders `n` frames (1). |
| `t:wait(ms)` | Lets `ms` milliseconds pass without rendering (timers due by then fire), then renders a frame. A frame the app asked for right away is rendered first, within the `ms` (when they hold a frame, 1/60 s; **Time** in [How it runs](#how-it-runs)). In watch mode a wait longer than `--max-wait` (2 s) sleeps that long and skips the rest ([Watching tests](#watching-tests)). |
| `t:waitUntil(fn, timeoutMs?, message?)` | Renders frames until `fn()` is truthy, and returns its value; fails after `timeoutMs` (2000). |
| `t:rect(target, timeoutMs?)` | The target's rect, `{ x, y, width, height }` in dp from the window's top-left. |
| `t:find(target, timeoutMs?)` | The element a [query](#finding-elements) (or an id) names, waiting for it like an action. |
| `t:findAll(query)` | Every element the query matches, in tree order, after a frame (no wait). |
| `t:count(query)` | `#t:findAll(query)`. |
| `t:click(target, opts?)` | A left click at the target's center, or `opts.x`, `opts.y` dp from its top-left: move, press, release, a frame each. |
| `t:doubleClick(target, opts?)` | Two clicks. |
| `t:hover(target, opts?)` | Moves the mouse over it. |
| `t:drag(from, to, opts?)` | Presses on `from`, moves to `to` (a target, or `{ dx =, dy = }` in dp) in `opts.steps` (5) moves, releases. `opts.touch`: with a finger, which holds still for 500 ms first (so it drags a [`dragValue`](elements.md#drag-and-drop) in a scrolling list); `opts.hold` sets those ms, for the mouse too. `opts.during()` is called before the release: `{ during = function() t:press("Escape") end }` cancels the drag. |
| `t:drop(target, content, opts?)` | Drops `{ files = { paths } }` or `{ text = "..." }` from another program on the target: over it for a frame, then `opts.during()`, then the drop. `nil`: it leaves again without a drop. The files needn't exist. |
| `t:scroll(target, dy, opts?)` | Turns the wheel over it by `dy` notches (positive scrolls down). |
| `t:press(combo, ...)` | Presses and releases each key combination in turn: `"Enter"`, `"Ctrl+S"`, `"Shift+Tab"`. Keys are ImGui key names, as for `native.injectKey`; modifiers `Ctrl`, `Shift`, `Alt`. |
| `t:type(text)`, `t:type(target, text)` | Types `text` (into the focused item, or clicks `target` first). |
| `t:fill(target, text)` | Clicks `target`, selects all and types `text`, replacing what was there. |
| `t:prop(target, name)` | The value of a prop as the element shows it: a binding is called and a `bind(t, k)` read, as the renderer reads them (the prelude's own reading, `ui.__resolve`). A choice's selected option is its `value` (`t:prop({ type = "ComboBox" }, "value")`: the option's value, not its text or position). For a prop whose value is itself a function (`onClicked`, a `model` function), read the field instead. Doesn't render; a query that doesn't pick one element yet is waited for. |
| `t:text(target)` | `t:prop(target, "text")`, or without a `text` the first positional string (`Text { "Hi" }`). A `Text` with `spans`: their texts, one after the other (the `text` of a query too). |
| `t:resize(width, height)` | Resizes the window to `width` x `height` dp and renders until the app is laid out at that size (the headless display; in watch mode the real window, which fails when it can't be that large; [in the terminal](#watching-in-the-terminal) the app alone). The app's own writes to `window.width` and `window.height` resize the headless display too. Every test starts at the runner's size (`--size`). |
| `t:setDate(when, opts?)` | Sets the wall clock (`os.time`, `os.date`; see **Time** in [How it runs](#how-it-runs)): `when` is the Unix time, or a date `"YYYY-MM-DD"`, `"YYYY-MM-DDTHH:MM"` or `"YYYY-MM-DDTHH:MM:SS"` (a space for the `T` too) in the zone's local time, or with a zone of its own after it (`"Z"`, `"+01:00"`, `"-0530"`); `nil` keeps the instant. `opts.utcOffset` (seconds east of UTC) is the time zone from then on, `opts.zone` the name `%Z` shows (default `"UTC"`, `"UTC+01:00"`, ...). It goes on moving with the app's clock. Each test starts at 2026-01-15 12:00:00 UTC, in UTC. The app's entry script ran before the test, at the default date. |
| `t:quit()` | What the app does when it quits: its [`onQuit`](lua-api.md#onquitfn---stop) callbacks run in order, then every [`savedState`](lua-api.md#savedstatefile-defaults---proxy) is written, by the engine's own code. The window and the app's state stay and the test goes on: see [What an app saves when it quits](#what-an-app-saves-when-it-quits). Once per test. |
| *(a phone's lifecycle)* | No `t:` action: `native.injectLifecycle("background")` (or `"foreground"`, `"lowMemory"`, `"terminating"`; a second argument delays it, in ms of the simulated clock) runs the app's [`onBackground`](lua-api.md#onbackgroundfn-onforegroundfn-onlowmemoryfn---stop) hooks and imlui's pending saves before the next frame (`t:frames(1)`), as the app does on a phone; then check what it saved with `ui.storage.read`. Frames go on as the test renders them: the harness has no background state. In watch mode too: the injected event runs the app's part alone (`EngineConfig::injectedLifecycleKeepsFrames`), so the window keeps rendering between a background and a foreground. |
| *(a phone's bars)* | No `t:` action: `native.injectSafeArea(top, right, bottom, left)` (dp) gives the app the [safe area](elements.md#the-safe-area) of a phone from the next frame on, and `t:frames(1)` lays it out there; `t:resize(411, 914)` with `native.injectSafeArea(48, 0, 24, 0)` is a portrait phone with gesture navigation. `t:resize(914, 411)` with `native.injectSafeArea(24, 48, 0, 48)` is the same phone in landscape, its camera cutout on the left and three-button navigation on the right (a [`NavigationSuite`](elements.md#navigationsuite) shows its rail there). Each test starts without. |
| *(a phone's keyboard)* | No `t:` action: `native.injectKeyboard(300)` brings up an [on-screen keyboard](elements.md#the-on-screen-keyboard) 300dp high from the next frame on: the content lays out above it, and the field being typed in (`t:click` it first) scrolls into view, as on a phone; `native.injectKeyboard(nil)` takes it down. Each test starts without. |
| *(a phone's settings)* | No `t:` action: the runner records [`openAppSettings(name)`](lua-api.md#permissions) instead of opening the OS's settings page (`native.injectOpenAppSettings(true)`, on for every test, headless and in watch mode), and it returns `true`. `native.openedAppSettings()` is what it was asked for, oldest first (`{ "location", false }`: `false` for no name); each test starts with an empty list, and `native.injectOpenAppSettings(true)` empties it. `native.injectOpenAppSettings(false)` would open the real page again. A name it doesn't know still raises. |
| *(the gallery)* | No `t:` action: [`saveToGallery()`](lua-api.md#saving-to-the-gallery) puts it in a temporary folder of the test's (the runner calls [`native.injectGallery`](lua-api.md#native) for every test of an app with `FEATURES gallery`), where an `Image` or a `Video` finds it by its `path`. `native.savedToGallery()` lists what was saved: `{ path, name, album, size }`. A file has to be there, as in the app, and with `move = true` it is gone from its place afterwards. |
| *(file dialogs)* | No `t:` action: [`pickFile()`](lua-api.md#file-dialogs-and-the-users-files) and the others show nothing and wait for the test (`native.injectFileDialogs(true)`, on for every test of an app with `FEATURES filedialogs`). `native.openFileDialog()` is what was asked for (`{ kind = "save", name = "notes.txt", filters = {...} }`, `nil` when none is open), `native.answerFileDialog(path)` picks a path, or a list of them; `native.answerFileDialog(nil)` cancels, `native.answerFileDialog(nil, "why")` fails. The same in the terminal. A test that wants [imlui's own picker](terminal.md#file-dialogs) there calls `native.injectFileDialogs(false)` first, and drives it with keys and clicks; its buttons are found with `within = { type = "Dialog", has = { type = "ListView" } }`. (In a window that would open the system's.) |
| *(clipboard)* | No `t:` action: a test sets and reads [the clipboard](lua-api.md#clipboard) with the same functions as the app (`setClipboardText("x")`, then `t:press("Ctrl+V")` in a field). It is the test's own (`native.injectClipboard(true)`, on for every test), never the user's, and starts empty. |
| `t:snapshot(name, opts?)` | Renders a frame and compares it, whole or `opts.target`'s rect, with its golden image: see [Screenshots](#screenshots). |
| `t:screen(target?, timeoutMs?)` | The screen as text, or the part of it `target`'s rect covers: [in the terminal](#in-the-terminal) only. |
| `t:expectError(text, fn)` | Runs `fn(t)` and a frame, expecting the app to report a script error containing `text` (a handler or binding that raises, `ui.reportError`): it doesn't fail the test, and its messages are returned. The test fails when none comes, or when another error does. |
| `t:log(...)` | Logs at info level, prefixed with the test's name. |
| `t:fail(message)` | Fails the test. |

`t`'s methods are called from the test function itself (not from a timer, a handler or an `async` function), since
each one renders frames.

### What an app saves when it quits

`t:quit()` runs the app's end as the engine does once its loop is over: the [`onQuit`](lua-api.md#onquitfn---stop)
callbacks in the order they were added, then the [`savedState`](lua-api.md#savedstatefile-defaults---proxy)s, with what
the callbacks changed. The window and the state stay, so the test then reads what was saved, `window` and the elements:

```lua
test("the draft and the settings are kept", function(t)
    t:type("editor", "Dear Ann")
    t:click("darkMode")
    t:quit()
    expect(ui.storage.read("draft.txt")):eq("Dear Ann")
    expect(ui.storage.read("settings.lua")):contains("dark = true")
end)
```

- **An error in a callback** is reported, the other callbacks and the saves still run, and the test fails there, before
  its next line. `t:expectError("disk full", function() t:quit() end)` expects one.
- **Once per test**: an app quits once, so a second `t:quit()` in the same test fails it. The next test is an app of its
  own, which can quit again.
- **It renders no frame**, and doesn't close anything: `t:frames`, `t:click` and the rest work after it. A change to a
  `savedState` made after it is saved as any other (1 second later).
- **In `--watch`** the engine's own function runs, between two frames, which also saves the window of an
  `ApplicationWindow { persist = true }`. The callbacks don't run again when the run ends.
- To test how the app starts with what it saved, [store the files](#setting-it-up-in-an-app) in a `setUp`.

### `expect`

Matchers return the expectation, so they chain. A failure points at the test file's line (in a helper function: the
helper's line) and shows both values: `expected 3, got 2`.

| Matcher | Passes when the value |
|---|---|
| `:eq(x)`, `:ne(x)` | equals `x` (tables compared by content) / doesn't |
| `:truthy()`, `:falsy()` | is neither `nil` nor `false` / is |
| `:near(x, eps?)` | is a number within `eps` (1e-6) of `x` |
| `:gt(x)`, `:ge(x)`, `:lt(x)`, `:le(x)` | compares so with `x` (numbers, or strings) |
| `:contains(x)` | is a string containing `x`, or a table holding an item equal to `x` |
| `:matches(pattern)` | is a string matching the Lua pattern |
| `:raises(text?)` | is a function that raises when called (with `text` in the message): an error the test's own call raises |
| `:visible(timeoutMs?)`, `:hidden(timeoutMs?)` | is a target on screen / not on screen, waiting up to `t.timeout` (a query: picks one element on screen / matches none on screen, or fewer than its `index`) |

### Finding elements

Elements a delegate builds (a `Repeater`'s or `ListView`'s rows, a grid's cards) have no app-level id, and their ids
are in the delegate's scope. A **query** finds them, and any other element, by what it is and shows:

```lua
t:click({ text = "Portal 2" })                                     -- the element that shows "Portal 2"
t:click({ id = "play", within = { type = "Row", has = { text = "Portal 2" } } }) -- the Play button of that row
expect(t:count({ type = "Text", within = "list" })):eq(3)
expect({ textContains = "Saved" }):visible()
local rows = t:findAll({ id = "name" })                            -- a delegate's Text { id = "name" }, in every row
```

A query is a plain table (an element table has a `__type`; a query has no metatable). Every key is optional, with
at least one of `type`, `id`, `text`, `textContains`, `within`, `has`, `where` (`index`, `hidden` and `part` pick
among those); an unknown key fails the test.

| Key | Matches an element |
|---|---|
| `type = "Button"` | of that type (`__type`; a component's instance is its root's type). |
| `id = "name"` | whose `id` prop is that, in whatever scope: app level, a component's, a delegate's. |
| `text = "Save"` | that shows exactly that text: its `text` prop (a binding is called or a `bind` read, as `t:prop` does; one that raises shows none), else its first positional value (`Text { "Hi" }`, `Button { "Play" }`); a number as `tostring` writes it. Not a `label` or `title`. |
| `textContains = "Sav"` | whose text has that substring (plain, not a pattern). |
| `within = target` | under that element: an element, an app-level id, or a query (which must pick one element). |
| `has = query` | with an element under it that the query matches (no `within` or `index` in it): the row that shows a text. |
| `where = fn` | for which `fn(element)` is truthy. |
| `index = n` | Picks the `n`th match (1-based) in tree order, instead of the only one. |
| `hidden = true` | Elements not on screen match too (see below). |
| `part = "action"` | The rect of a named part of the element instead of its own: the snackbar's `"action"` and `"close"` buttons (`t:click({ type = "Snackbar", part = "action" })`), a list item's button on its [`trailingIcon`](elements.md#listitem) (`"trailing"`), a hint of a [`KeyHints`](elements.md#keyhints) (its text), a date picker's days and buttons ([`"open"`, `"2026-12-24"`, `"ok"`](elements.md#datepicker)), the controls of a [`Video`](elements.md#video) or an [`AudioPlayer`](elements.md#audioplayer) (`"play"`, `"position"`, `"mute"`, `"volume"`, and a video's `"subtitles"` and `"fullscreen"`). An element whose part isn't on screen counts as not on screen. |

**Which element.** Where a target is taken (every action, `t:rect`, `t:prop`, `t:text`, `t:find`,
`expect(...):visible()`) a query must pick one element: the action waits, as for an id, until exactly one element
matches (or the `index`th exists) and is on screen. When none does it fails with why, listing a few of them:

```
t:click: 6 elements match { type = "Button" } after 1000 ms: Button#increment "Increment", Button#explode "Fail", Button#pick "Pick", Button#pick "Pick", Button#pick "Pick", ... (1 more); narrow the query or pick one with index
t:click: no element on screen matches { text = "Late" } after 1000 ms (1 off screen do: Button#late "Late"; hidden = true finds them)
```

**Tree order** is the order the renderer draws siblings in, depth first (an element before its children): a window's
`menuBar`, a `header`, the children an inline container shows (a `Repeater`'s delegates in model order, a `Loader`'s
or `Responsive`'s item), the positional children, a `NavigationSuite`'s `content`, `otherwise`, a context `menu`. A
`ListView`'s delegates come in the order they were laid out on the last frame (top to bottom, then left to right).

**On screen.** Only elements rendered on the last frame match (`rectOf` has a rect for them), so an `If`'s other
branch, a page that isn't shown, a `Responsive`'s other classes and the rows a `ListView` built but scrolled out of
view don't, unless `hidden = true`. A `ListView` builds only the rows in view (and keeps a few more): a row never
scrolled to doesn't exist, even with `hidden = true`; scroll it into view first (`t:scroll`).

**Overlays** are drawn above the app in windows of their own, not laid out, but they record where they show, on every
frame they are drawn, so they are on screen like any element: an open `Dialog` (its popup window; what is in it is
laid out and found too), an open `ModalNavigationDrawer` or `BottomSheet` (its sheet's content region) and the snackbar while it shows
(the bar; its action and close buttons as the parts `"action"` and `"close"`). So `t:click({ type = "Snackbar", part
= "action" })` clicks the action through hit testing as a user does, and `{ type = "Button", text = "Delete", within
= { type = "Dialog" } }` finds a dialog's button, without `hidden = true`. A menu's items (`Menu`, `MenuItem`, a
context `menu`) are laid out in their popup and found while it is open. A skin of an app's own records the snackbar's
parts if its `snackbar()` fills `SnackbarResult`'s rects (the built-in Material and Fluent skins do); a dialog's and a
drawer's are recorded whatever the skin draws. Animated overlays move while they slide in: a test that clicks into one
on the frame it opens may click beside what moved, so let it settle first (`t:wait(300)`), as for any animation.

Elements that show nothing of their own have no rect: inline containers (`Repeater`, `If`, `Loader`, `Responsive`), a
closed dialog, drawer or snackbar, and the non-visual elements that aren't overlays (`ApplicationWindow`, `Window`,
`MenuBar`, `Timer`, `ImGuiDemo`; what they hold is laid out and found): find those with `hidden = true`.

**What is walked.** The walk starts at the app's root (what the entry script returned; the runner sets
`uitest.root`) and the overlays (`ui.__overlays`: the snackbar, not the watch mode's own overlay), and goes through
everything the DSL holds as children: positional children, `menuBar`, `header`, `content`, `otherwise`, `menu`, a
`Repeater`'s delegates, a `ListView`'s built delegates, a `Loader`'s item, a `Responsive`'s classes, so also what
components and delegates built. It reads the element tables (`rawget`) and calls nothing but `text` bindings (and
`where`): it builds no delegate and changes nothing. Something a C++ element draws from a prop that isn't an element (a
combo box's items, a tooltip) isn't an element and isn't found. The walk runs only when a test asks (once per frame
while an action waits for its target), costs the app nothing, and looks up the rect of each element that matches the
other keys (`rectOf`, a walk over the layout cache): narrow queries are cheaper.

## Screenshots

`t:snapshot(name, opts?)` renders a frame, draws it on the CPU and compares it with a golden image, a PNG kept with
the test files. It fails when they differ, naming how much and where the images are, or when there is no golden image
yet. Headless and deterministic: the same frame gives the same pixels on every machine, so the golden images can be
committed and checked by CI without a GPU. (A capture of the real window, as the GPU drew it, is another thing:
[`screenshot(path)`](lua-api.md#screenshots) in a script, `--screenshot <png>` on the
[command line](getting-started.md#command-line). Both write their PNGs with the same encoder.)

```lua
test("the empty list shows a hint", function(t)
    t:resize(400, 300)                          -- a small window: small PNGs
    t:snapshot("empty")                         -- the whole window
    t:click("add")
    t:snapshot("row", { target = "firstRow" })  -- one element's rect: what else changes doesn't matter
end)
```

| Option | |
|---|---|
| `target` | Compares only this target's rect (in the frame taken), waiting for it as an action does. More robust than the whole window: a change elsewhere doesn't break it. |
| `timeout` | How long to wait for the target, in ms (`t.timeout`). |
| `tolerance` | How far a channel (0..255) may be off before a pixel counts as different (2). |
| `maxDiffRatio` | The share of pixels that may differ, 0..1 (0.001: 0.1 %). `tolerance = 0, maxDiffRatio = 0` asks for the exact image. |

**Where the images are.** The golden image of snapshot `name` in test `<file>::<test>` is
`__snapshots__/<file without .lua>/<test>-<name>.png` in the test files' source folder
(`tests/ui/__snapshots__/counter_test/counts_clicks-label.png`); in the test's name, every character other than
letters, digits, `.`, `-` and `_` becomes `_`. A snapshot's name is made of those characters, and a test takes each
name once. Two tests of a file whose names differ only in such characters or in case (`a b` and `a/b`) would share an
image: the second one of a run to take it fails and names the first (a CTest runs one test alone and can't see it, so run
the whole executable after adding snapshots). The folder is the source folder of the package mounted at `test:/`, which a dev build knows
(`IMLUI_DEV_PATHS`); a build without it (`clang-ship`) needs `--snapshots <dir>`, which
`imlui_add_ui_tests(... SNAPSHOTS <dir>)` passes to every CTest, or `UiTestsConfig::snapshotDir`. The golden images
are read from and written to that folder directly, not through the test package (read-only, and it needn't include
them: a manifest with `include = "**/*.lua"` leaves them out).

**When it fails**, the image taken (`<name>.actual.png`) and a diff (`<name>.diff.png`: the differing pixels red over
the golden image faded) are written in the build tree, in `<executable name>-snapshots/<file>/` next to the executable
(`UiTestsConfig::snapshotOutputDir`), and the message names them:

```
test:/counter_test.lua:12: t:snapshot "label" doesn't match its golden image: 56 of 720 pixels (7.778%) differ by
more than 2/255 (the most: 213/255); 0.100% may
  golden: .../tests/ui/__snapshots__/counter_test/counts_clicks-label.png
  actual: .../build/bin/myapp_uitests-snapshots/counter_test/counts_clicks-label.actual.png
  diff:   .../build/bin/myapp_uitests-snapshots/counter_test/counts_clicks-label.diff.png
  (run the tests with --update-snapshots to accept the new image)
```

A missing golden image fails the same way (with the image taken). **`--update-snapshots`** writes the golden images
instead: the missing ones and those that don't match (one that matches within the tolerance is left alone, so its
file doesn't change for nothing); the snapshots pass, and each file written is printed (`[ SNAPSHOT ] wrote ...`).
Look at the new images, then commit them: `myapp_uitests --filter counter_test --update-snapshots`.

**What is drawn**: ImGui's draw data as the GPU renderers draw it (imgui_impl_opengl3 is the reference): the
triangles with their vertex colors, the font atlas and the images (bilinear sampling, clamped to the edge), each draw
command's clip rect, blended `src * a + dst * (1 - a)`, over opaque black. The PNGs are RGB. What isn't covered: what
the GPU does beyond that (its exact rasterization and filtering: a GPU's pixels differ from these a little at edges),
an `Image { smooth = false }`'s nearest sampling (a backend callback: drawn bilinear here), the window's OS frame, and
the display's DPI scale (headless is 1). Compare the GPU renderers with each other by hand with
`tests/compare_renderers.ps1`.

**Determinism.** The rasterizer decides coverage in integers: vertices snapped to 1/256
pixel, 64-bit edge functions with the top-left fill rule (an edge two triangles share draws each pixel once); colors,
texture coordinates (1/256 texel), the bilinear weights and the blend are integer arithmetic too. Its few float
operations are single IEEE operations with contraction into fused multiply-adds turned off, so ARM and x64, Debug and
Release give the same pixels. ImGui must make the same draw data too: the harness uses the bundled fonts (never the
system's), a DPI scale of 1 and the simulated clock (a caret's blink, an animation's progress are the same every run).
What could still differ across platforms is ImGui's own float math (glyph rasterization, anti-aliased shapes), which a
compiler may contract differently on another CPU: the tolerance absorbs a level or two.

**Watch mode** takes no screenshots: `t:snapshot` renders a frame and logs that it skipped the comparison (the
window's own DPI scale, fonts and GPU would make other pixels, and a terminal has its own size). `--update-snapshots`
doesn't go with `--watch`.

How the snapshots are taken: [Inside the UI test runner](development.md#inside-the-ui-test-runner).

## In the terminal

An app that runs [in a terminal](terminal.md) is tested there with the same files: `--backend tui` (the default when
the program links that backend alone) runs each test in the terminal's cells, 80 x 24 unless `--size` says otherwise,
with its skin and without a terminal. The actions, the queries and `expect` work as in a window: clicks are by element,
so the cells don't show in the tests.

```cmake
imlui_add_app(my_tool main.cpp BACKENDS gui tui SKINS material terminal)
add_executable(my_tool_tests tests/ui/main.cpp)
imlui_add_resources(my_tool_tests src/resources/resources.lua NAME my_tool)
imlui_add_resources(my_tool_tests tests/ui/resources.lua NAME my_tool_tests)
imlui_add_ui_tests(my_tool_tests APP my_tool BACKENDS gui tui)
```

`BACKENDS` with several makes a CTest of every test in each: `my_tool_tests/gui/<id>`, `my_tool_tests/tui/<id>`.

What the terminal shows can be read too:

```lua
test("the list fits a small terminal", function(t)
    if not inTerminal then return end
    expect(t:screen()):contains("Ctrl+Q quit")       -- the whole screen: a line per row, no trailing spaces
    expect(t:screen("status")):eq("3 of 41")         -- an element's rows and columns
    t:snapshot("list")                               -- __snapshots__/<file>/<test>-list.txt
end)
```

`t:snapshot` compares the text exactly (`tolerance` and `maxDiffRatio` are for pixels) with a `.txt` file, readable in a
diff, next to the window's `.png`; when they differ the message shows the rows. Colors aren't in either. `t:resize`
takes dp as everywhere: a cell is 8 x 16. `--watch` runs the tests [in the terminal itself](#watching-in-the-terminal).

## Watching tests

`--watch` runs the same tests in a real window, so you can see what they do: the app as it ships, with the test's
pointer, its target and a caption drawn over it. An app for the terminal is watched
[there](#watching-in-the-terminal).

```
myapp_uitests --watch                       # every test, each action held 300 ms
myapp_uitests --watch --filter counter --slow 1000
myapp_uitests --watch --step                # Space or Enter performs the next action
```

The tests run one after another in one window, through the `Engine` as the app runs: before each test the Engine
reloads (a new Lua state with the app loaded, as headless; `ui.storage` emptied; ImGui's focus and active item
cleared, since the ImGui context, unlike headless, stays from test to test). The window has the size `--size` gives
(1280x800 dp by default, kept inside the screen's work area). The console output and the exit code are the headless
ones; the frame counts differ (real frames at the monitor's rate).

**How a test starts.** As headless, the test function starts before the app's first frame: its code up to its first
wait (`t:frames`, `t:wait`, `t:waitUntil`, an action or an `expect` that waits for its target) runs right after the
app's entry script, so what it sets there (`native.injectPermission(...)`, a fake service's knob) is in place when the
app's first frame runs its zero-delay timers and starts its first load. The steps after that come from the frames.

**What is drawn**, above everything (ImGui's foreground draw list):

- the test's **pointer**, a ring at the injected position, filled while the button is down, with a ripple on each
  press (where the OS can't move the real pointer, it is the only one that shows where the test points);
- the action's **target** outlined, while the action is held and briefly after it;
- a **caption strip** along the bottom: `[2/9]`, the test's id, the current action (`click "increment"`,
  `type "Ann" into "name"`, `press Ctrl+S`, `drag "a" to (+40, +0)`), a long wait (`wait 14 min (skipping ahead)`,
  then `wait 14 min (skipped ahead)` for a second and a half, or until the next action), `passed` / `failed` at its
  end, and the keys you can press;
- after a **failure**, a panel with the message and a Continue button.

In a terminal (`--backend tui`) the same is drawn in whole characters: the target's cells get an orange tint, its text
still readable; the pointer is one cell, `○`, and a red `●` while the button is down and for a moment after; the
caption is the last row (over the app's own), where a long test id loses its file name first, then is cut with
`...`, and a narrow terminal shows no keys; the panel is a box that leaves the target visible where it can, its
message cut when the rows are few (the report has all of it).

**Keys** (the app gets none of the keyboard while the run lasts):

| Key | |
|---|---|
| Space, Enter | With `--step`: performs the next action. After a failure: continues with the next test (not in the panel's first moment, nor while the key is still held from before). |
| Escape | Stops the run: the test in progress is reported `[ STOPPED  ]`, the rest don't run, exit code 1. Closing the window does the same. |

A Lua loop that never yields can't be stopped with Escape or Ctrl+C, as the keys are read between frames: end the
program (in a terminal on Windows with Ctrl+Break).

**Pacing.** `--slow <ms>` holds each action that long before it runs, its target outlined and the pointer gliding
there, and leaves a passed test on screen as long. `--slow 0` runs at full speed (a frame per step, as fast as the
monitor refreshes). `--step` holds each action until you press Space or Enter. The waits a test makes (`t:frames`,
`t:waitUntil`, an action waiting for its target) are never slowed down, and a `t:wait` longer than `--max-wait` is cut
short (below).

**Failures.** A failed test stays on screen as it failed: its message in the panel, the last target outlined, the
mouse given back to you so you can look around (hover, scroll; the keyboard still goes to the hotkeys). Enter or the
panel's Continue button goes on with the next test; closing the window stops the run. `--no-pause` goes on at once,
for unattended runs (the `gl` CTests run so): its window also opens without taking the focus, so it doesn't take the
keyboard or the pointer of whoever works meanwhile.

**Real input.** While a test runs, the real mouse, touch, pen and keyboard don't reach the app: an SDL event filter
drops them (keeping the hotkeys), so ImGui sees only what the test injects. Injected input also owns ImGui's mouse
against what ImGui's SDL backend reads of the OS pointer on its own each frame (its position when the window has the
focus and the pointer is outside it; the viewport it is over, with multi-viewports on), so where the real pointer is
doesn't change what a test clicks, with `viewports = true` too (see
[Development](development.md#scripted-ui-tests)). While the window has the focus, the OS pointer is still confined to
it and moved to the test's pointer, so you see it move to what is clicked (Alt+Tab or Escape gets it back); without
the focus it is left alone.

**Multi-viewports.** An app with `viewports = true` runs its watched tests with multi-viewports on, as it ships
(`ui_tests.watch_viewports` checks clicks so). Headless runs have no OS windows, so the flag changes nothing there:
queries, `t:hover`, screenshots and the rest see the app window alone either way.

**The clock is real, except in long waits.** Timers, animations and `ui.time()` run on wall time: `t:wait(2000)` takes
two seconds, and `t.timeout` and `t:waitUntil`'s timeout are wall time too. The pinned wall clock (`os.time`,
`os.date`) starts at the same date as headless and moves with it, so the date is the same while the seconds run as
they do. The time an action is held (`--slow`, `--step`) isn't part of them: an action is held after its target was
found and before its input. A test that depends on how many frames fit in a time (rather than on waiting for a
condition) can behave differently than headless.

A `t:wait(ms)` longer than `--max-wait` (default 2000 ms) **skips ahead**: it sleeps `--max-wait` for real, so you see
time pass and read the caption (`wait 14 min (skipping ahead)`), then the app's clock jumps by the rest of the wait at
once, and the frame at the wait's end renders, as headless. The jump moves everything on the app's clock:
`ui.time()`, the pinned `os.time`/`os.date`, the timers (`setTimeout`, `setInterval`, `sleep`, `Timer`, C++ main
timers), frame requests, a snackbar's time on screen, an element's exit. The timers due by then fire as they do after
headless `t:wait`: once each, in the order they came due, at that frame (an interval due many periods ago fires once
and skips the missed ones, as for any late frame). ImGui's `DeltaTime` (`ui.deltaTime()`) of that frame stays the real
time between frames, so animations that step by it don't leap; those timed on the app's clock end. So a test that
waits 15 minutes for a refresh timer ("every 15 minutes") takes a few seconds to watch instead of half
an hour. 2 seconds is longer than what a test waits for an animation, a debounce or a transition to settle (those
stay real and look natural) and short enough that a skipped wait doesn't look like a hang. `--max-wait 0` skips every
wait at once; a large value (`--max-wait 3600000`) sleeps every wait in full. The clock never goes back: it stays
ahead for the rest of the run (each test's wall clock starts at the default date again).

`t:waitUntil`, `t.timeout` and the actions' wait for their target never skip: they wait for a condition, usually
background work (a download, a thread) that takes real time, and skipping the clock would only make their timeouts run
out sooner. A `t:waitUntil` whose condition comes true only after a long timer therefore takes that long to watch (and
needs a timeout that long): let the time pass with `t:wait` first, then `t:waitUntil` the outcome.

**Lifecycle events.** `native.injectLifecycle` runs the app's part (the hooks, the pending saves) before the next
frame and the frames go on, as headless: the window doesn't go to the background, so a test that renders frames
between `"background"` and `"foreground"` runs as it does headless. In an app, the same call goes through the window
as a phone's event (no frames until the foreground).

**Platforms.** Only SDL and ImGui are used. Where SDL can't move the OS pointer (Wayland), the drawn pointer shows
where the test points; the backend doesn't read the global pointer there either, so nothing else is needed. Where
the window manager ignores the request not to take the focus, an unattended run behaves as an attended one.

Queries walk from `uitest.root`, which the driver sets to the app's root as the headless runner does.

### Watching in the terminal

With `--backend tui` (or in a program that links that backend alone) `--watch` runs the tests in the terminal it is
started in. All of the above holds, with these differences:

- **Input.** The terminal's keys and mouse are kept from the app as a window's are, and given back the same way after a
  failure. Ctrl+C stops the run, as Escape does.
- **The report comes at the end.** The app's picture is on the terminal while the tests run, so what the runner prints
  waits, and is printed whole once the screen is given back: after the last test, after Escape or Ctrl+C, after an
  exception of the app's C++ code, and when the terminal couldn't be used at all. It waits with the output redirected to
  a file too. So does the log, of which the last 1000 messages are kept. The exit codes are the same.
- **A process that dies loses the report** (a crash, `abort()`, `exit()`, Ctrl+Break, its terminal's window closed), and
  the log that waited: the terminal then shows the name of the test that ran.
- **The size is the terminal's**, not the 80 x 24 cells of a headless run: `--size` is an error here, and a test that
  counts rows or needs something in view may go differently than headless. Make the terminal 80 x 24 for the same
  picture.
- **`t:resize`** can't change the terminal's size. The app alone gets the size asked for, until the next test: it is
  shown from the top left corner, and what doesn't fit in the terminal isn't seen. The caption and a failure's panel
  stay in view.
- **`t:screen`** reads the app's text, without what the watch mode draws over it. `t:snapshot` is skipped, as in a
  window.

How watch mode drives the app: [Inside the UI test runner](development.md#inside-the-ui-test-runner).

## Flaky tests

A test is deterministic as long as it waits for outcomes instead of assuming moments. Every test gets a fresh Lua
state, backend and storage, the clock is simulated and the fonts are bundled, so what can still vary between runs is:

- **Work on other threads.** A worker finishes when it finishes: `expect(backend.loading):truthy()` right after
  starting a scan races it (the scan may be over before the next frame). Wait for the outcome (`t:waitUntil`), or
  count what happens on the main thread (`connect(backend, "onLoadingChanged", ...)` sees a scan start at the call).
- **The real clock in watch mode.** Waits are wall time there: a busy machine can make a watched run fail where the
  headless one passes.
- **`pairs` order.** Lua orders a table's keys differently in every state: code (the app's or the test's) that relies
  on the order of `pairs` can differ between runs. Use arrays, or sort.
- **The app's own randomness** (`math.random` is seeded anew in every state, from the real time in seconds: tests run
  in the same second often get the same numbers, so a test can't count on them differing either).

The date isn't one of them: `os.time` and `os.date` are pinned (see **Time** in [How it runs](#how-it-runs)).

Before committing a new test, run it a few times: `--repeat 20 --filter <id>`, or with CTest
`ctest -L uitest --repeat until-fail:20`.

## The library underneath

`imlui::testing` also exports the headless harness the runner is built on, `imlui::testing::HeadlessFrame`
(`import imlui.testing;`), for C++ tests of an app's own element types; imlui's own tests use it through
`tests/support/` (see [Development](development.md#the-headless-frame-harness)); and the CPU rasterizer of its
frames, `imlui::testing::rasterize(drawData, textures)` (`imlui.testing.rasterizer`), with `encodePng`/`decodePng`
(`imlui.testing.png`), for C++ tests that check pixels; and the skin test kit (`imlui.testing.skin_tests`), the
checks every skin passes, which `imlui_add_skin_tests(<target> SKINS ...)` runs on an app's own skin
([Extending](extending.md#skins), [Development](development.md#the-skin-test-kit)). The test library is
`imlui:/uitest/init.lua` (`require "uitest"`), served only in the test executable; its header comment describes the
protocol the runner drives it by.

**GoogleTest for an app's C++ tests.** An app gets the GoogleTest imlui vendors as `imlui::gtest` and
`imlui::gtest_main`, without building imlui's own tests: added as a subproject (`add_subdirectory`, `FetchContent`),
the targets are always defined and built only when something links them; an installed imlui ships them. A test file
includes `<gtest/gtest.h>` (its macros can't cross a module boundary) and imports the modules it tests:

```cmake
add_executable(myapp_tests tests/backend_test.cpp)
target_link_libraries(myapp_tests PRIVATE imlui::imlui imlui::gtest_main myapp_native)
imlui_set_skins(myapp_tests material) # every program that links imlui names its skins
include(GoogleTest)
gtest_discover_tests(myapp_tests)
```

When the app has GoogleTest of its own already (the target `GTest::gtest_main` exists when imlui is added), they are
the app's copy. An installed imlui (`find_package`) ships its copy as the same two targets.
