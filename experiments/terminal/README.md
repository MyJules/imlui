# imlui in a terminal (proof of concept)

The same Lua app, drawn in a terminal: a skin that measures and draws in character cells, and a host that turns ImGui's
draw data into a grid of cells and the terminal's bytes into ImGui input. Not part of the library; nothing in `src/`
knows about it. Built with `-DIMLUI_TERMINAL_POC=ON`.

| File | Part |
|---|---|
| `cells.cppm` | `Cell`, `Grid`, the size of a cell (8 x 16 dp) |
| `cell_font.cppm` | an `ImFontLoader` whose every glyph is one or two cells wide, for every face |
| `cell_renderer.cppm` | ImGui's draw data -> `Grid` |
| `screen.cppm` | the terminal: raw mode, size, `Grid` -> escape sequences (what changed only), restored on exit |
| `input.cppm` | the terminal's bytes -> key, text, mouse, paste events -> ImGui |
| `skin/` | the `terminal` skin |
| `tests/io_test.cpp` | `imlui_terminal_io_tests`: the escape sequences, the parser, the events in ImGui; on Windows a real `Screen` and the demo in a pseudo console |
| `dump.cppm` | for pictures without a terminal: a script of input, a `Grid` as a colored HTML page |
| `host.cppm`, `main.cpp`, `app/` | the frame loop on `imlui.testing.headless_frame`, and the demo app |

`imlui_terminal_demo --dump [--size 100x30] [--play "Tab*2 Space click:5,6 type:Ada"] [--html page.html]` prints one
settled frame as text, after the steps of `--play` (`terminal::play()` lists them), and writes it in colors.

## Rules

- A cell is 8 x 16 dp at scale 1, zoom 1. Everything the skin lays out starts and ends on cell edges: widths are
  multiples of 8, heights multiples of 16. The design's spacing is 16 (2 columns, 1 row).
- All text is one size: every text style is 16 px high, weight by style (bold titles).
- The skin draws lines, boxes and marks as characters (`┌─┐│└┘`, `[x]`, `▏`, ...) through imlui's text drawing. Thin
  strokes (under a cell) don't show: the renderer samples a shape at each cell's center.
- A fill covering a cell's center sets its background and erases its character; a translucent one (a scrim) blends
  over the background and the character's color.
