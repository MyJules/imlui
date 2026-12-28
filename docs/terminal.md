# In a terminal

An imlui app can run in the terminal it was started in: the same Lua, the same elements, drawn in characters. The
keyboard and the mouse work, a saved script reloads, and the program has no SDL and no GPU code. Windows, Linux and
macOS.

- [Making one](#making-one)
- [Keys and the mouse](#keys-and-the-mouse)
- [Laying it out](#laying-it-out)
- [Colors](#colors)
- [Other skins](#other-skins)
- [Charts and canvas lines](#charts-and-canvas-lines)
- [What doesn't show](#what-doesnt-show)
- [Testing](#testing)
- [Cells](#cells)

## Making one

The terminal is a [backend](features.md#backends) with a skin of its own. Nothing else in the app is different:

```cmake
imlui_add_app(my_tool main.cpp BACKENDS tui SKINS terminal)                  # the terminal alone
imlui_add_app(my_app main.cpp BACKENDS gui tui SKINS material terminal)   # both
```

An app with both starts in the first one named; `my_app --backend tui`, `IMLUI_BACKEND=tui` or
`EngineConfig::backend` picks the other. A script that names no `design` gets each backend's own look.

Log lines wait until the app quits, as they would break the picture; a file gets them at once (`imlui::log::addFileSink`).

## Keys and the mouse

Tab and the arrows move the focus, Space and Enter press, Esc closes a menu, a dialog, a bottom sheet or a drawer. While
one of these is open the focus stays in it, and goes back to what opened it when it closes. The mouse clicks, drags and
scrolls in terminals that report it (nearly all do). The terminal's own text selection then needs Shift held.

**The app's keys are the app's**: nothing is bound by itself, so give it a way out, and say so on the screen. A
[`Shortcut`](elements.md#shortcut) at the top of the tree, with `scope = "app"` so it works under a dialog too:

```lua
ApplicationWindow {
    Shortcut { "Ctrl+Q", scope = "app", hint = "quit", onActivated = function() window:close() end },
    -- the app's content
}
```

A terminal says which character was typed, not with which keys, so a shortcut for one is named as on a US keyboard,
whatever the user's: `"Shift+Slash"` is `?`, `"Shift+Semicolon"` is `:`, `"Shift+P"` is a capital P.
[`keyLabel()`](lua-api.md#keylabelkeys---string-keypartskeys---list) shows them so in a hint: `keyLabel("Shift+Slash")`
is `?` and `keyLabel("Shift+P")` is `P`, `keyLabel("P")` is `p`.

Ctrl+C is a key too. It copies in a text field or from a selected `Text`, and runs the app's own `Shortcut { "Ctrl+C" }`.
Where nothing takes it, it closes the app, as it ends any program in a terminal: an app whose script has an error can be
left that way as well.

Characters that arrive together, typed fast or over a slow connection, are keys one after the other: in `/cat`, a
`Shortcut { "Slash" }` can focus a search field and `cat` is typed there. A paste is text only and runs no shortcut. A
terminal that doesn't mark pastes sends one as if it were typed, so more than 16 characters at once count as a paste.

A key held down arrives as presses one after the other, so every `Shortcut` fires again and again while its key is held,
also one without [`repeats`](elements.md#shortcut).

A few combinations never arrive, as a terminal sends the same bytes for both: Ctrl+I is Tab, Ctrl+M is Enter. Others are
the terminal's own (Ctrl+Shift+C).

imlui's own [zoom](lua-api.md#scaling-and-zoom) is off, as a character has one size: writing `window.zoom` and
`window:zoomBy()` do nothing here. The terminal has its zoom, usually Ctrl + `+` and Ctrl + `-`.

## Laying it out

A character is 8 x 16 dp, so a terminal of 80 x 24 is 640 x 384 dp. Sizes and spacings in multiples of those land on
whole characters; others are rounded to them. The design's own spacing is 16: two columns, or one row.

- Leave the height of rows and controls to the design. A `ListView` with `itemHeight = 16` (a row of text) draws
  Material's 56 dp rows over each other in a window.
- A terminal can be any size, and 80 x 24 is common. `sizeClass()` is `"compact"` below 75 columns, as on a phone, so
  [responsive layouts](lua-api.md#window-size-and-adaptive-layouts) work here too; put what may not fit in a `ScrollView`.
- `inTerminal` is `true` here, for what should differ: `padding = inTerminal and 0 or 24`.

## Colors

The `terminal` skin is dark unless the theme says otherwise: `theme { dark = false }` is light, `"system"` follows the
OS's light or dark mode. A key can switch it:

```lua
local look = themeState { dark = true }
Shortcut { "F6", scope = "app", onActivated = function() look.dark = not look.dark end } -- in the tree
```

Its palette has a red, a green and a yellow for the status roles: `error` `#F7768E`, `success` `#9ECE6A` and `warning`
`#E0AF68` dark (`#B32046`, `#33691E` and `#8A5300` light), so `color = "success"` is the terminal's green
([Color roles](theming.md#color-roles)). A snackbar's bar is in its `intent`'s color.

The theme's colors show as they are in terminals with all 16 million, which most have. Others get the nearest of their
256 or 16; a text whose color would come out as its background's is black or white instead.

How many there are comes from what the terminal says (`COLORTERM`, `TERM_PROGRAM`, `TERM`; the Windows console has all).
Where that is wrong, `IMLUI_TERMINAL_COLORS` decides: `16`, `256` or `true`.

## Other skins

Material or Fluent draw in a terminal too, when the theme names them or the program links no `terminal` skin (which
logs a warning), but roughly: they measure in dp, so their controls start and end inside characters. Outlines, circles
and radio buttons' rings, thinner than a character, don't show, and buttons have ragged edges.

The `terminal` skin works in a window as well (`theme { design = "terminal" }`), with a monospaced font; lines meet only
when the font's characters are exactly half as wide as they are high.

## Tables, dates and colors

The optional features' controls have a look of their own here, with the keyboard first:

- A [Table](elements.md#table)'s header and rows are one row of characters each. A `rowHeight` is cut to whole rows (40
  is two). A table with a `height` is one Tab stop: Enter goes into it, the arrows move over the headers and rows, Space
  or Enter sorts or selects, Escape leaves.
- A [TreeNode](elements.md#treenode) is `▾ label`, or `▸ label` while closed, and what it holds lies two columns in.
- A [Calendar](elements.md#calendar) is eight rows, 28 columns wide unless it has a `width`. Today is in brackets. Down in
  a [DatePicker](elements.md#datepicker) or a [TimePicker](elements.md#timepicker) opens its calendar or its list of
  times; typing works too.
- A [ColorPicker](elements.md#colorpicker) opens a track each for the hue, the saturation and the value (`H`, `S`, `V`;
  `A` is the opacity), moved with Left and Right, Page Up and Page Down (a tenth), Home and End, and the hex box.
- A [KeyHints](elements.md#keyhints) line (`FEATURES keyhints`) is one row: each key in the accent color with a space at
  each side, then what it does in a quieter one, ` ↑↓ move  Space stage  ? help  Ctrl+Q quit`, the keys as they are
  typed here (`?`, `r`). A click on a hint does what its key does.

## Docking

With [`FEATURES docking`](features.md#docking) and `ApplicationWindow { docking = true, padding = 0 }`, a
[DockSpace](elements.md#dockspace) splits the terminal into areas: a row of tabs each, and lines between them. Every area
is a whole number of characters, whatever the terminal's size. The selected tab is a block, in the accent color where
the keyboard focus is.

The mouse does what it does in a window: click a tab, drag the line between two areas, drag a tab to another area (the
blocks that appear are where it can go) or out of them all, where it floats. A floating group of areas has a border, and
the lines between its areas join it (`┬`, `┴`, `├`, `┤`).

The keyboard has no keys of its own for it. Bind the ones you like with [`Shortcut`](elements.md#shortcut)s:

```lua
local dock = DockSpace { layout = { split = "left", ratio = 0.25, "files", "editor" } }

-- Each { keys, what it does }.
local keys = { { "F6", function() dock:selectTab("next") end } }
for side, key in pairs { left = "LeftArrow", right = "RightArrow", up = "UpArrow", down = "DownArrow" } do
    keys[#keys + 1] = { "Alt+" .. key, function() dock:focusArea(side) end }
    keys[#keys + 1] = { "Alt+Shift+" .. key, function() dock:moveWindow(side) end }
    keys[#keys + 1] = { "Ctrl+Alt+" .. key, function() dock:resizeArea(side) end }
end

ApplicationWindow {
    docking = true, padding = 0,
    Repeater { model = keys, delegate = function(key) return Shortcut { key[1], onActivated = key[2] } end },
    dock,
    -- its Windows
}
```

Tab stays inside the area that has the focus, so an app needs `focusArea` at least. `resizeArea` moves a border by two
columns or one row. A DockSpace's smallest area is four columns and one row.

## File dialogs

A terminal has no file dialogs, so with [`FEATURES filedialogs`](features.md#filedialogs) imlui shows its own for
`pickFile`, `pickFiles`, `pickSaveFile` and `pickFolder`. It opens over whatever the app shows, a Dialog or a menu too,
and the script is the same as in a window ([File dialogs](lua-api.md#file-dialogs-and-the-users-files)).

The list has the focus when it opens, the name field when it saves. Tab goes from part to part.

| Key, in the list | |
|---|---|
| Up, Down, Page Up, Page Down, Home, End | Move. |
| Letters | Go to the next name that starts with them. |
| Enter | Opens the folder, or takes the file. With files marked, takes those. |
| Space | Marks a file (`pickFiles`). Marks stay when you go to another folder. |
| Backspace | To the folder around, as the row `..` does. Above a drive or `/` are the home folder and the drives. |

| Key, anywhere | |
|---|---|
| F8 | Shows the hidden files, or hides them again. |
| Esc | Cancels. |

- **The mouse**: a click selects, a second click on the row or a double click opens. In `pickFiles` a click marks.
- **The path at the top** can be typed: a folder to go to, or a file to take; `~` is the home folder, nothing at all
  lists the drives. Open, Save or Choose takes a path typed without Enter; a move in the list drops it.
- **Saving**: the name starts selected, so typing replaces it. A click on a file takes its name. It asks before a file
  is replaced, and adds no extension.
- **A folder** is chosen from inside: go into it, then Choose.

While it shows, the app's [`Shortcut`](elements.md#shortcut)s don't fire, nor does its `onBack`: the picker is a dialog,
the top layer of keys. Those with `scope = "app"` still do (`Shortcut { "Ctrl+Q", scope = "app", onActivated =
function() window:close() end }`), F8 aside, which is the picker's.

## Charts and canvas lines

Lines are braille characters: each cell is a grid of 2 x 4 dots (`⠁` to `⣿`), 4 x 4 dp each.

```
Sine
  │
 1┤ ⢀⠤⠊⠉⠑⢄
  │⢀⠇     ⠱⡀
 0┤⠁       ⠘⢄     ⢠⠊
  │         ⠈⠢⣀⣀⣀⠤⠊
-1└─────────────────
```

- A [Plot](elements.md#plot) (`FEATURES charts`) is drawn in characters: the y axis at its left, its minimum the
  `└───` base line under the plot, each row worth an equal part of the range. A row's value is its top edge's: a line's
  dots for that value are the row's top ones, and a bar that reaches it fills the row. The labels are evenly spaced,
  always: a `┤` and the row's value every 2 rows or more from the base line up (at most 6 labels). An automatic range is
  widened so they come out round (the stride and a step of 1, 2, 2.5 or 5 x 10^n that span the data in the least
  range: 0 to 8 over 8 rows labels 0, 2, 4, 6, 8; over 7 rows the range goes to 8.75 and the labels are 0, 2.5, 5,
  7.5); a fixed `min`/`max` is kept, labelled every few rows where the step is round, else at its ends. Its size is whole cells: 40 columns, 10 rows unless set. The area under the line (`fill`) is
  the cells entirely under it, tinted in the series' color (`charts.areaOpacity`), with no fade. Bars are whole columns
  of `█`, their ends in eighths of a cell (`▁▂▃▄▅▆▇`); a bar that hangs from its base line (a negative one) ends in a
  cell of its color with the eighths it leaves in the background's. The base line is on a cell's edge. The hover
  readout snaps to the cell column under the mouse (two dots): the column is tinted and the value shows above its
  point. A Plot draws so under any skin, as long as the program links the terminal skin.
- A [Canvas](elements.md#canvas)'s strokes are dots: `line`, `polyline`, `arc`, `bezier`, `quadBezier`, a path's
  `stroke`, and the outlines of `rect` and `circle`, scaled, turned and clipped as in a window, curves as smooth as the
  dots allow. Fills are the cells' backgrounds, as before, so the dots show over them, whatever the order they were
  drawn in. Text and icons on the canvas keep their cells: no dots there.
- A line is one dot wide, whatever its `thickness`. A cell has one color: where two lines put dots in a cell, the one
  drawn last gives it its color, and every dot stays.
- Nearly every terminal font has the braille characters. The classic Windows console with Consolas has none (Windows
  Terminal's Cascadia has them): there, lines are boxes.

## What doesn't show

- An [Image](elements.md#image) shows its `alt` text, a line, or nothing.
- Icons are drawn with the terminal font's own characters, which not every font has.
- An emoji made of several characters (a family, a skin color) shows as its parts, as terminals don't agree on them.
- A [Video](elements.md#video) is its sound and its `alt` text; its pictures aren't decoded, and it has no full screen.
  Its `subtitles` are a line under that text, whose place is kept while there are none; the controls' button for them
  is `≡` while they show and `−` while they don't.
- `audio` brings SDL into the program, and so does `video`.
- Copying uses the terminal's own sequence (OSC 52), which some turn off. Pasting is the terminal's.

## Testing

The app's [UI tests](ui-tests.md#in-the-terminal) run in the terminal's characters too, without a terminal, and can look
at the screen as text.

## Cells

For work on the backend and its skin. How the parts fit together: [Architecture](architecture.md#backends).

- A cell is 8 x 16 dp at scale 1, zoom 1. Everything the skin lays out starts and ends on cell edges: widths are
  multiples of 8, heights multiples of 16.
- All text is one size: every text style is 16 px high, weight by style (bold titles).
- What the skin's controls share is `imlui.skin.terminal.tui`: sizes in cells, characters, and the colors of a focused,
  hovered, pressed and disabled control (`tui::inkIn`). A feature's terminal look
  (`src/imlui/features/<feature>/looks/terminal.cppm`) draws with it, as an app's own control can. The design's
  shared `hoverFill` and `pressedFill` tokens are Material's state layer (`onSurface` at `hoverOpacity` and
  `pressedOpacity`, [Tokens](theming.md#tokens)): no control of the skin draws with them, only a feature's neutral
  look, where a feature has no terminal look.
- The skin draws lines, boxes and marks as characters (`┌─┐│└┘`, `[x]`, `▏`, ...) through imlui's text drawing. Thin
  strokes (under a cell) don't show: the renderer samples a shape at each cell's center. What wants lines asks for dots
  (`imlui.draw.dots`): a `DotGrid` over the cells of the draw list's clip rect takes them and writes them out as braille
  characters, text the renderer reads as any other (the charts' terminal look, a Canvas in cells:
  `ChartOptions::cells` and `Frame::characters()`). The cell fonts make the braille and block glyphs when first drawn,
  as any character.
- A fill covering a cell's center sets its background and erases its character; a translucent one (a scrim) blends
  over the background and the character's color.
- A [`split`](elements.md#menubar-menu-menuitem) submenu's row is one line like the others, a `│` before its arrow and
  the arrow where a plain submenu's row has it (` Recent   │ ▸ `). The three columns of the arrow and the rest of the row
  are highlighted on their own.
- A scrollbar is ImGui's, one column at the right edge of what scrolls. A Dialog's box keeps its four sides: content
  that scrolls has its scrollbar in the column inside the right border (`Skin::DialogActionsChrome::border`).
- A [text part](elements.md#rich-text)'s `background` (and inline `code`'s tint) is its characters' cells, no room
  around them: the quarter of the text size it has in a window is half a cell, which pushed the part and what follows
  it a cell on (`RichText::Options::characters`).

The tests are in `tests/terminal/`: the cells, the input and output, the skin, a small app (`imlui_terminal_demo`,
`imlui_both_demo`) with its UI tests, an app that asks for files (`imlui_picker_demo`, `picker/`) with the file picker's UI tests, a page of
the features' controls (`data/`), what `--watch` draws in cells, and an
app without a terminal:
`imlui_terminal_dump [--size 100x30] [--play "Tab*2 Space click:5,6 type:Ada"] [--run script.lua] [--html page.html] [folder]`
prints the settled frame of `folder`'s `main.lua` (the small app's without one) as text after the steps of `--play`
(`terminal::play()` lists them) and the Lua script of `--run`, and writes it in colors. Such a script can put the UI
tests' `--watch` overlay (`UiTestOverlay`) over the app, as `watch_test.cpp` does.
