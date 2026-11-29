# Roadmap

Work planned or in progress, in order. Each step lands as its own commit on `material-ui`; [changelog.md](changelog.md)
records what landed.

## Next

Follow-ups not scheduled yet:

- Skins, after Material and Fluent landed: under Material the tokens are informational only. `theme { tokens = ... }`
  restyles Fluent, but the Material widgets keep Material 3's own metrics (the `md::` widgets read no tokens, and
  the Material skin's `tokens()` returns `materialTokens()` whatever the theme overrides), so a token-driven Material would
  mean every `md::` widget drawing from `skin().tokens()`, with Material's metrics as the defaults.
- clang-tidy 22.1.7 crashes in `readability-identifier-naming` on some modules, a clang-tidy bug triggered by the
  mix of global-module-fragment includes and `import std` (see [Development](development.md#clang-tidy-and-clice)):
  report it upstream with a reduced repro, and re-check with the next LLVM release.
- **Run `tidy` (and the sanitizer preset) in CI**: no CI yet, GitHub Actions deferred. When it lands, it runs `tidy`,
  `lua_check` and the `clang-debug-headless` / `clang-asan-headless` test presets (no GL smoke tests).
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
  as much to build (a pool allocator per Lua state, the constructors' short path), a `Repeater`'s bulk build runs
  without the collector (from its 64th delegate, bounded by the heap's growth), and an element's C++ instance lives
  in its `__native` userdata (one allocation per element): `tiles`/`controls` at 5000 about 18% faster than before
  those two. What's left: the Lua side of building a delegate (tables, closures, `state`/`bind`, the scope), the
  `Box` (272 bytes per element, some of it singleton-only), and pausing the collector for a script's own bulk build
  too (`ui.__load` of a page built eagerly: the bench's `eager`). Lua's generational GC made no measurable difference
  (tried; not switched). A lazily built `Repeater` would change what it means (all its children exist), so long lists
  stay `ListView`'s job.
- What SDL3 opens up, left after the SDL_GPU renderer landed ([Renderers](architecture.md#renderers)): run SDL_GPU
  on macOS (Metal) and Linux (Vulkan; Wayland and X11), and make it the default on macOS, where OpenGL is deprecated,
  once it holds there (it's been run on Windows only, Direct3D 12 and Vulkan); mobile targets (Android, iOS), not
  buildable on the development machine (no Android NDK; they would use SDL_GPU or GLES, not desktop OpenGL 3.3).
  Pen and touch input landed (touch scrolling with fling, `Canvas` pointer events and gestures, the pen's pressure and
  tilt; see [changelog](changelog.md)); left: checking it on real hardware (it was verified through injected events
  only), overscroll feedback at a view's ends, scroll views handing a drag on to an outer one at their end (nested
  scrolling), pinch-to-zoom outside a `Canvas`, and a pen's hover and the other pen axes (distance, slider, barrel
  pressure) in Canvas events.

## Kept as designed

- `onFrame` callbacks run only on rendered frames (rendering is on demand); use `ui.requestFrame()`, a timer or
  `Canvas { animated = true }` for self-changing state.
- Text-caret blink is driven by 100 ms frame requests (approximate).
- Monitor DPI changes are handled but can't be verified on a single-monitor 100 % setup.
- Injected mouse positions are overridden by the real cursor while the window is focused and the cursor is
  outside it (test tooling only; `native.injectKey` covers most automated checks).
