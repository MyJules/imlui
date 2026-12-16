# Roadmap

Work planned or in progress, in order. Each step lands as its own commit on `master`; [changelog.md](changelog.md)
records what landed.

## Memory reliability

Goal: an imlui app's memory levels off and comes back down, whatever it does and however long it runs. In place
already: the `leak` test suite (`tests/leak_churn_test.cpp`, 14 scenarios, run with the headless tests; long mode
`IMLUI_LEAK_CYCLES`, allocation trace `IMLUI_LEAK_TRACE`, see [Development](development.md)), the `clang-asan`
presets, and three audits (C++ per-element state and caches, the Lua bridge, churn), whose fixes are in the
[changelog](changelog.md). Next, in order (steps 1 to 5 done; step 6 open):

1. **Visible while developing.** *Done* ([changelog](changelog.md), [Development](development.md#memory-stats-the-overlay-and-leak-warnings)):
   `native.memoryStats()` and `imlui::memoryStats()`, the dev-build overlay (Ctrl+Shift+M) graphing them live, and the
   dev-build "possible leak" warnings when a counter passes a threshold.
2. **Checked on every merge.** *Done*: `tools/check.ps1` builds `clang-debug`, runs every headless test, the leak
   suite again in long mode, the `clang-asan-headless` preset and `lua_check` (`-Tidy`: clang-tidy too), and prints a
   PASS / FAIL table ([Development](development.md#before-merging-toolscheckps1)). Run before each merge; it is
   the [CI](development.md#continuous-integration) job.
3. **Soak tests on the example apps.** *Done* ([changelog](changelog.md), [Development](development.md#soak-tests)):
   `tools/soak.ps1` runs an app's soak mode (imlui-steam, imlui-studio and imlui-motion each have one) for as long as
   asked and fails on a trend after the warm-up; `native.memoryStats()` gained `heapBytes`. The first runs (75
   minutes per app and renderer) found no leak in imlui; the OpenGL driver's own memory creeps by 2 to 5 MB an hour
   outside the heaps, SDL_GPU's doesn't, which step 6 picks up. Left: runs of 4 hours and more, before a release.
4. **Randomized churn.** Done: a generator of random element trees (every registered type, props from their LuaLS
   types), mutations and input (clicks, typing, resizes, zoom, theme switches, reloads) run under the leak suite's
   metrics, a minimizer that prints a Lua repro, and a `churn` fuzz target
   ([Development](development.md#randomized-churn)). Its first runs found a use after free in ImGui's docking, a
   dock order error for a DockSpace culled for a frame, ImGui's table pool keeping every table ID, the Fluent shadow
   meshes never given back, and an overshoot reporting a negative spacing ([changelog](changelog.md)). Left: run
   the long mode on every merge (step 2), and grow the generator (custom elements, list models, `Canvas` painting,
   storage) as the library grows.
5. **Structural safeguards.** A cache registry: every cache and per-ID store registers with its bound (owned by its
   element, LRU, age, cap), and the leak suite checks them all, future ones included. *Done*: the registry
   (`imlui.diag.cache_registry`, see [Development](development.md#memory-stats-the-overlay-and-leak-warnings)); the
   rule "every per-ID or per-element structure is owned or bounded, and registered", and C++ holding no strong
   reference to a Lua value that can refer back to its owner, in [CODE_STYLE.md](../CODE_STYLE.md#memory-owned-or-bounded)
   and the [review checklist](development.md#review-checklist); exit-time leak reports in debug builds on Windows (the
   debug CRT's blocks still live after static destruction; every test and the smoke app end clean, and a test that
   leaks fails: [Development](development.md#the-exit-time-leak-report)). LeakSanitizer covers Linux once the suite
   runs there (step 6).
6. **Platforms and drivers.** Resize and DPI memory on NVIDIA, AMD and Intel drivers: with OpenGL a driver keeps a
   pool of framebuffer memory per window size (measured: imlui's smoke app 38 → 48 MB, imlui-steam 53 → 75 MB under
   fast resizing, flat after; SDL_GPU gives it back; and the soak tests: private bytes creep by 2 to 5 MB an hour
   outside the heaps with OpenGL, not with SDL_GPU). *Decided*: `renderer = "auto"` is Direct3D 12 on Windows
   ([Architecture](architecture.md#renderers), with the start-up costs measured): flat memory, and no core spent
   waiting for the display. Left: the same measurements on AMD and Intel drivers, and the leak suite on Linux (WSL first) and macOS.

## Fluent 2 (cross-platform)

Design `"fluent"` follows Fluent 2's web flavour (Fluent UI React v9), the same on every OS. All four steps landed
([changelog](changelog.md)): the foundation (colors, tokens, Selawik, Fluent UI System Icons, the type ramp, ImGui's
style), the controls, the containers (shadows, cards, menus, flyouts, tooltips, dialogs, the toast, TabList, NavItem,
the drawer, accordions, tables, windows) and the polish (v9's motion, Fluent 2's line heights, the small / medium /
large presets checked in light and dark). Left for later, each small:

- **Controls**: v9 swaps a subtle button's, a checked toggle's and an outline tag's Regular icon for the Filled one on
  hover (imlui bundles Regular icons only); the validation message's icon is the Regular `error_circle`, not v9's
  DiamondDismiss12Filled (the icon subset has Regular 16 / 20 / 24 only); v9's small size also sets caption1 text and
  Regular button labels, which the size tokens don't.
- **Containers**: the Toast's intent icons are Regular (v9's are Filled, and its error icon is DiamondDismiss, not in
  the subset: `dismiss_circle` stands in); card sizes (small, large) and v9's 12dp medium padding; `Section`'s 12dp
  panel indent; `ListItem` keeps WinUI's row look and v9's selectable List isn't drawn; the drawer's items take the
  stack's spacing (v9's 2dp gap is `spacing = 0`); a shadow is cut where its parent clips; a menu reserves the icon slot
  per row (an `icon` prop), not menu-wide as v9's hasIcons does.
- **Motion**: the toast's stack room (CollapseDelayed's size phase).
- **Text**: a `TextArea`'s editing lines keep ImGui's spacing (ImGui's multi-line input lays them out); text of more
  than 2000 bytes without wrapping too.
- Screenshots against Fluent UI React's storybook, side by side.

## Skins: easy to add

A new design should be one registration, with no edit to the core: the skin draws the controls, and everything else
the design changes is data the theme layer reads.

1. **A design description.** *Done* ([changelog](changelog.md)): `Design` (`imlui.theme.theme`) holds a design's
   default seed, its tokens, its type ramp (`TypeScale`, data instead of an enum), its text faces, its icon pack
   (by name: `Design::iconPack`, step 8) and its ImGui style mapping, registered by name
   (`registerDesign`, or with the skin: `registerSkin(name, design, factory)`); a skin without one takes Material's
   ([Registering a design](extending.md#registering-a-design)).
2. **Material and Fluent on it.** *Done*: no `design == "fluent"` left in the theme, icon or Lua code; Fluent's colors,
   tokens, type ramp, fonts, icon table, seed and ImGui style live under `src/imlui/skin/fluent/` (`fluent::design()`),
   registered through the public API. `design_isolation_test` keeps every other source file from knowing it.
3. **Material a design like Fluent.** *Done* ([changelog](changelog.md)): Material's tokens, type scale, seed, faces,
   icons and ImGui style moved from the theme layer to `src/imlui/skin/material/` (`material::design()`, module
   `imlui.skin.material.design`), registered by the registry through `registerSkin(name, design, factory)` like
   Fluent's. The theme layer keeps only the fallback design's name, `"material"`, and a neutral `Design{}` it applies
   before any design is registered; no `Design` field means "Material" when empty any more. `design_isolation_test`
   checks Material's folder the same way, with its listed exceptions. (Since step 9 the `Skin` base class is abstract
   and Material's controls are its own skin's.)
4. **Inner controls through the skin.** *Done* ([changelog](changelog.md)): the snackbar's close button, the spin
   box's steppers, the dropdown's rows and the color field's hex box are drawn through `skin()`
   (`md::NestedControls`), not `md::` directly, so a skin restyles them without overriding the composite.
5. **A test kit every skin runs.** *Done* ([changelog](changelog.md)): the skin test kit
   (`imlui.testing.skin_tests` in `imlui::testing`, installed; `imlui_add_skin_tests(<target> SKINS ...)` makes a
   GoogleTest program of it) checks, for imlui's skins and an app's or a third party's alike, that each control's
   footprint is its size function's, the ImGui, imlui and skin stacks balance, every state draws (hover, press,
   click, keyboard focus, disabled, checked), in light and dark, at the small, medium and large token presets, DPI
   scale 1.5 and zoom 0.8, the chrome queries are sane, the icon names resolve, the type ramp draws with the design's
   faces, text meets WCAG 2's contrast, keyboard focus shows, controls draw inside their rects but for what the skin
   declares (`Skin::drawOutset()`), and switching skins from Lua errs, leaks and moves nothing
   ([The skin test kit](development.md#the-skin-test-kit)). Since step 11 it also checks that each token a design takes
   changes what it draws (DeclaredTokens) and that the defaults `tokensOf()` lists are the ones it draws with
   (TokenDefaults).
6. **A minimal example skin** (a few controls and a design) and an "Adding a design" guide built around it. *Done*
   ([changelog](changelog.md)): the test skin `"flat"` (`tests/example_skin/flat_skin.cppm`, registered only by
   the tests, not a design imlui ships) checks that a design can be added through the public API alone, and
   [Adding a design](extending.md#adding-a-design) walks through it.
7. **Skins chosen at build time.** *Done* ([changelog](changelog.md)): Fluent is an add-on skin (target
   `imlui::skin_fluent`, with its fonts) that a program links only when it chooses it (`imlui_add_app(... SKINS ...)`,
   `imlui_set_skins`), so the binary and the packed files don't grow with every skin added. The choice is explicit,
   Material included: a program registers only the skins it names, the first being its default design, and one that
   names none is a configure error. An app's or a third party's skin target plugs in the same way
   (`imlui_add_skin`), and scripts list the skins with `skins()` ([Add-on skins](architecture.md#add-on-skins)).
8. **Icon packs as add-ons.** *Done* ([changelog](changelog.md)): every icon font is a pack of its own
   (`imlui::icons_material`, `imlui::icons_fluent`, `imlui_add_icon_pack` for others) that a program links with its
   skins (each skin names its pack) or with `ICONS`; a Fluent-only app carries no Material Icons. Names are each
   pack's own, with no translation. A plain name goes through the theme's `icons` map, then the design's pack, then
   the others; `"pack:name"` is that pack's glyph; a name nothing draws is a placeholder box and warns once in a dev
   build. Each skin draws its own pack's names and lists them (`Skin::iconNames()`), which the skin test kit
   checks ([Icons](theming.md#icons)).
9. **Material optional.** *Done* ([changelog](changelog.md)): Material's skin is an add-on like Fluent
   (`imlui_skin_material`, `imlui::skin_material`, with Roboto in its own files and `imlui_skin_material.pak`), so a
   Fluent-only app carries neither Material's controls nor its design data nor Roboto. The `Skin` base class is
   abstract (`MaterialSkin` and `FluentSkin` implement every control; an app's skin derives from one of them); what
   the skins share stays in the core under neutral names (`imlui::draw`, `imlui::text`, `imlui::motion`,
   `imlui::layout`, `imlui::widgets`), and the core names no font (the default design's faces, else ImGui's own).
   `design_isolation_test` keeps the core from naming Material. Skins and icon packs are found by folder, each built
   and declared by one line (`imlui_skin(<name> ICONS <pack>)`, `imlui_icon_pack(<name>)`), and the installed
   package's declarations are generated.
10. **Designs defined from Lua as data.** *Done* ([changelog](changelog.md)): `registerDesign(name, { base = ..., ... })`
   registers a design from a script, a snapshot of its base design (C++ or Lua) with the seed, colors (both modes and
   per mode), ImGui colors, tokens, shape, spacing, type ramp, fonts, icon aliases, style and default mode it changes,
   drawn by its base's skin. A theme naming it starts from it and its own values win; `designs()` lists the designs,
   `skins()` still the skins; the script owns its designs (a reload clears and, failing, restores them); the skin test
   kit tests Lua designs too (`DESIGNS`) ([Designs from Lua](theming.md#designs-from-lua)).
11. **Skins declare their own tokens.** *Done* ([changelog](changelog.md)): a skin declares the tokens it reads beyond
   the shared ones as data (`TokenSchema` on its `Design`: names, kinds, ranges or choices, docs, defaults per theme),
   which a theme's and a design's `tokens` set by their plain names, a design per mode too. Fluent declares its alias
   colors (106: every one it paints with, the status colors flattened, the shadow colors; colors are color specs, roles
   resolved against the theme's scheme), Material its state-layer and disabled opacities and its ripple. `tokensOf(design)`
   lists a design's tokens with their defaults, the generated `skin_tokens.lua` types them in the editor, and the skin
   test kit's DeclaredTokens and TokenDefaults check each one; `tests/designs/fluent_high_contrast.lua` is a
   high-contrast design on Fluent made of them ([A skin's own tokens](theming.md#a-skins-own-tokens), [Declaring tokens
   for a new skin](extending.md#declaring-tokens-for-a-new-skin)).

## Audit fixes

A read-through of the whole library (December 2026) found no crash or memory-safety bug on a normal path, and the
items below. Groups 1 to 4 are done ([changelog](changelog.md)), and most of group 5; what is left of it is open.

1. **Elements: virtualization and editing.**
   - ListView builds and renders every item while a focus request searches (`cull::outOfView` and `belowView` say
     nothing is out of view then), so `el:focus()` on a page with a 100k-item list freezes it for two frames.
   - TextField: a script's write to `text` while the field is active is overwritten by ImGui's buffer, and
     `onTextChanged` then fires every frame (the field never sets the widget's `reload`, as PickerField does).
2. **Elements: labels, bars and overlays.**
   - A label containing `##` is cut there (`labelEnd` takes the first `##`, not the `###` imlui appends): `Button {
     "Issue ##42" }` shows "Issue ".
   - TopAppBar's title is neither clipped nor ellipsized, and overdraws the actions in a narrow window.
   - ScrollView's overlay thumb and pull-to-refresh indicator draw on the foreground list, over dialogs and menus;
     `contentX` / `contentY` stay at the old scale after a DPI change; a view whose content fits still reports to the
     TopAppBar's scroll link.
   - Dialog under a function-bound `open` reopens after Escape and emits `onClosed` again (BottomSheet and the modal
     drawer stay closed until the binding goes false).
   - Fluent's `tabsSize()` gives an empty TabBar about 44 dp (Material's gives none).
3. **Lua and hot reload.**
   - `native.shortcutPressed` passes any integer to `ImGui::Shortcut`: `nil` or `5` asserts, and the assert aborts.
   - A failed reload resets the app's date locale (`registerNative` resets it, `HostSettings::reload` doesn't put it
     back), and consumes `ui.reload{ fresh = true }` (cleared before the load is known to succeed).
   - With a script named on the command line, dropping a `require` makes the next scan reload a second time (the
     snapshot keeps the dropped file).
   - `Engine::run()` returns without `shutdownBackground()` and the rest when the window can't be created.
   - `wallClock()` compiles a Lua chunk on every call, i.e. every frame a Calendar or a picker's popup is shown.
   - Repeater and ListView take a string as a model (a typo for a variable builds `#s` nil items), and a missing
     delegate fails every frame far from the script's line.
   - A Table row's cells have no parent when the columns with a `cell` are sparse (the row's table has more holes
     than `lastIndex` allows).
   - `tokensOf()` indexes past its value lists for a skin whose token schema's defaults don't match its specs.
4. **Tools, build and docs.**
   - `tools/soak.ps1` passes a run whose app logged errors; its chart uses the current culture's decimal comma.
   - The tidy stage passes when clang-tidy crashes on files, without saying how many.
   - `package.install` and `package.licenses` need no window but carry the `package` label, so CI skips them.
   - Every build links Dear ImGui's demo window; a web build against an installed imlui fails with "Unknown CMake
     command" instead of saying a web build takes imlui as source.
   - Stale docs: the getting-started submodule line and this page's header name `material-ui` (work lands on
     `master`); the list of window tests in Development misses four; the README doesn't mention the Android and web
     ports; the root `CMakeLists.txt` header comment.
5. **Later.**
   - Canvas paths keep their commands outside Lua's heap, so the collector doesn't see them.
   - Not read in the audit: docking, TextArea, `font_check`, most of `imlui.types`, the calendar module.

## Smaller binaries and optional features

Goal: an app pays only for what it uses. Measured on imlui-hello's `clang-ship` build on Windows (December 2026,
Material only), 10.07 MB: imlui's core 5.35 MB, SDL 1.69 MB, Dear ImGui 0.97 MB, the Material skin and icons
0.79 MB (mostly font and icon data), Lua 0.35 MB, spdlog with its fmt 0.32 MB. Method: link with lld-link's
`/LLDMAP` (sizes per input section) and `/MAP` (the library of each symbol), and sum per library and object.
Three findings, in the order the work goes:

1. **Property registration as data.** 1.85 MB (18% of the binary) is `TypeBuilder<T>::property<...>`: each of the
   738 element properties instantiates its own functions, a `std::function` with its vtable and its unwind tables,
   about 2.5 KB each (Spacer, 62 lines of source, is 9.7 KB; the median element 34 KB); the Lua conversions add
   0.39 MB. Store a property as data (its member pointers, and one function per value type shared by every element)
   so the per-element cost goes. *Done* ([changelog](changelog.md)): no change to element code; the test host went
   from 11.07 to 9.34 MB (release), the property code from 1847 KB to about 215 KB, frame and build times unchanged.
   The Lua conversions (0.37 MB) are shared per value type already, and stay.
2. **SDL without its dynamic API.** *Done* ([changelog](changelog.md),
   [Architecture](architecture.md#third-party-code)): SDL's dynamic-API table referred to every SDL function,
   so the linker kept all of SDL, the subsystems switched off included. Now SDL is built without it
   (`SDL_THREAD_SAFETY_ANALYSIS`, SDL's own flag that turns it off; no patch) and with a section per function. On
   Windows, `imlui_smoke_host` (`clang-ship`): SDL 1,690 → 1,093 KB, the program 11.07 → 10.45 MB (-605 KB). Gone:
   the table (132 KB), audio (103 KB), camera (12 KB), the 2D renderer (65 → 6 KB), most of joystick and gamepad
   (111 → 49 KB). Kept, because SDL's own code reaches them: the blitters and pixel conversion (514 KB, through
   `SDL_ConvertSurface` from `SDL_PostInitMouse`'s cursor and each platform's cursor code), and the joystick core Dear
   ImGui's SDL backend asks for. *Then, done*: SDL's own `SDL_LEAN_AND_MEAN` drops the optimized blitters, RLE and YUV
   (every conversion takes the generic one: imlui converts only a cursor's or an icon's pixels), -420 KB; and fmt's
   size mode with two spdlog switches that change no output, -16 KB ([Architecture](architecture.md#third-party-code)):
   `imlui_smoke_host` 8.35 → 7.90 MB. Left in spdlog: its pattern formatter (about 215 KB with fmt), built by every
   sink with a class per flag; only a logger of imlui's own (the timestamp, level, color and sinks `imlui.log` uses,
   on `std::format`) would drop it. Android and Emscripten had the dynamic API off already, and Android already built with a
   section per function.
   *Then, done*: every target, not only SDL, with a section per function, and safe identical-code folding
   ([Architecture](architecture.md#binary-size)): `imlui_smoke_host` 8.72 → 8.23 MB (Dear ImGui -233 KB, the core
   -136 KB, spdlog -81 KB). With steps 1 and 2, 11.07 → 8.23 MB (-2.84 MB, -26%).
3. **Optional features.** Major features become add-on targets like the skins: their own folder and target, an app
   names the ones it uses (`imlui_add_app(... FEATURES ...)`), and each registers its elements and Lua functions
   only when linked, so an unused one is neither linked nor packed. The core never imports a feature; a script that
   calls one that isn't linked gets an error that names it. Candidates by size: calendar, dates and pickers 346 KB,
   notifications 160 KB, docking 149 KB, Table and tree 115 KB, file dialogs and user files 97 KB, charts 84 KB,
   diagnostics 44 KB, markdown 38 KB, color picker 30 KB (about 1.07 MB together, before step 1 shrinks them).
   First the mechanism with notifications moved onto it, then the others, then **audio**, the first feature born
   optional: miniaudio for the devices and the decoders (WAV, Ogg Vorbis with stb_vorbis, MP3, FLAC; SDL's audio stays
   off, as its own init would link it into every program), our own small mixer, `playSound`, an `AudioPlayer` element with
   reactive `position` / `duration` / `playing`, output and input devices, and later capture and visualisation.

   *Decided*: features are explicit like skins (an app gets only the `FEATURES` it names; none named, the core
   alone); the first round moves notifications (the pilot), calendar and pickers, docking, Table and tree, file
   dialogs, charts, markdown and the color picker; scripts see the linked ones with `features()` (like `skins()`), and
   calling an unlinked one raises an error naming the feature and the `FEATURES` line; a feature's tests run under
   every skin linked with it. Order: the mechanism, its tests and notifications first; the elements move once step 1
   has landed (both touch every element's registration); audio last.

   *Done*: notifications (the pilot), charts (the first with controls), audio, filedialogs, markdown, calendar,
   colorpicker, table (`Table`, `TreeNode`) and docking (`DockSpace`, a Window's docking: `Window` stays in the core
   behind `imlui.ui.window_docking`; ImGui's docking code stays in `imgui.cpp`, so only imlui's part leaves the core).
   Measured on `imlui_smoke_host` (clang-ship, with notifications and charts): table 90 KB, docking 154 KB, both
   242 KB (8.30 → 8.05 MB). *Then, done*: the shared selection and hover tokens (`selectedFill`, `selectedContent`,
   `hoverFill`; the scheme's `secondaryContainer`, `onSecondaryContainer` and `onSurface` at 8% unless a design sets
   them, Fluent's subtle fills under Fluent), which the neutral table, dock and calendar looks draw with
   ([Tokens](theming.md#tokens)).
   *Decided, not a feature*: diagnostics, the candidate list's last one. It is the memory overlay and its leak warnings
   (`imlui.diag.memory_overlay`, `memory_watch`): about 25 KB of `imlui_smoke_host` (`clang-ship`; the overlay 14 KB, the
   warnings 12 KB, the ImGui calls they make are the core's anyway), the smallest candidate after markdown. It is a tool
   for the app's developer, not something the app offers: no element, no Lua name, on in every dev build so that any app
   is a leak detector while it is developed, and in a release build with `IMLUI_MEMORY_OVERLAY=1`. Behind `FEATURES` it
   would be off unless each app asked for it, which defeats that. The rest of `imlui.diag` (`memory_stats`,
   `cache_registry`, 33 KB) is the core's: the caches register with it, and the lifecycle's trim and Lua's `memoryStats()`
   read it. If the 25 KB ever matter, the cut is a ship build without the overlay (`IMLUI_DEV_PATHS=OFF`), at the cost
   of `IMLUI_MEMORY_OVERLAY=1` there.
   All of them together, on `imlui_smoke_host` (`clang-ship`, Windows): with its eight features (all but audio)
   8.35 MB, relinked with none 7.35 MB, so the eight cost 971 KB, and a program that names no feature pays none of
   it. With steps 1 and 2, a core-only program is 34% smaller than the 11.07 MB the work started from.
   *Then, done*: what an app's developer sees of them. [Optional features](features.md) lists each with what it gives,
   its size alone (from 13 KB, markdown, to 470 KB, audio) and its platforms; each declares a one-line `DESCRIPTION`,
   which the configure prints for the features a program could add, the "no feature" error lists with a "did you mean",
   and the editor shows: the names of a feature the program doesn't link complete struck through, with the `FEATURES`
   line to add.

   **Features and skins** (*decided*). A feature with controls defines its own skin interface (a *look*, e.g.
   `CalendarLook`: `calendar`, `calendarSize`, `datePopup`, `pickerChrome`); those functions leave the `Skin` base
   class. Material's and Fluent's looks live in the feature (`features/<name>/looks/<skin>.cppm`), linked only when a
   program has both the feature and that skin. A skin's look for a feature is found in order: the skin's own, its
   base skin's (declared in CMake: `imlui_skin(brutal BASE material ...)`), then a neutral default every feature with
   controls ships. The neutral default draws only through the active skin's core controls (`skin()`: a Calendar's
   day cells are the skin's buttons, its popup the skin's popup; a Table's rows its list rows; dock tabs its tabs)
   and shared tokens every default reads (corner radius, outline width, density, selected and hover fills), so a
   skin written from scratch, without a base, gets features that look like it with no code per feature. It must be
   good enough to ship, not a placeholder. An app's skin restyles a feature by deriving from a skin's look
   (`class BrutalCalendar : public material::CalendarLook`) and registering it for its skin; an app's own feature
   defines looks the same way. A feature may add tokens to a skin, which exist only when it's linked; a Lua design
   that sets one of an unlinked feature is ignored with a one-time warning in dev builds. The skin test kit runs
   every linked (skin, feature) pair and reports which look each skin got (own, inherited, neutral).

   **Testing.** The library is compiled once; the combinations differ only in what a test program links, so each is
   a link, not a build:
   - *Each feature alone*: a test program per feature linking the core, that feature and the features it declares,
     nothing else (`imlui_add_feature_tests`, like the skin test kit), running the feature's own tests. Because
     modules are imported through target dependencies, a feature that imports another one it didn't declare fails
     to compile, so the dependency rule is enforced by the build.
   - *Core only*: the core tests with no feature linked, plus a check that each feature's Lua names raise the
     "not linked" error, and a check on the link map that no feature's symbols got in (a strong reference from the
     core fails it).
   - *Everything*: the existing full suite, which also covers features working together.
   - *Isolation*: like `design_isolation_test`, no core source imports a feature module.
   - *Skins*: the skin test kit runs a feature's elements under every skin linked with it.

   *Progress*: the mechanism, its tests and notifications are done ([Optional
   features](architecture.md#optional-features)), and the follow-ups the user decided: a feature's Android Java is
   the feature's (`imlui_feature_android`; notifications' `ImluiNotifications`), a feature declares its own
   permissions (`imlui_feature_permission`, `LinkedFeature::permissions`: `notifications` left the core), and the
   "isn't linked" errors come from every feature the build declares, an app's too (`NAMES`). Feature looks are done, with the charts as the pilot (`Plot` and its
   Material, Fluent and neutral looks in `features/charts/`, `imlui_skin(... BASE ...)`, `imlui_feature_look`,
   feature tokens, the kit's FeatureLooks check and `REQUIRE_OWN`; [Feature looks](extending.md#feature-looks)).
   Audio's engine is done too, on miniaudio: the decoders, the mixer, `playSound` and the output devices ([Audio
   feature](architecture.md#audio-feature-srcimluifeaturesaudio-target-imluifeature_audio)), and the `AudioPlayer`
   element ([AudioPlayer](elements.md#audioplayer)): `playing` and `position` two-way (a write seeks), `duration`,
   `onEnded`, frames asked for only while it plays, and with `controls = true` a transport composed of the skin's icon
   button and slider, so the feature needs no look (its play and pause glyphs are drawn: a skin draws only the icons
   it lists). Then: a player its container drops stops, also when a variable holds it (`Element::dropped()`), and an
   app chooses its formats (`AUDIO_FORMATS wav ogg`), linking only those decoders.
   The file dialogs and inline Markdown moved too, neither with controls: `filedialogs` (`pickFile` and the others,
   `readFile`, `writeFile`, their browser JavaScript; 96 KB of `imlui_smoke_host`, `clang-ship`, SDL's dialog code
   with it, which a program without the feature drops by itself, so `SDL_DIALOG` stays on) and `markdown` (the parser
   alone, 13 KB, behind a core hook: `RichText` stays core, a `Text`'s `spans` and `selectable` need it).
   The calendar (`Calendar`, `DatePicker`, `TimePicker`: `FEATURES calendar`) and the color picker (`ColorPicker`:
   `FEATURES colorpicker`) followed, their Material and Fluent looks thin adapters over the skins' drawing functions
   (which stay in the skins, unreferenced without the feature); the date model and `dateLocale()` stay in the core.
   Their neutral looks take no new tokens: they draw with the scheme's roles and the shared `selectedFill`,
   `selectedContent` and `hoverFill`. Each day, month and year and the header's buttons are the skin's button faces
   (`Skin::buttonFace()`, which paints a button's state without making an item), so the grid stays one tab stop with
   the arrows moving a focused day; the fields are typed in with the skin's pack's calendar and clock icons, the time
   list steps by 15 minutes, and the color popup's hex field shows the skin's error state and reverts on Escape. All
   of it is checked under `plain`, a test skin with no base. Then `Table`/`TreeNode` and docking (above). Next: input devices and capture; each moved as the charts were (the recipe in [Feature looks](extending.md#feature-looks)). Open:
   the shared *selected* and *hover* fills as tokens, if a neutral look needs more than the scheme's roles (a table's
   rows), as color tokens resolved against the theme's scheme, which the shared tokens can't be today (`designTokens()`
   has no scheme), and under names that don't clash with Material's own `hoverOpacity`. 4. **Later, maybe.** A small
   logger on `std::format` in place of spdlog (-0.3 MB); the same measurements on Android and the web.

## Next

Follow-ups not scheduled yet:

- **Keys, left after the [`Shortcut`](elements.md#shortcut) element and [`KeyHints`](elements.md#keyhints):** two OS
  windows are untested (the headless harness opens one: each viewport's content is a layer of its own, and the
  focused one's counts); on a frame where ImGui's navigation marks the focused item before rendering, there is no
  focus path and tree order decides a shared chord; an app-scope `Shortcut` on Escape keeps ImGui's navigation from
  closing a menu with it; the Fluent font may lack the Mac's modifier glyphs (⌘⌥⇧⌃) that `KeyHints` draws there.
- [The terminal](terminal.md#what-doesnt-show): images (half blocks), a Plot's and a Canvas's lines (braille characters),
  a slider's value label, and the UI tests' `--watch` in it.
- clang-tidy 22.1.7 crashes in `readability-identifier-naming` on some modules, a clang-tidy bug triggered by the
  mix of global-module-fragment includes and `import std` (see [Development](development.md#clang-tidy-and-clice)):
  report it upstream (the reduced repro and the text are in `tools/repro/clang-tidy-identifier-naming/`), and re-check with
  the next LLVM release.
- clang 22.1.7 (and 23.1.7) emits a module's anonymous-namespace entities in each file that imports it through a full BMI
  (`--precompile`, what CMake runs for an installed package's modules), mangled with the importer's anonymous
  namespace: two modules that each have `namespace { struct Entry {}; }` in a `std::vector` fail to compile in a file
  that imports both ("definition with same mangled name"), two same-named `std::map` variables become one object
  destroyed twice, and the importer runs the module's initializers again. The reduced repro,
  `tools/repro/anon-namespace-mangling/` (two modules and a consumer, built with `--precompile` and with
  `-fmodule-output`, which doesn't reproduce), reproduces on Windows: report it upstream (the text is in its `REPORT.md`), and re-check with
  the next LLVM release. Meanwhile imlui keeps such names unique
  ([code style](../CODE_STYLE.md#interface-first-implementation-in-the-private-module-fragment)); by the repro, an
  installed package's consumer still runs the private initializers again (a second `diag::registerCache` entry per
  importing file, reading that file's own empty copies; not checked in the package consumer yet).
- CI on more platforms: [CI](development.md#continuous-integration) runs `tools/check.ps1` on Windows only. Linux
  (clang with libc++ or libstdc++'s `std` module) and macOS jobs come with the leak suite's step 6 above.
- **Permissions on the other platforms.** [`permission()`, `requestPermission()` and `openAppSettings()`](lua-api.md#permissions)
  ask the OS on Android and read the privacy settings on Windows; elsewhere every name is granted. Left: macOS (TCC:
  `AVCaptureDevice` and the like for the status and the dialog, the `NS...UsageDescription` reasons in the app's
  Info.plist from `imlui_add_app`'s PERMISSIONS, the settings' `x-apple.systempreferences:` pages), iOS (the same
  frameworks, once there is an iOS port), and Linux (the XDG desktop portals for the camera and location in a
  Flatpak or Snap sandbox).
- **Notifications beyond the subset.** [`notify`, `cancelNotification` and `onNotification`](lua-api.md#notifications)
  show, replace, cancel and hear taps on Windows, Android and Linux, for the run that showed them. Left: scheduled
  notifications (a time, repeating), actions (buttons, a reply field), launching a closed app by a tap with its payload
  (Windows' COM activator or protocol launch, Android's `PendingIntent` extras read at start, Linux's activation
  through the desktop entry), images and progress, and macOS and iOS (`UNUserNotificationCenter`, once there is a
  macOS and iOS port). On Android, a group of imlui's own with a summary, so a tap on the collapsed bundle (now
  Android's summary: no tap reported, all cleared) at least keeps the notifications.
- **High contrast and reduced motion on macOS and Linux** ([High contrast](theming.md#high-contrast)): read them
  there (`NSWorkspace`'s `accessibilityDisplayShouldIncreaseContrast` and `...ReduceMotion`; the desktop portal's
  `org.freedesktop.appearance` `contrast` and GNOME's `enable-animations`). Until then a theme there sets
  `highContrast` and `reducedMotion` itself.
- **Accessibility.** imlui exposes nothing to screen readers: Dear ImGui keeps no accessibility tree, so a screen
  reader sees an empty window. The plan, when it's scheduled: each element type declares a role, a name and its states (`TypeBuilder` gains them, the built-in elements fill them in,
  Lua can override them per element: `accessibleName`, `accessibleRole`), the renderer builds a tree of the rendered
  elements every rendered frame with their laid out rects, and [AccessKit](https://accesskit.dev) hands it to the OS
  (UI Automation on Windows, NSAccessibility on macOS, AT-SPI on Linux) and turns its actions (focus, click, set value,
  scroll into view) into input. Open questions: culled children (a screen reader expects the whole list), `Canvas`
  content, and ImGui widgets that own their own text (`TextField`, tables).
- Per-child cost left after the sync stamp: each question that reaches the `TypeRegistry` still pays for the skip
  check's frame of calls (`instanceBox`'s `__native` read, a stamp scan of the element table); a stamp once a frame
  is not enough, because a write that bypasses `luaui::changes()` (a raw `lua_setfield` from C++, a binding that
  writes) can land between two questions of the same frame and must reach the render, and a `__newindex` can't see
  it (element tables are plain tables: a write to a field they hold is a raw store). Tried and measured no gain: a
  per-element memo of `Frame::size("width"/"height")`, and keeping a render pass's `__type`/`__inline` facts across
  frames (even unchecked, the upper bound, it was within noise on `tiles`/`controls` at 5000; a safe version would
  also need to tell a recycled table address apart). A `bind(t, k)` read without the pcall (a plain table or
  `__index` table) was tried and measured no gain (a protected call is a try/catch here).
- First frame of a big page: only what is in view (and 256 children below it) renders now, elements cost about half
  as much to build (a pool allocator per Lua state, the constructors' short path), a bulk build runs without the
  collector (a `Repeater`'s from its 64th delegate, `ui.__load`'s from the 64th element its script builds, bounded
  by the heap's growth), an element's C++ instance lives in its `__native` userdata (one allocation per element),
  and the `Box` is 216 bytes instead of 272 (the singleton-only fields out of line), and a constructor's common case
  is one C++ call (`types.build`: `eager` 5000's build 51.0 → 34.6 ms, the first frames of `tiles`, `controls`,
  `nested` and `loader` 5000 18 to 21% shorter; a script's top-level build counts its elements without a call each,
  34.6 ms after that). Profiled (a sampling profiler of the bench's main thread, and cycle
  counters around each step of `attachInstance` for the experiment, `eager` 5000: 40 000 elements, 4.5 GHz) before
  that change: the build was 1.26 µs per element, of which `types.attach` 0.42 µs (the instance's own constructor
  9 ns of it, its `sharedDefaults` 1 ns; the userdata 52 ns; inserting into `imlui.anchors` 37 ns and the
  `imlui.objects` link 11 ns; the type's name looked up in a `std::map` 37 ns; `__type` with the hash part resized
  38 ns; the type's metatable 15 ns; the registry tables found by their names 25 ns), and `ui.element`'s Lua path around
  it 0.29 µs (the not-plain checks, `lastIndex`, `type`/`getmetatable` and the children's `isElement`/`linkChild`/
  `shareMeta` calls: Lua function calls, about 40 ns each). What's left per element, all of it in the design rather
  than in code: the three weak side tables every element is entered in (`imlui.anchors`, so the box outlives a
  dropped `__native`; `imlui.objects`, so C++ finds the table from the instance; `parents`), about 100 ns together
  plus their share of every collector cycle (`imlui.anchors` is an ephemeron table); the userdata; and `__type` and
  `__native` in the table's hash part. Tried, measured and taken back out, because both steps need local patches to
  the vendored Lua and Lua stays stock (the upstream sources, unchanged; a gain has to come without patching them):
  the box in the element table itself, under a key no script sees (the hidden key: a patch to `luaH_next` that
  skips it), so `imlui.anchors` was gone: release,
  21 interleaved runs pinned to one core, medians, master / hidden key: the first frames of `tiles`, `controls`,
  `nested` and `loader` 5000 4 to 6% shorter (42.8 / 41.3, 57.8 / 54.4, 63.7 / 60.5, 56.7 / 54.6 ms), `eager` 5000's
  build about 5% (a bimodal measure: its lower mode 34.7 / 33.1 ms), steady frames the same; memory (`drop --count
  10000`) a little up, the element tables' hash parts sized for one more key against the side table they no longer
  fill: Lua heap peak 76.3 / 77.3 MiB, private peak 91.3 / 93.3. Then the instance found its table through its box
  (`lua::pushuserdata` from the box's address, its user value the table; a second patch, in `lgc.c`'s
  `separatetobefnz`, marked the boxes the collector found unreachable, so a table being collected is never handed
  back; without it nothing tells C++ the box is doomed before its `__gc` runs), so elements no longer entered
  `imlui.objects` either (21 runs, step 1 / step 2): first frames 5000 `tiles`
  43.5 / 42.8, `controls` 56.1 / 54.5, `nested` 60.7 / 57.0, `loader` 57.0 / 53.9 ms (faster in 13 to 21 of the 21
  paired runs), `eager` 5000's build (lower mode) 35.3 / 32.6 ms, steady frames of `loader` 5000 (a dropped item per
  frame) 0.865 / 0.810 ms; memory 77.3 / 76.8 MiB Lua peak, 93.3 / 92.1 private peak (master 76.3, 91.3), the Lua heap
  after the drop 5.2 / 4.0 MiB. Both together against master: first frames 5000 3 to 12% shorter (`nested` 65.6 /
  57.0 ms), `eager` 5000's build 8% (lower mode 35.6 / 32.6 ms). Without the first patch the key shows in `pairs`
  over an element table. Even with both patches the parent had to stay in a side table (a hidden slot holds
  its value strongly, and a child a script keeps, moved out of its parent without a relink, would keep the whole old
  parent alive; `parent` must stay weak). Options weighed for the slot: a `Table` field (8 bytes more for every
  table, 16 in the pool's 16-byte classes, and the collector's traversal, barriers and weak-table clearing patched
  for it; the field alone, unused, measured `drop --count 10000` at 78.4 MiB Lua peak and 96.1 private against 76.8
  and 92.1 with both changes), a key in the hash part (only element tables pay; the collector needs no change; the one tried), a per-table
  metatable (the shared metatables are what makes element tables cheap). After both changes `types.build`
  is about 60% of the `eager` build (the instance's constructors 4%), the Lua around it (the rows' `state`s, `bind`s,
  closures and the constructors' own calls) the rest. Tried and measured no gain: `types.build` checking its eight
  not-plain keys in one pass over a small hash part's slots instead of eight lookups (eager 5000's build 34.6 → 35.7
  ms, `tiles` 5000's first frame 46.2 → 43.8, median of 9: noise either way). Tried and measured no gain on the Lua side of a
  delegate: one shared metatable for the scopes' `ids`, a scope named without a closure per scope (`what`), a
  state's watcher and write-count tables made by its first watch or write, and its `__pairs`/`__len` shared instead
  of a closure each (tiles 64.4 → 69.8 ms, eager 81.3 → 83.1, median of 20, within noise). Lua's generational GC
  made no measurable difference to the build (tried under Lua 5.4); the states ran in generational mode with Lua 5.5
  and now in a tuned incremental mode ([Lua memory](architecture.md#lua-memory)), which costs a large Lua list's build
  about a fifth more. A
  lazily built `Repeater` would change what it means (all its children exist), so long lists stay `ListView`'s job. The `__load` pause checks the heap at elements only: a
  script's top level that makes a lot of garbage with no element built in between grows the heap until the next one
  or the load's end (a count hook would catch it, but slows every instruction while set).
- Steady frames since the layering (checked, nothing to fix): the 0 to 3% the `RenderHost` merge measured is real
  but code layout, not work. Release, 21 interleaved runs of 300 frames each pinned to one core, median `anim`, the
  commit before it (07effd7) / the merge (0435cbf) / master (03ec64c): `controls` 5000 0.782 / 0.828 / 0.802 ms,
  `nested` 5000 1.469 / 1.508 / 1.505, `eager` 5000 0.815 / 0.852 / 0.823, `loader` 5000 0.851 / 0.885 / 0.867 (all ten
  scenario rows 2 to 6% and 1 to 3% slower, in 13 to 21 of 21 paired runs). A sampling profile of `controls` 5000's
  steady frames (07effd7 / master) has the same functions with the same inclusive shares; the exclusive differences
  are scattered over unchanged code (`ImGui::GetCursorPosY`, `lua_getmetatable`, `layout::settledSize` up, the key
  reads `imlui_lua_rawgetkey` and `lua_type` down), and the `RenderHost` virtual calls don't show. Built both with
  functions and loops aligned to 64 bytes (`-falign-functions=64 -falign-loops=64`), the difference is gone: master
  / 07effd7 -2.1 to +0.7% per row, faster in about half the paired runs. So where the linker puts the hot loops moves
  steady frames by a few percent either way; a change that measures within that needs the aligned build (or more
  scenarios) to tell.
- Standard globals in bindings: a free name like `math`, `string` or `tostring` in an app script's binding goes
  through its environment's lookup (`chunkEnv` in `src/resources/imlui/_dsl/scripts.lua`: a function call, then a script
  global, the bound functions, `ui`, `_G`) every time it runs; only `ui` and the bound functions are cached. Tried:
  caching the standard names found in `_G` in that cache, invalidated by a script global's assignment (`ui.env`'s
  `__newindex`, as today). Measured on the bench's `stdlib` (a `Grid` of `Text`s whose bindings read `string`,
  `tostring` and `math`; release, interleaved, 15 runs pinned to one core, median anim): 1.37 → 1.14 ms at 5000, the
  upper bound, since it doesn't keep the semantics. Not adopted, because no write hook can see every shadowing: a
  `ui.x` of the same name needs a `__newindex` on `ui` (and `rawset(ui, ...)` bypasses it), and replacing a standard
  function in `_G` (`_G.tostring = f`, `_G.print = logger`, `lua_setglobal` from C++) assigns an existing key, which
  no metamethod sees, so scripts would keep the old value. A cheaper exact miss (a plain table for the bound
  functions instead of `rawget`) measured no gain (1.34 ms): the miss's cost is the `__index` call itself. Worth it
  only if "standard globals are read once per script; replace one before the UI scripts load" becomes acceptable.
- Docking look, left after the skin drew the dock areas ([Theming](theming.md#docking)): a floating group of docked
  windows that is an OS window of its own is one square pane group on the app's background (its corners the OS's);
  ImGui's tab-bar scroll arrows (a bar too narrow for its tabs) keep ImGui's glyphs, transparent when hovered; a
  window docked by a drag shows ImGui's own tab for its first frame; ImGui's dock tab bar is the frame height (32dp
  under Material), not Material's 48dp tab, and ImGui sizes each tab for its own font, so a label is centered in it
  rather than padded by the design's metrics; the hidden tab bar's corner triangle is invisible (dragging that corner
  still undocks).
- What SDL3 opens up, left after the SDL_GPU renderer landed ([Renderers](architecture.md#renderers)): run SDL_GPU
  on macOS (Metal) and Linux (Vulkan; Wayland and X11), and make it the default on macOS, where OpenGL is deprecated,
  once it holds there (it's been run on Windows only, Direct3D 12 and Vulkan); mobile targets. Android is in
  progress ([Getting started](getting-started.md#android)): the cross-compiling build (build-machine
  tools built by the build itself, or from `IMLUI_HOST_TOOLS_DIR`; the host clang with a libc++ built for Android,
  `cmake/toolchains/android-clang.cmake` and `tools/android/build-toolchain.sh`), OpenGL ES 3.0, SDL_GPU on Vulkan as
  the default and logcat compile, and an app's `libmain.so` links (arm64-v8a, x86_64) and runs on the emulator (SDL_GPU on Vulkan and OpenGL ES 3.0: start-up, touch,
  the on-screen keyboard, rotation, pause and resume), with the content inside the safe area of an edge-to-edge
  window ([The safe area](elements.md#the-safe-area)), from Android 10 (API 29) up, and an app is packaged by `imlui_add_app` with imlui's
  `ImluiActivity`, no Gradle, with a packed build's `.pak` archives in its assets, one ABI per APK or several with
  `IMLUI_ANDROID_ABI_BUILDS`; left: real devices. SDL's surface counts the system gestures' insets in the safe area; `ImluiActivity`
  filters them out (see Getting started), which SDL could do itself one day. iOS isn't started.
  Pen and touch input landed (touch scrolling with fling, nested scrolling and overscroll, `Canvas` pointer, hover and
  gesture events with every pen axis, a zoomable `ScrollView`; see [changelog](changelog.md)); left: checking it all on
  real hardware (it was verified through injected events only: the SDL event translation, the feel of the fling, the
  rubber band and the spring, and which axes real pens report).
- Windows without the system title bar ([Architecture](architecture.md#windows-without-a-title-bar)), left after
  `titleBar = false` and `TitleBar` landed: Windows 11's **snap layouts** flyout on hovering the maximize button needs
  `WM_NCHITTEST` to answer `HTMAXBUTTON` there, which SDL's hit test can't return (its results are the caption, the
  edges and the client): it would take a window procedure of our own around SDL's (subclassing the HWND), answering
  `HTMAXBUTTON` over the TitleBar's maximize button and forwarding the non-client clicks there to the button. The
  system menu on Alt+Space and a right click on the bar (the OS shows it for `HTCAPTION`, untested), and the bar's
  accessibility (a screen reader sees no caption buttons). macOS (traffic lights: SDL can keep them with a transparent
  title bar, not done) and Linux (X11, Wayland's client-side decorations) are untested: SDL makes the window
  borderless with the same hit test there.

## Kept as designed

- `onFrame` callbacks run only on rendered frames (rendering is on demand); use `ui.requestFrame()`, a timer or
  `Canvas { animated = true }` for self-changing state.
- `ui.scheme()` returns a fresh copy of the ~50 roles each call, so a script that changes its copy changes nothing
  else. It costs 1.5 µs in a release build (a role's name as a color, or `color.resolve("primary")`: 0.2 µs), so a
  hundred bindings that call it take 0.15 ms of a frame.
- Text-caret blink is driven by 100 ms frame requests (approximate).
- Monitor DPI changes are handled but can't be verified on a single-monitor 100 % setup.
- Injected mouse positions are overridden by the real cursor while the window is focused and the cursor is
  outside it (ImGui's SDL backend reads the global mouse then). The UI tests' watch mode works around it (it keeps
  the OS pointer at the injected position, see [Watching tests](ui-tests.md#watching-tests)); other code that injects
  mouse input into a focused window still meets it.
