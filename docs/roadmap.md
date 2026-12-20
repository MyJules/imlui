# Roadmap

Work that is still open, and the decisions worth keeping about it. Each step lands as its own commit on `master`;
[changelog.md](changelog.md) records what landed.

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
  imlui's smoke app 38 → 48 MB, imlui-steam 53 → 75 MB under fast resizing, flat after; SDL_GPU gives it back), and
  private bytes creep by 2 to 5 MB an hour outside the heaps, which SDL_GPU's don't. *Decided*: `renderer = "auto"` is
  Direct3D 12 on Windows ([Architecture](architecture.md#renderers), with the start-up costs measured). Left: the
  same measurements on AMD and Intel drivers.
- **Other platforms.** On Linux the leak suite, in long mode too, and every headless test under AddressSanitizer +
  UBSan + LeakSanitizer (which Windows doesn't have) pass, and [CI](development.md#continuous-integration) runs them on
  every change ([Building on Linux](development.md#building-on-linux)). Left: macOS.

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
- **Motion**: the toast's stack room (CollapseDelayed's size phase).
- **Text**: a `TextArea`'s editing lines keep ImGui's spacing (ImGui's multi-line input lays them out); text of more
  than 2000 bytes without wrapping too.
- Screenshots against Fluent UI React's storybook, side by side.

## Audit fixes

A read-through of the whole library (December 2026) found no crash or memory-safety bug on a normal path. Its fixes
are in the [changelog](changelog.md) (the four "audit:" entries). Left:

- Canvas paths keep their commands outside Lua's heap (`PathData` in `src/imlui/lua/painter.cppm`, capped at 65 536
  commands), so the collector doesn't see them.
- Not read in the audit: docking, TextArea, `font_check`, most of `imlui.types`, the calendar module.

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
- **A size budget entry for CI's Linux runner** (SDL with X11, Wayland and KMSDRM): the Linux job runs the check with
  `-NoSize` until one is added from a run's log ([Continuous integration](development.md#continuous-integration)).

## Text shaping (in progress, branch `text-shaping`)

Design note for the optional feature `textshaping` (phase 1: displayed text, not editing). It becomes
[Architecture](architecture.md) and [features](features.md) text when it lands.

- **Hook in the core.** A module of the core, `imlui.text.shaping`, holds a `Shaper` (a few function pointers, null
  by default) and the functions the core's text code calls instead of ImGui's: `textExtent` (for
  `ImFont::CalcTextSizeA`), `calcTextSize` (`ImGui::CalcTextSize`), `addText` (`ImDrawList::AddText`),
  `wordWrapPosition` (`ImFont::CalcWordWrapPosition`), `textUnformatted` (`ImGui::TextUnformatted`) and
  `clusterStart` (where `fitText` may cut). Without a shaper each is the ImGui call it replaces, so a program
  without the feature behaves as before, for one null check. With one, a string goes to the shaper only when it holds
  a character ImGui's one-glyph-per-character drawing gets wrong (right-to-left scripts, combining marks, the scripts
  that reorder or join, joiners, variation selectors, skin tones, regional indicators, keycaps); pure ASCII and every
  other string still go through ImGui, unchanged. The feature sets the shaper when its program registers its types,
  as markdown sets its parser.
- **Glyph IDs, not code points.** ImGui's glyph cache (`ImFontBaked`) is indexed by code point, and a shaped glyph
  (an Arabic medial form, a family emoji) has none. ImGui 1.93 maps a code point to a glyph index of a given source
  (`ImFont::AddRemapCodepointToGlyphIndex`): the shaper gives each text face a hidden **glyph font**, an atlas font
  with the same sources (same bytes, scales, offsets, exclusions, the color loader, the deferred emoji fonts), whose
  code points 0x100 and up are handed out one per (source, glyph) pair the shaper meets and remapped to it. A shaped
  glyph is then drawn as ImGui draws a character: rasterized and packed by the source's own loader, color (COLR)
  glyphs included, at every size, cached, repacked and freed by ImGui. Its index stays small (it holds only the glyphs
  shaped), so a baked size costs a few KB. The font library tells the shaper when it removes a face
  (`setFontRemovedHook`), and the glyph font goes with it, before the bytes do.
- **Runs.** Per paragraph (split at `'\n'`): bidi levels (SheenBidi, the paragraph's direction from its first strong
  character; only when it has a right-to-left character), a source per grapheme-like cluster (base, marks, joiners
  and what they join, variation selectors, skin tones, tags, keycap, a pair of regional indicators): the first source
  of the face that has the base and the cluster's other characters, as ImGui picks one for a character (exclusion
  ranges kept), with U+FE0F trying the emoji fonts first and U+FE0E trying them last; the script (HarfBuzz's Unicode
  data, Common and Inherited take their neighbours'). A run is a stretch of one level, source and script, shaped by
  HarfBuzz (its own OpenType shaper and Unicode data, no FreeType, ICU or glib; `HB_TINY`) with the run's paragraph
  as context, default ignorables removed.
- **Lines.** Each cluster's advance is summed in logical order; lines break after blanks as ImGui's do, never inside
  a cluster (a word longer than the line is cut at a cluster). A line is reordered for display by SheenBidi's line
  (rules L1, L2): its visual runs, and in each the shaped runs in logical or reverse order and their glyphs.
  Positions are kept at a font size of 1, so one layout serves every size.
- **Cache.** Text is drawn again every frame: a layout is cached by (glyph font, text, wrap width over size), and a
  frame looks it up (a hash of the text) and walks its glyphs. Bounded: when it reaches its size it starts over, as
  `capCenter`'s does. Registered with the cache registry.
- **Measuring and wrapping agree with drawing** because they read the same layout: `textExtent`, `calcTextSize` and
  `wordWrapPosition` give what `addText` draws.
- **Scope of phase 1.** Text, labels and buttons (the skins' `draw::drawText`, `measure`, `fitText`), tooltips, a
  Canvas's text and the snackbar. Left: rich text (`spans`, `format = "markdown"`, selectable text: per-character
  layout in `imlui.text.text_layout`), editing (TextField, on ImGui's InputText), mirroring the layout for
  right-to-left, a wrapped paragraph's direction (each line's own for now), and a terminal (its cells).
- **Fonts.** The bundled faces have no Arabic, Hebrew or Devanagari. An app names fonts that have them in its theme's
  `fallback` (Windows: `system:/fonts/segoeui.ttf` for Arabic and Hebrew, `system:/fonts/Nirmala.ttc` for
  Devanagari); nothing is bundled.

## Next

Follow-ups not scheduled yet:

- **Emoji, left after [color emoji on Windows](theming.md#fonts):** joined sequences (families and other zero width
  joiner sequences, flags, skin tones, keycaps) show as their parts, and a variation selector doesn't choose between a
  character's text and emoji look: both need text shaping. COLR version 1 gradients, bitmap (CBDT, sbix) and SVG emoji
  fonts aren't drawn, and only Windows has an emoji font by default: Android (Noto Color Emoji is CBDT), Linux, macOS
  (Apple Color Emoji is sbix) and the web have none; there an app names [`FEATURES twemoji`](features.md#twemoji),
  whose font has Emoji 14 and older (Emoji 15 and later come from the system's font, where there is one). The
  first emoji on Windows without it reads and checks the 13 MB Segoe UI Emoji in the frame that draws it (see
  [Architecture](architecture.md#resources)); a background read would hide that pause.

- **Keys, left after the [`Shortcut`](elements.md#shortcut) element and [`KeyHints`](elements.md#keyhints):** two OS
  windows are untested (the headless harness opens one: each viewport's content is a layer of its own, and the
  focused one's counts); the Fluent font may lack the Mac's modifier glyphs (⌘⌥⇧⌃) that `KeyHints` draws there.
- [The terminal](terminal.md#what-doesnt-show): images (half blocks), a slider's value label, and the UI tests'
  `--watch` in it. A Plot's and a Canvas's lines are done ([braille dots](terminal.md#charts-and-canvas-lines)).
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
  (clang with libc++, the leak suite and LeakSanitizer included). Left: a macOS job, with the leak suite there
  ([Memory reliability](#memory-reliability)); on Linux, the window tests made blocking once they have passed on the
  runner for a while, the SDL_GPU ones under Mesa's lavapipe (SDL_GPU finds no Vulkan device under Xvfb), a Linux size
  budget, and libstdc++'s `std` module.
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
  still undocks).
- **SDL_GPU and the other platforms** ([Renderers](architecture.md#renderers)): run SDL_GPU on macOS (Metal) and Linux
  (Vulkan; Wayland and X11), and make it the default on macOS, where OpenGL is deprecated, once it holds there (it's
  been run on Windows and Android only). [Android](getting-started.md#android) builds, packages and runs on the
  emulator; left: real devices. SDL's surface counts the system gestures' insets in the safe area and `ImluiActivity`
  filters them out, which SDL could do itself one day. iOS isn't started. Pen and touch input (touch scrolling with
  fling, nested scrolling and overscroll, `Canvas` pointer, hover and gesture events with every pen axis, a zoomable
  `ScrollView`) was verified through injected events only; left: checking it on real hardware (the SDL event
  translation, the feel of the fling, the rubber band and the spring, and which axes real pens report).
- Windows without the system title bar ([Architecture](architecture.md#windows-without-a-title-bar)), left after
  `titleBar = false` and `TitleBar` landed: the system menu on Alt+Space and a right click on the bar (the OS shows it
  for `HTCAPTION`, untested), and the bar's accessibility (a screen reader sees no caption buttons). macOS (traffic
  lights: SDL can keep them with a transparent title bar, not done) and Linux (X11, Wayland's client-side decorations)
  are untested: SDL makes the window borderless with the same hit test there.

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
- Optional features are explicit, like skins: an app gets only the `FEATURES` it names, and none named is the core
  alone ([Optional features](features.md)). Tools for the app's developer stay in the core whatever their size
  ([What becomes a feature](features.md#what-becomes-a-feature)).
- A window without the system title bar shows no Windows 11 **snap layouts** flyout over its maximize button, and
  that isn't planned: `WM_NCHITTEST` would have to answer `HTMAXBUTTON` there, which SDL's hit test can't return (its
  results are the caption, the edges and the client), so it would take a window procedure of our own around SDL's.
  Win+Z still opens the flyout.
