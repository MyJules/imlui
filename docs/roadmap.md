# Roadmap

Work that is still open, and the decisions worth keeping about it. This page is the one list of open work: the
change that finishes an item takes it off this page, and [changelog.md](changelog.md) records what landed.

## Memory reliability

Goal: an imlui app's memory levels off and comes back down, whatever it does and however long it runs. In place: the
[leak suite](development.md#the-leak-suite) with its long mode and the [randomized churn](development.md#randomized-churn),
the `clang-asan` presets, the [memory stats, the overlay and the leak warnings](development.md#memory-stats-the-overlay-and-leak-warnings),
the cache registry and the rule that every per-ID or per-element structure is owned or bounded
([CODE_STYLE.md](../CODE_STYLE.md#memory-owned-or-bounded)), the [exit-time leak report](development.md#the-exit-time-leak-report),
[`tools/check.ps1`](development.md#before-merging-toolscheckps1) on every merge (the [CI](development.md#continuous-integration)
job), and the [soak tests](development.md#soak-tests) of the example apps. Left:

- **Longer soak runs.** The first runs were 75 minutes per app and renderer and found no leak in imlui. Left: runs of
  4 hours and more, before a release.
- **A bigger churn generator.** It grows with the library: custom elements, list models, `Canvas` painting, storage.
- **Other drivers.** With OpenGL a driver keeps a pool of framebuffer memory per window size (measured on NVIDIA:
  imlui's smoke app 38 → 48 MB, an app with many images 53 → 75 MB under fast resizing, flat after; SDL_GPU gives it back), and
  private bytes creep by 2 to 5 MB an hour outside the heaps, which SDL_GPU's don't. *Decided*: `renderer = "auto"` is
  Direct3D 12 on Windows ([Architecture](architecture.md#renderers), with the start-up costs measured). Left: the
  same measurements on AMD and Intel drivers.

## Fluent 2 (cross-platform)

Design `"fluent"` follows Fluent 2's web flavour (Fluent UI React v9), the same on every OS
([The Fluent design](theming.md#the-fluent-design)); its four steps landed ([changelog](changelog.md)). Left for later,
each small:

- **Controls**: v9 swaps a subtle button's, a checked toggle's and an outline tag's Regular icon for the Filled one on
  hover (imlui bundles Regular icons only); the validation message's icon is the Regular `error_circle`, not v9's
  DiamondDismiss12Filled (the icon subset has Regular 16 / 20 / 24 only); v9's small size also sets caption1 text and
  Regular button labels, which the size tokens don't.
- **Containers**: the Toast's intent icons are Regular (v9's are Filled, and its error icon is DiamondDismiss, not in
  the subset: `dismiss_circle` stands in); card sizes (small, large) and v9's 12dp medium padding; `Section`'s 12dp
  panel indent; `ListItem` keeps WinUI's row look and v9's selectable List isn't drawn; the drawer's items take the
  stack's spacing (v9's 2dp gap is `spacing = 0`); a shadow is cut where its parent clips; a menu reserves the icon slot
  per row (an `icon` prop), not menu-wide as v9's hasIcons does.
- **Navigation**: a rail's label wraps at spaces only, so one long word wider than the rail's 68dp of room is cut
  with an ellipsis.
- **Motion**: the toast's stack room (CollapseDelayed's size phase).
- **Text**: a text of more than 2000 bytes without wrapping keeps ImGui's line spacing.
- Screenshots against Fluent UI React's storybook, side by side.

## Audit fixes

A read-through of the whole library (2026-12-11) found no crash or memory-safety bug on a normal path. Its fixes are
the four "audit:" entries of the [changelog](changelog.md), after two earlier audits' ("audit fixes", "fix: second
audit"). Left:

- Canvas paths keep their commands outside Lua's heap (`PathData` in `src/imlui/lua/painter.cppm`, capped at 65 536
  commands), so the collector doesn't see them.
- Not read in that audit: docking, `font_check`, most of `imlui.types`, the calendar module, and the text editor,
  which came after it (`imlui.widgets.text_editor`, `imlui.text.edit_buffer`, `imlui.text.edit_layout`).

## Smaller binaries and optional features

Goal: an app pays only for what it uses. Done ([changelog](changelog.md)): element properties as data, SDL without
its dynamic API and with `SDL_LEAN_AND_MEAN`, a small logger of imlui's own in place of spdlog (-229.5 KB in every
program), a section per function in every target with safe identical-code folding (on Android and with lld on Linux
too), and the [optional features](features.md) (`FEATURES`), with their looks per skin and their
tests per feature and core-only. A program that names no feature is a third smaller than where the work started
([Binary size](architecture.md#binary-size)). The size budget weighs it, and each feature, on Windows, Linux, Android
and the web ([Size budget](development.md#size-budget)). Left:

- **Audio**: input devices and capture, then visualisation (the output devices, `playSound` and `AudioPlayer` are
  done: [audio](features.md#audio)).
- **Decisions on what was measured but not applied** ([Binary size](architecture.md#binary-size)): `-Oz` for the web
  (the `.wasm` -22%, the download -149 KB; slower code by an amount not measured yet: a frame-time comparison would
  decide), lld for `clang-linux-ship` (-179 KB, once the LLVM archive's `ld.lld` runs where `libxml2.so.2` is gone),
  Closure for the web's glue (needs `imlui.lib.js` to say `window.matchMedia`), and not linking the SDL_GPU renderer
  on the web (20 KB of SDL, more of imlui's).
- **Android x86_64's size budget entry** is from before the text editor (`tests/size/budget.cmake`; the arm64, web,
  Linux and Windows core entries were measured after it): measure it again.
- **A size budget entry for CI's Linux runner** (SDL with X11, Wayland and KMSDRM): the Linux job runs the check with
  `-NoSize` until one is added from a run's log ([Continuous integration](development.md#continuous-integration)).

## Text shaping

The optional feature [`textshaping`](features.md#textshaping) shapes and
reorders displayed text with HarfBuzz and SheenBidi (Arabic joins, Hebrew reads right to left inside English and the
other way, Devanagari's signs reorder and stack, joined emoji are one glyph and a variation selector picks the emoji or
the text look), through a hook in the core (`imlui.text.shaping`) and a hidden glyph font per face, with no change to
ImGui. How it works:
[Architecture](architecture.md#text-shaping-feature-srcimluifeaturestextshaping-target-imluifeature_textshaping).
Text, labels and buttons, tooltips, a Canvas's text and the snackbar are shaped, measured, wrapped and cut alike. A
`TextField` and a `TextArea` edit on the shaper's lines: the caret, the hit testing and the selection (two rectangles
where a selection crosses a change of direction) are where the shaper draws ([text editor](#text-editor)); a joined
emoji is one step of the caret, one Backspace or Delete and one unit of a selection. Rich text (a `Text` with `spans`
or `format = "markdown"`, selectable text, a `ListItem`'s `spans` and `supportingSpans`) is shaped part by part
(`imlui.text.text_layout`): a part the shaper takes wraps between its clusters and each of its pieces on a line is
drawn, measured and hit as the shaper draws it, so a joined emoji is one glyph, wrapping and the ellipsis never split
it, and a selection, a hit, a double click and Shift + an arrow take it whole.

Left:

- **Rich text across parts**: the parts of a line are put left to right in their order, so a right-to-left sentence
  whose words are in several parts (a bold Hebrew word in Hebrew text) has them in the wrong order; inside a part the
  shaper orders it. Each part's piece on a line finds its own direction. A joined emoji split between two parts is
  drawn as its pieces. A shaped part's line longer than 512 bytes is drawn whole every frame, where ImGui's text draws
  only what is in the view's width.
- **Right-to-left layout**: mirroring rows, alignment and icons for a right-to-left language; a Hebrew or Arabic line
  is still drawn from the left edge.
- **A wrapped paragraph's direction**: each wrapped line finds its own direction from its first strong letter, where
  the bidi algorithm takes the paragraph's.
- **ImGui's own widgets** (`Link`'s `TextLinkOpenURL`) and a **terminal**'s cells (the terminal draws characters).
- **Fonts**: none of the bundled faces has Arabic, Hebrew or Devanagari; an app names fonts that have them in the
  theme's `fallback` ([Fonts](theming.md#fonts)). *Decided*: it stays so; imlui doesn't look for a system font for a
  script by itself and bundles no font per script.

## Text editor

imlui's own text editor, in place of ImGui's `InputText`. Done: an editable text without drawing
(`imlui.text.edit_buffer`), its layout in one font (`imlui.text.edit_layout`, the shaper's carets, hit testing and
selection rectangles on a shaped line, several on a line in bidi text), the single-line editor and the multi-line one
(`imlui.widgets.text_editor`): every skin's `TextField` and `TextArea`, a `SpinBox`'s number and the time picker's
boxes use it, with `InputText`'s behaviour, each line drawn as it was measured (shaped or not); a `TextArea` wraps
long lines by default, its lines the design's line height apart, scrolled in its own view (Up/Down, Page Up/Down, the
mouse and a finger); in a terminal a wide character (CJK, emoji) takes two cells, the caret after it two on. An input
method's composition shows in the field, underlined, until it is committed (SDL's text editing events; the system
draws none). The `ColorPicker`'s picker is imlui's own (`widgets::colorPicker`, drawn as ImGui's `ColorPicker4` was),
so no element uses `InputText` and a ship build doesn't link `InputTextEx`. The old path is gone:
`imlui.input.text_edit_state` and the web keyboard's mirror answer for imlui's editor only, and the `imgui` module no
longer exports ImGui's text inputs (`InputText`, `InputScalar`, `SliderFloat`, `DragFloat`, `ColorEdit4`, ... whose
Ctrl + click or inputs reach `InputText`). What is left of `InputText` is the `ImGuiDemo` element's demo window (dev
builds only), which keeps a hardware keyboard on the desktop and nothing of imlui's own
([ImGuiDemo](elements.md#imguidemo)). `imlui.input.text_edit_state` tells the keyboard modules, the web keyboard's
mirror and the focus about the field being edited
([Architecture](architecture.md#widgets-srcimluiwidgets-namespace-imluiwidgets)). The Lua API on `TextField` and
`TextArea` ([Elements](elements.md#textfield--textarea)): the selection (`selectionStart`, `selectionEnd`, two-way, in
Lua's 1-based inclusive bytes; `select(from, to)`, its order putting the caret at either end; `onSelectionChanged`),
`maxLength` (code points), `inputFilter` (a function asked for each character typed or pasted) and `undo()` / `redo()`
with `canUndo` / `canRedo`; the field keeps its buffer (text, selection, history) while it lives, so an Undo button
works after the editing ended.

Left, in order:

- **Platforms**: tried by hand (2026-12-21) in a test app with a `TextField` of each kind, a `TextArea`, a
  `SpinBox` and a `ColorPicker`, besides each platform's tests. **Linux** (WSL, X11, Clang 22): the headless tests
  and, in a terminal (tmux), typing with wide characters, selecting, copy and paste, Enter to the next field, the
  `TextArea` wrapping and following its caret, the `SpinBox`. **Web**, desktop Chrome (headless, driven through its
  DevTools protocol): the mouse and the keys, the clipboard, the `TextArea`, the `SpinBox`, the picker; with touch
  emulation the page's field (its `inputmode`, `enterkeyhint`), typed and replaced words and a long press.
  **Android**, the emulator (API 36, x86_64, Gboard): each field's keyboard and action key, Next and Done, typing and
  suggestions, a tap and a long press, the keyboard reveal, a finger scrolling a `TextArea`, the number pad, the
  picker by a finger. **A phone's browser**: Chrome in that emulator, the same. Three fixes came of it (a finger
  scrolling a `TextArea` moved its caret, a finger's drag on the picker scrolled the page, a long press in Chrome on
  Android ended the editing). Not verified: real phones and tablets (only the emulator),
  a real IME on any platform (the composition is tested with synthetic events only), Wayland, a hardware keyboard on
  a phone. Android's keyboards and a phone's browser compose too, but send it as typed text (SDL's input connection,
  the page's field): showing their word being composed underlined would need the activity's and the page's side to
  report it.
- **Right-to-left editing**: a right-to-left paragraph laid out from the right (see
  [Right-to-left layout](#text-shaping)); the [`textshaping`](#text-shaping) feature's caret, selection and hit
  testing are done.

## Next

Follow-ups not scheduled yet:

- **Emoji, left after [color emoji on Windows](theming.md#fonts):** joined sequences (families and other zero width
  joiner sequences, flags, skin tones, keycaps) are one glyph, and a variation selector chooses between a character's
  text and emoji look, only with the [`textshaping` feature](#text-shaping) (in rich text and the editors too). COLR
  version 1 gradients, bitmap (CBDT, sbix) and SVG emoji fonts aren't drawn, and only Windows has an emoji font by
  default: Android (Noto Color Emoji is CBDT), Linux and the web have none; there an app names
  [`FEATURES twemoji`](features.md#twemoji), whose font has Emoji 14 and older (Emoji 15 and later come from the
  system's font, where there is one).

- **Keys, left after the [`Shortcut`](elements.md#shortcut) element and [`KeyHints`](elements.md#keyhints):** two OS
  windows are untested (the headless harness opens one: each viewport's content is a layer of its own, and the
  focused one's counts). A selectable `Text`'s own menu shows "Ctrl+C" and "Ctrl+A" as written, not through
  `keyLabel` as a `MenuItem`'s keys are (`src/imlui/ui/elements/text.cppm`).
- [The terminal](terminal.md#what-doesnt-show): images. An `Image` shows its `alt` text there; whether to draw it in
  half blocks is undecided.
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
- CI on more platforms: [CI](development.md#continuous-integration) runs `tools/check.ps1` on Windows and on Linux
  (clang with libc++, the leak suite and LeakSanitizer included). Left, on Linux: the window tests made blocking once
  they have passed on the runner for a while, the SDL_GPU ones under Mesa's lavapipe (SDL_GPU finds no Vulkan device
  under Xvfb), the runner's size budget entry ([above](#smaller-binaries-and-optional-features)), and libstdc++'s
  `std` module. `ui_tests.watch_failing` counts on frames being paced (its 200-frame cap): CI leaves it out under
  llvmpipe, and it was seen to fail on Windows while the session was locked.
- **Permissions on Linux.** [`permission()`, `requestPermission()` and `openAppSettings()`](lua-api.md#permissions)
  ask the OS on Android and read the privacy settings on Windows; elsewhere every name is granted. Left: Linux (the
  XDG desktop portals for the camera and location in a Flatpak or Snap sandbox).
- **Notifications beyond the subset.** [`notify`, `cancelNotification` and `onNotification`](lua-api.md#notifications)
  show, replace, cancel and hear taps on Windows, Android and Linux, for the run that showed them. Left: scheduled
  notifications (a time, repeating), actions (buttons, a reply field), launching a closed app by a tap with its payload
  (Windows' COM activator or protocol launch, Android's `PendingIntent` extras read at start, Linux's activation
  through the desktop entry), and images and progress. On Android, a group of imlui's own with a summary, so a tap on the collapsed bundle (now
  Android's summary: no tap reported, all cleared) at least keeps the notifications.
- **High contrast and reduced motion on Linux** ([High contrast](theming.md#high-contrast)): read them there (the
  desktop portal's `org.freedesktop.appearance` `contrast` and GNOME's `enable-animations`). Until then a theme there
  sets `highContrast` and `reducedMotion` itself.
- **Accessibility** (deferred: not planned for now). imlui exposes nothing to screen readers: Dear ImGui keeps no
  accessibility tree, so a screen reader sees an empty window. The plan, if it is taken up: each element type declares
  a role, a name and its states (`TypeBuilder` gains them, the built-in elements fill them in, Lua can override them
  per element: `accessibleName`, `accessibleRole`), the renderer builds a tree of the rendered elements every rendered
  frame with their laid out rects, and imlui hands it to the OS's own interface itself, with no library in between
  (UI Automation on Windows first, AT-SPI on Linux), and turns its actions (focus, click, set value, scroll into view)
  into input. Open questions: culled children (a screen reader expects the whole list), `Canvas`
  content, and ImGui widgets that own their own text (`TextField`, tables).
- **A feature's neutral look under a design with an opaque hover fill.** Pressed is the hover fill at a stronger
  alpha (`pressedFill()`), so an opaque `hoverFill` (Fluent's) presses to the same color: a pressed color token would
  tell them apart. Fluent's own looks don't show it; a skin of an app's with Fluent's tokens and no look of its own
  would. The terminal design takes `hoverFill` at a fixed 0.08 and not from `hoverOpacity`, which
  [Theming](theming.md#tokens) doesn't say.
- **The image atlas doesn't compact**: a page is released when its last image goes, so one small image keeps a page
  of 512 x 512.
- **Build and frame costs.** What was tried and measured on an element's build, the per-child checks, the standard
  globals in bindings and steady frames, and why the rest stays as it is: [Tried and
  measured](development.md#tried-and-measured). Open: `ui.__load`'s collector pause checks the heap only when an
  element is built, so a script's top level that makes a lot of garbage with no element built in between grows the
  heap until the next one or the load's end (a count hook would catch it, but slows every instruction while set).
- Docking look, left after the skin drew the dock areas ([Theming](theming.md#docking)): a floating group of docked
  windows that is an OS window of its own is one square pane group on the app's background (its corners the OS's);
  ImGui's tab-bar scroll arrows (a bar too narrow for its tabs) keep ImGui's glyphs, transparent when hovered; a
  window docked by a drag shows ImGui's own tab for its first frame; ImGui's dock tab bar is the frame height (32dp
  under Material), not Material's 48dp tab, and ImGui sizes each tab for its own font, so a label is centered in it
  rather than padded by the design's metrics; the hidden tab bar's corner triangle is invisible (dragging that corner
  still undocks). In a terminal, a line between two areas of a floating group doesn't join the group's border (by the
  code, `Lines::join()` in the docking feature's terminal look; not looked at in a run).
- **SDL_GPU and the other platforms** ([Renderers](architecture.md#renderers)): run SDL_GPU on Linux (Vulkan; Wayland
  and X11); it's been run on Windows and Android only. [Android](getting-started.md#android) builds, packages and runs on the
  emulator; left: real devices. SDL's surface counts the system gestures' insets in the safe area and `ImluiActivity`
  filters them out, which SDL could do itself one day. Pen and touch input (touch scrolling with
  fling, nested scrolling and overscroll, `Canvas` pointer, hover and gesture events with every pen axis, a zoomable
  `ScrollView`) was verified through injected events only; left: checking it on real hardware (the SDL event
  translation, the feel of the fling, the rubber band and the spring, and which axes real pens report).
- Windows without the system title bar ([Architecture](architecture.md#windows-without-a-title-bar)), left after
  `titleBar = false` and `TitleBar` landed: the system menu on Alt+Space and a right click on the bar (the OS shows it
  for `HTCAPTION`, untested), and the bar's accessibility (a screen reader sees no caption buttons). Linux (X11, Wayland's
  client-side decorations) is untested: SDL makes the window borderless with the same hit test there.

## Kept as designed

- `onFrame` callbacks run only on rendered frames (rendering is on demand); use `ui.requestFrame()`, a timer or
  `Canvas { animated = true }` for self-changing state.
- `ui.scheme()` returns a fresh copy of the 42 roles each call, so a script that changes its copy changes nothing
  else. It costs 1.5 µs in a release build (a role's name as a color, or `color.resolve("primary")`: 0.2 µs), so a
  hundred bindings that call it take 0.15 ms of a frame.
- The text caret asks for a frame at each blink, on and off (`widgets::secondsToCaretBlink`), so a field idling with the
  focus renders two frames every 1.2 s.
- The first emoji on Windows reads and checks the 13 MB Segoe UI Emoji in the frame that draws it
  ([Architecture](architecture.md#resources)): 14 to 16 ms, once a run (a release build). A read in the background was
  built and measured (2026-12-23) and not taken: it added 32 KB to every program, and the emoji came a frame or two
  after a blank of another width, which showed more than the pause.
- Monitor DPI changes are handled but can't be verified on a single-monitor 100 % setup.
- Injected mouse positions are overridden by the real cursor while the window is focused and the cursor is
  outside it (ImGui's SDL backend reads the global mouse then). The UI tests' watch mode works around it (it keeps
  the OS pointer at the injected position, see [Watching tests](ui-tests.md#watching-tests)); other code that injects
  mouse input into a focused window still meets it.
- Optional features are explicit, like skins: an app gets only the `FEATURES` it names, and none named is the core
  alone ([Optional features](features.md)). Tools for the app's developer stay in the core whatever their size
  ([What becomes a feature](features.md#what-becomes-a-feature)).
- macOS and iOS aren't supported for now, so this page lists no work for them; the code paths and the notes about
  them in the other pages stay as they are.
- A window without the system title bar shows no Windows 11 **snap layouts** flyout over its maximize button, and
  that isn't planned: `WM_NCHITTEST` would have to answer `HTMAXBUTTON` there, which SDL's hit test can't return (its
  results are the caption, the edges and the client), so it would take a window procedure of our own around SDL's.
  Win+Z still opens the flyout.
