# imlui in a terminal (proof of concept)

The same Lua app, drawn in a terminal: a [backend](../../docs/features.md#backends) that turns ImGui's draw data into a
grid of character cells and the terminal's bytes into ImGui input, and a skin that measures and draws in cells. Built
with `-DIMLUI_TERMINAL_POC=ON`, on Windows, Linux and macOS.

```powershell
cmake --preset clang-debug -DIMLUI_TERMINAL_POC=ON
cmake --build build/clang-debug --target imlui_terminal_demo imlui_both_demo
build/clang-debug/bin/imlui_terminal_demo                   # the app in this terminal, with no SDL in the program
build/clang-debug/bin/imlui_both_demo                       # the same app in a window...
build/clang-debug/bin/imlui_both_demo --backend terminal    # ...or in this terminal
```

Tab and the arrows move, Space and Enter press, F2 to F4 change the page, the mouse works, Ctrl+Q quits (Ctrl+C too,
outside a text field, where it copies).

An app of yours needs the option on and `SKINS terminal FEATURES terminal` in its `imlui_add_app`. Nothing else in it
changes.

Hot reload works as in a window: a saved script shows at once, and one with an error shows the error over the app. Log
lines wait until the app quits.

An app for both leaves the sizes of controls to the design: a `ListView` with `itemHeight = 16` (a terminal's row) draws
Material's 56 dp rows over each other in a window.

| File | Part |
|---|---|
| `backend/` | the `terminal` feature |
| `backend/feature.cppm` | its entry: the name, the window, the design it draws with |
| `backend/terminal_window.cppm` | `TerminalWindow`, the Engine's window: a frame's begin, draw and present, the wait for input |
| `backend/cells.cppm` | `Cell`, `Grid`, the size of a cell (8 x 16 dp) |
| `backend/cell_font.cppm` | an `ImFontLoader` whose every glyph is one or two cells wide, for every face |
| `backend/cell_renderer.cppm` | ImGui's draw data -> `Grid` |
| `backend/screen.cppm` | the terminal: raw mode, size, `Grid` -> escape sequences (what changed only), restored on exit |
| `backend/input.cppm` | the terminal's bytes -> key, text, mouse, paste events -> ImGui |
| `skin/` | the `terminal` skin, on Material's |
| `app/` | the demo app |
| `harness/` | an app drawn into a `Grid` without a terminal, a script of input, a `Grid` as a page in colors |
| `tests/` | the cells, the input and output (on Windows with a real `Screen` and the demos in a pseudo console), the skin, and that a program for the terminal alone has none of SDL |

`imlui_terminal_dump [--size 100x30] [--play "Tab*2 Space click:5,6 type:Ada"] [--html page.html]` prints the demo's
settled frame as text, after the steps of `--play` (`terminal::play()` lists them), and writes it in colors.

## Rules

- A cell is 8 x 16 dp at scale 1, zoom 1. Everything the skin lays out starts and ends on cell edges: widths are
  multiples of 8, heights multiples of 16. The design's spacing is 16 (2 columns, 1 row).
- All text is one size: every text style is 16 px high, weight by style (bold titles).
- The skin draws lines, boxes and marks as characters (`┌─┐│└┘`, `[x]`, `▏`, ...) through imlui's text drawing. Thin
  strokes (under a cell) don't show: the renderer samples a shape at each cell's center.
- A fill covering a cell's center sets its background and erases its character; a translucent one (a scrim) blends
  over the background and the character's color.

## Limits

- An emoji beyond U+FFFF shows as `�`: ImGui is built with 16-bit characters.
- An image is a flat gray area. A Canvas shows its fills, not its thin lines.
- Icons are drawn with the terminal font's characters, which not every font has.
- The focus of a `ListView` itself and a slider's value label aren't drawn. Some less used controls still look like
  Material's, drawn in cells.
- `audio` and `filedialogs` bring SDL into the program. A file dialog has no window to belong to.
- Copying uses the terminal's own sequence (OSC 52), which some terminals turn off. Pasting is the terminal's.
- It isn't part of an installed imlui, and not for Android or a browser.
