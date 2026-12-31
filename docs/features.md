# Optional features

Some of imlui's larger parts are **features**: an app links one only when its build names it, so an app that doesn't
use a feature carries none of its code, its platform libraries or its Lua files. This page lists them, what each
gives, and what it adds to a program. Without a `FEATURES` line an app has the core alone, which is not an error:
everything not listed here (the layout, the controls, text, images, the Canvas, animations, storage, permissions,
the in-app `Dialog`s and menus) is always there.

## The features

| Feature | What you get | Adds | Platforms | Depends on |
|---|---|---|---|---|
| [`notifications`](#notifications) | `notify`, `cancelNotification`, `onNotification`: the system's notifications | 175 KB | Windows, Linux, Android | — |
| [`charts`](#charts) | The `Plot` element: line and bar charts with a hover readout | 60 KB | all | — |
| [`audio`](#audio) | `playSound` and the `AudioPlayer` element: WAV, Ogg, MP3 and FLAC, the output devices | 470 KB (all four formats) | all | — |
| [`filedialogs`](#filedialogs) | `pickFile`, `pickFiles`, `pickSaveFile`, `pickFolder` (the file dialogs), `readFile`, `writeFile` | 103 KB | Windows, macOS, Linux, Android, a browser (no save dialog) | — |
| [`markdown`](#markdown) | A `Text`'s `format = "markdown"`: bold, italic, code and links in a line of text | 13 KB | all | — |
| [`calendar`](#calendar) | The `Calendar`, `DatePicker` and `TimePicker` elements | 304 KB | all | — |
| [`colorpicker`](#colorpicker) | The `ColorPicker` element | 43 KB | all | — |
| [`table`](#table) | The `Table` and `TreeNode` elements: sortable tables of rows, and trees | 97 KB | all | — |
| [`docking`](#docking) | The `DockSpace` element: Windows docked into areas and tabs, saved layouts | 210 KB | all | — |
| [`keyhints`](#keyhints) | The `KeyHints` element: the keys that work now and what they do, from the `Shortcut`s | 88 KB | all | — |
| [`twemoji`](#twemoji) | Color emoji that look the same on every platform: the Twemoji font (CC BY 4.0, credit it) | 637 KB, almost all of it the font (a pak build: a 635 KB `.pak`) | all, in a window | — |
| [`textshaping`](#textshaping) | Arabic, Hebrew, Devanagari and other complex scripts drawn right, right-to-left lines, joined emoji as one glyph (HarfBuzz, SheenBidi) | 428 KB | all, in a window | — |
| [`video`](#video) | The `Video` element: files, resources and URLs, played by the system's decoders | 200 KB over `audio` | Windows, Linux with FFmpeg, Android, a browser | `audio` |
| [`camera`](#camera) | The `Camera` element, a camera's live picture, and the list of cameras | 212 KB over `video` | Windows, Linux, Android, a browser | `video` |
| [`microphone`](#microphone) | The `Microphone` element, a microphone that is on and how loud it is, and the list of microphones | 99 KB over `audio` | Windows, Linux, Android, a browser | `audio` |
| [`recording`](#recording) | `camera:record()`: a `Camera`'s picture, with a microphone's sound, to an MP4 file | 192 KB over `camera` | Windows, Linux with FFmpeg, Android, a browser | `camera` |
| [`gallery`](#gallery) | `saveToGallery`: a picture or a video put where the user's others are | 74 KB | Windows, Linux, Android, a browser (a download) | — |

*Adds*: what linking the feature adds to `imlui_smoke_host` built with `clang-ship` on Windows, with the Material and
Fluent skins (December 2026): each feature alone with the core, its looks for those skins included. Features
share some of the core's code, so several together add a little less than their sum: the eight other than `audio`
together add 971 KB. A program with the core alone and those skins was 7.35 MB; imlui's own logger in place of spdlog
has since taken about 230 KB off every program, with a feature or without (measured on the
[size probes](development.md#size-budget)).

**On each platform** the [size probes](development.md#size-budget) weigh the smallest app (Material and its icons)
with each feature alone, in a ship build of each, December 2026: what is shipped there (the executable, stripped on
Linux; the APK on Android; on the web the `.wasm` and `.js`, raw and as a browser downloads them, brotli). Code costs
less on the web than elsewhere (`wasm-opt`, and brotli on top); data costs the same everywhere: `twemoji` is a
compressed font, 634.5 KB of its 637 KB on Windows, and doesn't compress further. How the programs are made on each
platform and what is in them: [Binary size](architecture.md#binary-size). The core and `colorpicker`, and all of them
on Linux, Android and the web, are measured again with imlui's own text editor (its Lua API included) and color
picker; Windows' "all of them" is from before.

| Feature | Windows | Linux | Android (arm64-v8a APK) | Web (`.wasm` + `.js`) | Web, brotli |
|---|---|---|---|---|---|
| (the core) | 6.57 MB | 6.70 MB | 6.13 MB | 4.85 MB | 1.87 MB |
| `notifications` | 174 KB | 96 KB | 76 KB | 44 KB | 11 KB |
| `charts` | 58 KB | 56 KB | 48 KB | 39 KB | 8 KB |
| `audio` | 465 KB | 497 KB | 448 KB | 341 KB | 99 KB |
| `filedialogs` | 102 KB | 92 KB | 80 KB | 62 KB | 21 KB |
| `markdown` | 12 KB | 12 KB | 8 KB | 10 KB | 3 KB |
| `calendar` | 284 KB | 212 KB | 196 KB | 167 KB | 40 KB |
| `colorpicker` | 43 KB | 44 KB | 36 KB | 31 KB | 10 KB |
| `table` | 97 KB | 84 KB | 84 KB | 68 KB | 19 KB |
| `docking` | 203 KB | 164 KB | 148 KB | 133 KB | 30 KB |
| `keyhints` | 78 KB | 64 KB | 60 KB | 53 KB | 14 KB |
| `twemoji` | 638 KB | 640 KB | 636 KB | 638 KB | 630 KB |
| `textshaping` | 428 KB | 449 KB | 420 KB | 400 KB | 108 KB |
| all of them | +2.53 MB (+2.11 MB without `textshaping`) | +2.34 MB (+1.90 MB) | +2.17 MB (+1.76 MB) | +1.91 MB (+1.52 MB) | +0.96 MB (+0.85 MB) |

*Depends on*: the features a feature brings with it (its `DEPENDS`), linked without being named. `video` isn't in the table
above: on Windows it adds 200 KB to what `audio` does, on Android 180 KB (arm64), on the web 41 KB, where the
browser is the player; Linux' decoder is to come. Nor is `camera`: on Windows it adds 212 KB to what `video` does (the size probes), on
Android 192 KB, on the web 106 KB. Nor is `microphone`: on Windows it adds 99 KB to what `audio` does (12 KB of it for a recording's sound), on
Android 72 KB, on the web 46 KB. Nor is `recording`: on Windows it adds 192 KB to what `camera` does, on
Linux 180 KB, on Android 152 KB, on the web 68 KB. `gallery`, over the core: on Windows 74 KB, on Android 76 KB, on the web
43 KB.

*Platforms*: where it does its job. Everywhere else it is still linked and its functions still run: `notify` returns
`nil` where the platform has no notifications (macOS, iOS and a browser for now), so a script doesn't need a check per
platform.

## Using a feature

Name it in the app's `FEATURES` ([Getting started](getting-started.md#optional-features)):

```cmake
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material FEATURES charts calendar)
```

The configure says what the app links, and the first time what else there is:

```
-- imlui: my_app (gui) links the features: charts calendar. Also available (FEATURES <name>, docs/features.md):
  notifications  notify, onNotification: the system's notifications (Windows, Linux, Android)
  audio          playSound and the AudioPlayer element: WAV, Ogg, MP3 and FLAC, the output devices
  ...
```

A name that isn't a feature stops the configure with the list and the name it is likely a typo of:

```
CMake Error at ...:
  imlui_add_app(my_app): no feature 'chart'.  Did you mean 'charts'? The
  features this build has (docs/features.md):

    notifications  notify, onNotification: the system's notifications (Windows, Linux, Android)
    charts         the Plot element: line and bar charts with a hover readout
    ...
```

In the scripts, [`features()`](lua-api.md#optional-features) lists the ones the program links. A feature's names exist
in every program, so a script reads the same everywhere: where the feature isn't linked, calling one raises an error
that names the feature and the line to add:

```
main.lua:12: Plot: the charts feature isn't linked in this program: add it to the program's FEATURES
(imlui_add_app(<target> ... FEATURES charts))
```

The editor knows them too. The Lua definitions (`--lua-defs`, [Editor support](extending.md#editor-support-lua-definitions))
document a linked feature's names with the `FEATURES` line they need, and declare the names of every feature the
program doesn't link in `unlinked_features.lua`: they complete, struck through as deprecated, and their hover says which
feature to add. That file's first lines list those features with what each one gives.

### The build checks the scripts

So a missing `FEATURES` shows up when you build, not when the screen that uses it opens, the build reads the app's own
scripts (the Lua files of each manifest its program adds with `imlui_add_resources`) for the names of the features the
program doesn't link, and warns at each one's first use in a script, with its line, like a compiler warning:

```
src/resources/views/booking.lua:40: warning: DatePicker is the calendar feature's, which my_app doesn't link: add
calendar to its FEATURES (imlui_add_app(my_app ... FEATURES calendar)) (2 more uses in this file)
```

It runs once the program is linked, and again when a script or the program changes; it is quick (it reads tokens;
it doesn't run the scripts). It is careful not to warn wrongly, so it misses some uses rather than report one that
isn't:

- a name in a comment or a string isn't a use;
- a name the script makes its own isn't one anywhere in that script: a `local`, a parameter, a `for` variable,
  `name = ...`, `function name()`, a table's key (`{ audio = true }`);
- another table's field of the same name isn't one (`settings.audio`, `obj:notify()`); `ui.DatePicker` is;
- a name the app makes its own in C++ (a singleton, an element type: an `audio` object of its own) isn't one.
  The build asks the program: it runs it as the Lua definitions step does (`--lua-defs`, no window), and the program
  writes the features' names it registered itself (`own_names.txt`). Nothing to declare. A program that can't say (it
  fails, or takes more than a minute before `Engine::run()`) is reported once, and its scripts go unchecked.

To make a use an error that fails the build, set the option `IMLUI_FEATURES_STRICT=ON` (`-DIMLUI_FEATURES_STRICT=ON`;
CI, a ship build) or a program's property (`set_target_properties(my_app PROPERTIES IMLUI_FEATURES_STRICT ON)`, which
wins over the option either way). imlui's own build doesn't check its tests' scripts, which use every feature, and a
program's UI tests don't check the app's scripts again. A cross-compiling build (Android, the web) skips the check,
since the program can't run on the build machine: the desktop build of the same app checks the same scripts.

### An app's name and a feature's

`ui` is imlui's namespace and a feature's names are there while the program links it; a script's bare names look at
the app's own first ([Names](lua-api.md#names)). An app that registers a singleton under a feature's name
(`registerSingleton("audio", mixer)` in a program with `FEATURES audio`) gets the bare name, and the feature stays
`ui.audio`; a dev build says so once:

```
audio (the app's) hides imlui's audio (the audio feature): scripts reach imlui's as ui.audio
```

An element type can't share a linked feature's name: there is one type per name, so `registerType("Plot")` in a
program with `FEATURES charts` throws, naming the feature. A name of a feature the program doesn't link is the app's
to take, singleton or type: its scripts reach the app's, and `ui.<name>` the "isn't linked" error; the build's check
of the scripts learns those names from the program. Two features can't declare the same name (`NAMES`), so each name
belongs to one feature.

## Features and skins

A feature with elements a skin draws (`charts`, `calendar`, `colorpicker`, `table`, `docking`, `keyhints`) asks the skin for its
**look**: the skin's own, else its base skin's (`imlui_skin(<name> BASE material)`), else a neutral look the feature
ships, drawn with the skin's own controls, colors and corner radius, and a selection and a hover in the shared
`selectedFill`, `selectedContent`, `hoverFill` and `pressedFill` tokens (the scheme's colors unless the design sets them:
[Tokens](theming.md#tokens)). The neutral looks are meant to ship as they are, not as a stopgap: the calendar's days
and header are the skin's buttons (`Skin::buttonFace()`), the date and time fields are typed in with the skin's icons
when its pack has a calendar and a clock, the time list steps by 15 minutes (`minuteStep`), the color popup's hex
field shows the skin's error state; imlui's tests check them under a skin with no base (`plain`) with the skin test
kit, golden images and keyboard tests. Material and Fluent have their own looks for each,
so a skin of your own, with or without a base, needs no code for a feature to fit in; it can still restyle one by
deriving from a look ([Feature looks](extending.md#feature-looks)). A feature's look is linked only into a program that
has both the feature and the skin. `audio`'s `AudioPlayer { controls = true }` is drawn with the skin's own icon button
and slider, so it needs no look.

## notifications

The system's notifications: a title, a text, an id that replaces an earlier one, and a payload the app gets back when
the user taps it. On Android it needs the `notifications` permission (Android 13 and later ask the user).

```lua
local id = notify { title = "Export finished", text = "report.pdf is ready", payload = "open:report.pdf" }
onNotification(function(payload) if payload then open(payload:sub(6)) end end)
```

```cmake
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material FEATURES notifications PERMISSIONS notifications)
```

Reference: [Notifications](lua-api.md#notifications), [Permissions](lua-api.md#permissions).

## charts

`Plot`, a line or bar chart with a grid, a gradient area under the line and a hover readout. Its look's tokens
(`charts.lineWidth`, `charts.areaOpacity`, `charts.barRadius`) are set in a theme or a design
([A feature's tokens](theming.md#a-features-tokens)).

```lua
local s = state { temps = { 3, 5, 4, 8, 11, 9 } }
Plot { title = "Temperature", values = function() return s.temps end, height = 200 }
Plot { kind = "bars", values = { 12, 30, 18 }, min = 0 }
```

In a terminal a Plot is characters: the line in braille dots, bars in eighths of a cell, under any skin when the
program links the `terminal` skin (its chart look, `looks/terminal.cppm`, linked with both;
[Charts and canvas lines](terminal.md#charts-and-canvas-lines)). A terminal program without `charts` has none of it.

`FEATURES charts`. Reference: [Plot](elements.md#plot).

## audio

Sound files: `playSound` for effects and music played and forgotten, and the `AudioPlayer` element for one sound the
UI controls, with `playing` and `position` that a slider binds to, and a `playbackRate` that keeps the pitch. The output devices (`audio.outputs()`,
`audio.output`, `audio.volume`) and `onAudioDevicesChanged`. The files are the app's resources, or any by their full
path. Built on miniaudio, with its own mixer; in a browser,
sound waits for the user's first click.

```lua
playSound("sounds/click.wav")
local player = AudioPlayer { "music/theme.ogg", loop = true, controls = true }
Slider { value = bind(player, "position"), max = bind(player, "duration") }
```

`FEATURES audio`. Every format is linked unless the app names the ones it plays: `AUDIO_FORMATS wav ogg` (or
`imlui_set_audio_formats(<target> wav ogg)`, a shorthand for the feature option
`imlui_set_feature_option(<target> audio formats wav ogg)`). The decoders add FLAC 108 KB, Ogg Vorbis 59 KB, MP3 52 KB and WAV 39 KB;
playing a file whose format isn't linked is an error that names `AUDIO_FORMATS`. Reference: [Audio](lua-api.md#audio),
[AudioPlayer](elements.md#audioplayer).

## filedialogs

The dialogs to open and save files, each a [future](lua-api.md#async) of the user's choice, and `readFile` /
`writeFile` for the files they chose. In a window they are the system's, modal to it; in a browser, the page's file
picker and a download for a file written; in a terminal, a picker imlui draws itself. The scripts are the same. The
system's dialogs are linked only into a program with the `gui` backend, the picker only into one with `tui`.

```lua
local open = async(function()
    local path = await(pickFile { title = "Open a picture", filters = { { name = "Images", extensions = { "png", "jpg" } } } })
    if path then s.bytes = readFile(path) end
end)
```

`FEATURES filedialogs`. Reference: [File dialogs and the user's files](lua-api.md#file-dialogs-and-the-users-files).

## markdown

A `Text` with `format = "markdown"` reads its text as inline Markdown (bold, italic, code, links) and shows it as
spans. Without the feature such a text shows as typed, and the first one reports that the feature isn't linked.

```lua
Text { "**Saved.** See `~/notes.txt` or [undo](undo).", format = "markdown",
       onLinkClicked = function(self, link) if link == "undo" then undo() end end }
```

`FEATURES markdown`. Reference: [Markdown](elements.md#markdown).

## calendar

Picking dates and times: a `DatePicker` field with its calendar popup, a `Calendar` shown inline, and a `TimePicker`.
How dates are written (`dateLocale`) is the core's, so a program without the feature can still set it.

```lua
local trip = state { from = "2026-12-18", at = "09:30" }
DatePicker { label = "From", date = bind(trip, "from"), min = os.date("%Y-%m-%d") }
TimePicker { label = "Leaving at", time = bind(trip, "at"), minuteStep = 15 }
```

`FEATURES calendar`. Reference: [DatePicker](elements.md#datepicker), [Calendar](elements.md#calendar),
[TimePicker](elements.md#timepicker).

## colorpicker

A swatch with the hex value; clicking it opens a picker with a saturation/value square, a hue bar, a hex field and,
with `alpha = true`, an alpha bar. The picker is imlui's own: it no longer brings ImGui's color editor and text input
with it (43 KB on Windows, 96 KB before; Linux 44 KB, 100 before; an Android APK 36 KB, 84 before; the web 31 KB,
69 before).

```lua
local s = state { accent = "#006A6A" }
ColorPicker { label = "Accent", color = bind(s, "accent") }
```

`FEATURES colorpicker`. Reference: [ColorPicker](elements.md#colorpicker).

## table

`Table`: rows of columns, sortable and resizable, with one or several selected rows and cells of any element.
`TreeNode`: a node that opens to show its children.

```lua
Table { columns = { "Name", "Size" }, rows = function() return files end, currentRow = bind(s, "file"),
        sortable = true, onRowClicked = function(_, row) open(files[row]) end }
TreeNode { "src", TreeNode { "main.lua" } }
```

`FEATURES table`. Reference: [Table](elements.md#table), [TreeNode](elements.md#treenode).

## docking

`DockSpace`, an area that `Window`s dock into as tabs or beside each other, with movable splitters, a layout given in
Lua and the user's layout saved, in a window or [in a terminal](terminal.md#docking). Needs
`ApplicationWindow { docking = true }`. Dear ImGui's own docking code is always
linked; the feature is imlui's part.

```lua
return ApplicationWindow { docking = true, padding = 0,
    DockSpace { name = "editor" },
    Window { title = "Scene", dock = "editor" }, Window { title = "Console", dock = "editor" },
}
```

`FEATURES docking`. Reference: [DockSpace](elements.md#dockspace).

## keyhints

`KeyHints`, a line of the keys that work now and what they do, from the [`Shortcut`](elements.md#shortcut) elements'
`hint`s: higher `priority` first, neighbours with one text joined (`↑↓ move`), as many as fit, each key as the user
presses it where the app runs. It goes anywhere (a status line, a dialog's footer, a side panel with
`orientation = "vertical"`); a click on a hint does what its key does. A terminal shows keys in the accent color, Material
and Fluent as keycaps.

```lua
Shortcut { "Ctrl+Q", hint = "quit", priority = 10, onActivated = quit }
Shortcut { "Escape", hint = "close" } -- hint-only: clicking it presses Escape
KeyHints {}                           -- Ctrl+Q quit  Esc close
```

`FEATURES keyhints`. Reference: [KeyHints](elements.md#keyhints).

## twemoji

Twemoji, a color emoji font, bundled: every text face draws its emoji from it, before the system's emoji font, so an
app's emoji look the same on Windows, Android, Linux, macOS and the web (only Windows has an emoji font of its own).
Nothing to call: emoji in any text draw with it ([Fonts](theming.md#fonts)).

```cmake
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material FEATURES twemoji)
```

- **What it has:** the emoji of Unicode's Emoji 14 (2021), as Mozilla's COLR build of Twemoji 14
  (`Twemoji.Mozilla.ttf`, twemoji-colr 0.7.0, unmodified, at `imlui:/fonts/`). An emoji added later (🩷 U+1FA77 and
  the rest of Emoji 15 on) comes from the system's emoji font where there is one (Segoe UI Emoji on Windows), and
  shows as a missing character elsewhere. The theme's fonts and `fallback` come before both.
- **When it is read:** the first time a text needs an emoji, not at startup; the system's font only for an emoji
  Twemoji lacks. The first emoji takes 3 to 5 ms in a Release build.
- **In UI tests:** system fonts are off there, so the emoji come from Twemoji alone and draw the same on every machine.
- **Size:** 637 KB on every platform, almost all of it the font (634.5 KB: the 1.4 MB file compressed, as every
  embedded file is); the code is 2.5 KB. It doesn't compress further for a web download.
- **In a terminal:** the terminal draws emoji with its own font. A program shown only in one (`BACKENDS tui`) that
  names `twemoji` is a configure error, as it would carry the font for nothing; with `BACKENDS gui tui` the font
  draws in the window.
- **Credit:** the artwork is licensed CC BY 4.0, which asks you to credit it where your app's users can see it: in a
  README, an About screen or the store page. A line to copy:

  ```text
  Emoji artwork: Twemoji (https://github.com/twitter/twemoji) via Mozilla's twemoji-colr (https://github.com/mozilla/twemoji-colr), © Twitter, Inc and other contributors, CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/)
  ```

  The license text ships with the font (`imlui:/fonts/LICENSE-Twemoji.txt`, and `share/imlui/licenses/` of an
  install). Neither Twitter nor Mozilla endorses imlui or your app; don't word the credit as if they did.

`FEATURES twemoji`.

## textshaping

Text in the scripts ImGui's one glyph per character can't draw is shaped and reordered: Arabic letters join, Hebrew
and Arabic read right to left (inside an English line too, and English inside them), Devanagari's vowel signs move
before their consonant and its conjuncts stack, combining marks sit on their letter, and joined emoji are one glyph: a
family made with zero width joiners, a flag, a skin tone, a keycap. A variation selector picks a character's look:
`©\u{FE0F}` the emoji, `©\u{FE0E}` the text. Nothing to call: a `Text`, a label, a button, a tooltip, a Canvas's
`p:text`, the snackbar and rich text (a `Text`'s `spans` or `format = "markdown"`, selectable text, a `ListItem`'s
spans) draw such text shaped, and measure, wrap and cut it with an ellipsis the way it is drawn (never inside a letter
and its marks or an emoji); selecting text takes an emoji whole.

```cmake
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material FEATURES textshaping twemoji)
```

```lua
ui.theme { fonts = { fallback = { "system:/fonts/segoeui.ttf", "system:/fonts/Nirmala.ttc" } } }
Text { "مرحبا بالعالم · שלום · नमस्ते · 👨‍👩‍👧 🇺🇦" }
```

- **Fonts:** the shaping needs a font that has the script, and none of the bundled faces has Arabic, Hebrew or
  Devanagari: name one in the theme's [`fallback`](theming.md#fonts), a system font (on Windows Segoe UI for Arabic
  and Hebrew, Nirmala UI for Devanagari and the other Indic scripts) or one the app ships. Joined emoji need an emoji
  font that has them: Segoe UI Emoji on Windows (it has no flags: Windows shows their letters), or `twemoji`.
- **What is plain text stays ImGui's:** a string goes to the shaper only when it has a character that needs it; ASCII
  and the scripts ImGui draws right (Latin, Greek, Cyrillic, Chinese) cost what they did. A shaped text is shaped once
  and kept (2048 texts at most), whatever its size.
- **Editing:** a `TextField` and a `TextArea` draw, measure and hit their lines as the shaper does: the caret moves
  by clusters (a joined emoji is one), Backspace and Delete erase one, and a selection across a change of direction is
  two rectangles.
- **Rich text is shaped part by part:** the parts of a line go left to right in their order, so a right-to-left
  sentence split over several parts has them in the wrong order, and a joined emoji split between two parts is drawn
  as its pieces.
- **Not yet:** the layout mirrored for a right-to-left language (a Hebrew line is drawn from the left edge, in a field
  too), a wrapped right-to-left paragraph's direction (each line finds its own), a `Link`, and a terminal. See the
  [roadmap](roadmap.md#text-shaping).
- **Size:** 428 KB on Windows, 449 KB on Linux, 420 KB in an Android APK (arm64-v8a), 400 KB on the web (108 KB
  brotli): on Windows HarfBuzz about 350 KB (its smallest build, `HB_TINY`: the OpenType shaper and its own
  Unicode data), SheenBidi about 53 KB, imlui's part about 40 KB.
- **Licenses:** HarfBuzz "Old MIT" (with MIT tables), SheenBidi Apache 2.0 with a NOTICE; both ship in
  `share/imlui/licenses/` of an install (`harfbuzz.txt`, `harfbuzz-ms-use.txt`, `sheenbidi.txt`,
  `sheenbidi-NOTICE.txt`). Apache 2.0 asks that an app that ships SheenBidi passes its NOTICE on, with the licenses it
  shows.

`FEATURES textshaping`.

## video

The [`Video`](elements.md#video) element: a file, one of the app's resources or a URL, with play and pause, seeking,
volume, playback rate (the pitch kept), loop, the choice of a sound track, how much of a URL has loaded, a poster image,
subtitles, full screen, and controls made of the skin's own. The picture on screen can be taken, for an `Image` or a
file. The screen stays on while one plays.

```lua
Video { "intro.mp4", width = "fill", controls = true }
```

**It plays on Windows, on Linux, on Android and in a browser.** Elsewhere (macOS) it links and its element says, as an
error, that video isn't supported there yet (sound alone, below, plays).

- **The system's decoders, none bundled:** on Windows Media Foundation, loaded when the first video opens, on Android
  the NDK's media library, on Linux the installed FFmpeg, on the web the browser itself. **H.264 with AAC in an MP4** is
  the one combination to count on.
  Windows has more (MOV, WMV, and HEVC, VP9 or AV1 where their Store extension is installed), Android too (WebM with VP9
  and Opus, HEVC, what else the device has), FFmpeg nearly everything, and browsers WebM; a file it has no decoder for is an `onError`.
- **On Windows the GPU decodes** what it has a decoder for (H.264 on nearly every PC; HEVC, VP9 and AV1 where Windows and
  the GPU both do), and software the rest, by itself, also when the GPU is lost while a video plays. The log
  says which it is and why. The first video takes a little longer to open, for the GPU's device (0.1 to 0.2 s
  on a fast PC). The pictures still go through memory; their colors are converted on the GPU as well, by a shader, HDR's
  too, or by the processor where the renderer can't.
- **On Linux the GPU decodes the pictures**, through FFmpeg: VA-API (the driver of an Intel or AMD GPU, for some
  distributions a package of its own), or NVIDIA's own decoder. Whatever is missing or fails, software takes over by
  itself, in the middle of a video too, without an `onError`. The log says which it is and why
  ([how](architecture.md#video-feature-srcimluifeaturesvideo-target-imluifeature_video)). The pictures
  are still copied back to memory to be drawn; their colors are converted by a shader, or by the processor where the
  renderer can't, as on Windows.
- **On Android** the device's decoder is asked first, Android's own in software is the backup. The colors are converted on
  the GPU by a shader, HDR's too, on Vulkan as on OpenGL ES, or by the processor where the renderer can't.
- **Software alone, where a user wants it**: [`decoder = "software"`](elements.md#video) keeps the GPU out on Windows,
  Linux and Android, for a driver that shows wrong pictures. On Android the device's decoder still plays what Android's
  own can't, and where software is too slow for a video, pictures are left out and the sound plays on. A browser chooses by itself. To tell whether a problem is the GPU's in any app, start it with the
  environment variable `IMLUI_VIDEO_DECODING=software`: every video as if its `decoder` said so.
- **Which it is, a script reads too**: [`decoding`](elements.md#video), `"gpu"`, `"software"` or `"unknown"`, on
  Windows, Linux and Android. A browser doesn't tell.
- **HDR and 10 bits a color** (what many phones record) are shown on Windows, Android and Linux as on a screen without
  HDR: HDR10 and HLG are brought into its brightness, BT.2020's colors into its own ([how](architecture.md#video-feature-srcimluifeaturesvideo-target-imluifeature_video)).
  Paper white comes out a little darker than the brightest there is, so highlights still show. A screen's own HDR isn't
  used. The decoder must take them: Windows has none for H.264 with 10 bits or 4:2:2, and HEVC needs its extension; an
  Android device has what its maker put in, Android's own HEVC decoder has 8 bits only and none takes H.264 with 4:2:2
  or 4:4:4; up to Android 12 a codec makes 8 bits of 10, or refuses. FFmpeg gives everything, 4:2:2 and 4:4:4 too. Dolby
  Vision plays by the HDR10 or HLG picture most of it has; one without is an `onError` on Linux and on an Android device
  without a decoder of its own. HLG or HDR10 in VP9 is told from other video on Windows in a WebM, not in an MP4. In a
  browser all this is the browser's.
- **Pixels that aren't square** (a DVD's, 1440 x 1080 of HDV) are drawn as wide as they should be, and `videoWidth` and
  `videoHeight` are the size to show, as in a browser.
- **Sound alone** (a file without pictures) plays as a video does, what the system can open: on Windows MP3, WAV, FLAC,
  M4A and WMA. Behind the system stand [`audio`](#audio)'s own decoders, for a file or a resource it refuses, not a URL:
  WAV, Ogg Vorbis, MP3 and FLAC play everywhere, an Ogg on Windows too, and on a Linux without FFmpeg or a Windows N.
  Such a file is in memory while it plays. In a browser there is only the browser's. Ogg Opus has no decoder of
  imlui's: it plays where the system has one (Android, FFmpeg, most browsers), and elsewhere the `onError` says so.
- **Several sounds in a file** (languages, a commentary) are listed with what the file says of them, and another one is
  taken while the video plays ([`audioTracks`, `audioTrack`](elements.md#video)). In Chrome and Firefox only where a flag
  turns that on.
- **How much of a URL has loaded** (`bufferedPosition`) is exact in a browser, an estimate on Windows and Android, and on
  Linux no more than the moment FFmpeg reads ahead.
- **Linux needs FFmpeg's libraries** (`libavformat`, `libavcodec` and `libavutil`; any of FFmpeg 4 to 9, 64-bit), which
  not every desktop has: the package `ffmpeg` brings them. They are loaded when a video opens, so nothing is needed to
  build an app and it starts without them; a video is then an `onError` that says to install ffmpeg, and plays once it is
  there, without a restart. An FFmpeg newer than imlui knows is refused, and the `onError` names both versions.
  Fedora's own `ffmpeg-free` is built without H.264's decoder: "has no decoder for it (h264)" means that.
  Seeking a video on a server needs one that answers in ranges, as web servers do; from another it plays on where it
  is, and a `loop` loads it again each time ([a source that can't seek](elements.md#video)).
- **In a browser** a page may not start a video with sound before its user's first click or key: `playing` then turns
  `false` again (a warning in the console, no `onError`). Start it from a button, or `muted`, which browsers
  allow; one made loud later without a click is paused the same way. A video on another site needs that site's leave
  (the header `Access-Control-Allow-Origin`), and seeking a server that answers in ranges, as web servers do.
  [What else differs](getting-started.md#web-experimental).
- **On Android a URL needs the app's [`PERMISSIONS internet`](getting-started.md#permissions)**, and an `http://` one
  also a manifest of the app's own (`MANIFEST`) with `android:usesCleartextTraffic="true"` on its `<application>`:
  Android allows only `https://` otherwise. The `onError` says which is missing ("Operation not permitted", "Cleartext
  HTTP traffic ... not permitted"). Seeking there needs a server that answers in ranges, as on Linux.
- **A cut's start** is where its edit list says, between two key frames too, and the picture starts with the sound; on
  Windows not for a URL whose index is behind its pictures, and on Android 10 only roughly.
- **On Android a `content://` address is a source**, the path [`pickFile`](lua-api.md#file-dialogs-and-the-users-files) gives there: read through the
  app's `ContentResolver`, as it plays. The app must be allowed to read it, which a file it was given by the picker is
  for this run; else, and when the file is gone, the `onError` has Android's words. A provider that gives a stream
  instead of a file (some cloud ones) isn't playable.
- **An Android app in the background** holds its videos where they are, sound included, and goes on with them when it
  is back, as it does with all its sound, on the output the phone has then.
- **Windows N** has no Media Foundation until its user installs the Media Feature Pack: the app starts, and a video
  is an `onError` that names the pack.
- **Where a video comes from:** a file is read as it plays, a URL as it arrives, a resource that is embedded or in a
  `.pak` from memory (in a browser every resource is). So a long video belongs in a file next to the app or on a server,
  not in its resources.
- **It needs [`audio`](#audio)**, whose mixer its sound goes through: the app's volume, mute and output apply (a browser
  plays the sound itself, at the app's volume). Trimming audio's own formats (`AUDIO_FORMATS wav`) doesn't affect a
  video's sound, only what plays of sound alone where the system can't.
- **Subtitles** are read from `.srt` and `.vtt` files by imlui itself, so they are the same everywhere: a resource or a
  file, not a URL. The controls have a button that hides them and brings them back. Those inside a video file (an
  MKV's, an MP4's) aren't shown, nor are WebVTT's places and styles.
- **A picture taken** (`capture()`) is a `Picture`, to save as PNG or JPEG or to show in an `Image`; [`release()`](elements.md#a-picture-taken) frees its memory. In a browser one of
  another site's videos can be taken too, as a video only plays there with that site's leave.
- **Streaming** (HLS, DASH) isn't a part of it: some of it plays on Linux and in Chrome, none on Windows, on Android and
  in Firefox ([where HLS plays](elements.md#video)).
- **Not there:** a choice among several pictures (angles), copy-protected videos.
- **The output's delay isn't known**, so over Bluetooth the sound is likely 100 to 200 ms behind the picture.

An app's C++ with frames of its own (a camera's, a decoder's, a stream's) can use what is under the element:

- a [`Frame`](architecture.md#video-feature-srcimluifeaturesvideo-target-imluifeature_video) in the producer's memory:
  NV12, I420, 4:2:2, 4:4:4, YUY2, BGRA or RGBA, the planar ones also with 10 or 12 bits (P010), BT.601, BT.709 or
  BT.2020, limited or full range, PQ or HLG, with its time and rotation;
- its conversion to RGBA;
- a bounded queue between the producer's thread and the main one, which a seek empties;
- a presenter that shows each frame at its time in a texture and has the app render at the video's rate, not faster,
  and not at all while no frame waits;
- a `Picture` made of what is shown, saved as PNG or JPEG, or held for an `Image` and handed to Lua.

`FEATURES video`.

## camera

The [`Camera`](elements.md#camera) element, a camera's live picture, and [`cameras()`](lua-api.md#cameras), the cameras
there are. It brings `video`, whose way of a picture to the screen it uses, and so `audio`.

```cmake
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material FEATURES camera PERMISSIONS camera)
```

- **Windows and Linux.** On Windows the cameras of Media Foundation (loaded when the app first asks for a camera; Windows
  N has none until its user installs the Media Feature Pack), on Linux those of V4L2 (`/dev/video*`, which the user must
  be allowed to open, as a desktop session is). Both through SDL's camera drivers, compiled into this feature alone.
- **In a browser** its own (`getUserMedia`), on a page from `https` or `localhost`: on any other a `Camera` is an
  `onError` that says so. The browser asks its user, whatever `permission("camera")` says there, and tells nothing of the
  cameras before ([more](elements.md#camera)). A page in another's `<iframe>` needs that one's `allow="camera"`.
- **Android**: the phone's cameras through the NDK, in imlui's own code. The picture is upright however the phone is
  held, also when it is turned while the camera is on. `PERMISSIONS camera` also says in the manifest that the app runs on
  devices without a camera. Android has no names for cameras: they are "Back camera", "Front camera" and "Camera", in
  English, from the second of a kind on with a number; an app in other languages goes by `facing`. When the user has
  switched the camera off for all apps (Android 12 and later, a tile of the quick settings), Android gives black pictures
  and doesn't tell the app: `status` stays `"running"`.
- **Off unless seen**: [when](elements.md#camera) the camera is on. The app's end turns it off too.
- **Colors** on Windows and Linux are the camera's own (NV12, I420, YUY2 or Motion JPEG), converted by the video feature, on the GPU
  where the renderer can. Uncompressed pictures are preferred to JPEGs of the same size and rate. A camera that gives
  neither of these isn't listed, and the log says so.
- **In a test there is no camera**: UI tests, headless ones and in `--watch`, see none
  but the [made-up ones](ui-tests.md#made-up-cameras-and-microphones) you give them. `IMLUI_CAMERA=none` in the environment does the same for an app, for a run that mustn't
  turn one on.
- **An app with its own SDL** ([one it added before imlui](getting-started.md)) gets no cameras: the drivers are compiled
  from imlui's copy of SDL, so a `Camera` there is the `onError` too.
- **Photos** (`capture()`) are the preview's picture at the stream's size, at once, as a [`Picture`](elements.md#a-picture-taken) to
  save as PNG or JPEG, in a browser as a download. A larger one takes a larger `resolution`, for the preview too. On Android
  `photoResolution = "full"`, what a camera app wants, has the camera take [its own](elements.md#photos-in-the-cameras-own-size), up to 25 megapixels, with its
  flash; it costs memory (48 MB for 12 megapixels until it is [released](elements.md#a-picture-taken), twice that while it is made), about half a second or more, and a second output of the camera from the start.
- **What a photo's file says about itself** (EXIF; `save`, `encode` and [`saveToGallery`](#gallery) alike): when it was
  taken, as the device's local date and time with milliseconds and the offset from UTC (`DateTimeOriginal` and `DateTime`, with their
  `SubSecTime` and `OffsetTime`), and that it is upright (`Orientation` 1). **Nothing else**: not the place, not the camera, the device,
  the app or the user. The offset does tell the time zone, so an app that sends photos to others may
  want to say so. It is in a JPEG and in a PNG; Windows and Android 10 read it in a JPEG only.
- **Recordings** are a feature of their own, [`recording`](#recording).
- **Zoom, light, focus and brightness** ([how](elements.md#camera)): `zoom` works everywhere, in photos and recordings as in the preview. By
  the camera itself on Android and in a browser that lets a page do it, elsewhere as the middle of the picture, up to 4 times. The light
  (`torch`, and `flash` for a photo), `focusAt()` and `exposure` are Android's, and a phone's browser's where it gives them; on Windows and
  Linux SDL's drivers offer none of them.
- **The pictures in an app's own C++**, for a QR decoder it brings and the like: a
  [`FrameListener`](extending.md#reading-a-cameras-pictures-in-your-own-c), on every platform, a browser too.
- **Not there yet:** photos larger than the stream anywhere but on Android ([roadmap](roadmap.md#video-and-camera)).

## microphone

The [`Microphone`](elements.md#microphone) element, which has a microphone on and says how loud it is, and
[`microphones()`](lua-api.md#microphones), the microphones there are. It brings `audio`. A feature of its own, so an app
that only plays sound, or shows a camera, carries none of it.

```cmake
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material FEATURES microphone PERMISSIONS microphone)
```

- **Through miniaudio**, as what `audio` plays: WASAPI on Windows, PulseAudio (PipeWire's too) or ALSA on Linux, AAudio
  or OpenSL ES on Android; in a browser its own (`getUserMedia`), on a page from `https` or `localhost`. A page in another's `<iframe>`
  needs that one's `allow="microphone"`.
- **The permission**: the app names it in its `PERMISSIONS microphone`; the element asks the user.
- **It is on only while the element renders**, never in the background; the app's end turns it off too. Nothing of it
  is ever played.
- **The sound as it is**: a browser's echo canceller, noise filter and automatic gain are off, and on Android it is the
  source meant for videos. For a recording, not for a call.
- **Another app that uses the microphone** doesn't matter on most systems. From Android 10 on only one of two gets the
  sound and the other silence, without being told; so it is too when the user has switched the microphone off for all
  apps (Android 12 and later).
- **In a test there is no microphone**: UI tests see none, headless and in `--watch`, nor does a run that takes a
  screenshot (`--screenshot`), but the [made-up ones](ui-tests.md#made-up-cameras-and-microphones) you give them. `IMLUI_MICROPHONE=none` in the environment
  does the same for an app. A terminal has none either.
- **In C++** an app can have the samples themselves, each block with its time
  ([how](architecture.md#microphone-feature-srcimluifeaturesmicrophone-target-imluifeature_microphone)): 48 kHz, mono or stereo, floats or 16 bits.
- **For a recording's sound** name [`recording`](#recording) too.

## recording

[`camera:record(path, options?)`](elements.md#camera), `camera:stopRecording()`, `camera.recording` and
`camera.recordedTime`: a [`Camera`](elements.md#camera)'s picture, and with it a microphone's sound, to an MP4 file. It
brings `camera`. A feature of its own, so an app that shows a camera or takes photos carries none of it.

```cmake
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material FEATURES recording microphone
              PERMISSIONS camera microphone)
```

- **Sound needs the [`microphone`](#microphone) feature too**, which this one doesn't bring: an app that records pictures
  alone names `recording` and `PERMISSIONS camera`. There `record(path, { microphone = "default" })` fails and says what
  to add.
- **Without it** `camera:record()` and `camera:stopRecording()` raise "the recording feature isn't linked", with what to
  add, and `camera.recording` and `camera.recordedTime` aren't there: they read as `nil`. The editor knows the four only
  in a program that has the feature.
- **On Windows** Media Foundation writes H.264 and AAC with the system's own encoders, on the GPU where one does it (the log
  says which it is). Windows N has none until its user installs the Media Feature Pack.
- **On Linux the system's FFmpeg writes it** (4 to 9, 64-bit), loaded when the first recording starts, as
  [`video`](#video) loads it to play. It needs an H.264 encoder there: the GPU's (`h264_vaapi`, or `h264_nvenc` with
  NVIDIA's driver), which is tried first, else `libx264` or `libopenh264` in software. The `ffmpeg` of Debian, Ubuntu,
  Arch and Alpine has `libx264`. Fedora's `ffmpeg-free` and openSUSE's `ffmpeg` don't: they have `libopenh264`, for which
  the user installs OpenH264 itself, and Fedora's the GPU's too. Without FFmpeg or an encoder `record()` fails and says
  what to install; the log says what encodes, and why not the GPU. The VA-API device must be one the user may open
  (`/dev/dri/renderD*`, as in a desktop session).
- **On Android** the device's own H.264 encoder writes it, Android's in software where that one refuses the size (the log
  says which). Nothing is to be declared but the permissions. A file ends at 4 GB, more than two hours at
  1280 x 720 and medium quality: the recording ends with it whole (`ended` is `"failed"`, and `message` says why). Tried on
  emulators only, whose encoders are in software.
- **In a browser** its `MediaRecorder` writes the file, which is [a download](elements.md#recording-in-a-browser): an MP4 in Chrome,
  a WebM in a browser that writes no H.264. It is kept in memory until it ends. Tried in Chrome with its made-up camera and microphone; Firefox
  isn't tried, nor a phone's browser.
- **What was recorded isn't lost with the encoder**: where it fails on the way (a GPU's driver) or the disk gets full, the recording ends
  with a file of what came before, and [`ended`](elements.md#camera) is `"failed"`. A GPU's encoder that fails in the first second makes way for the one in
  software. Tried with encoders that the tests break, not with a driver that crashed. An app's UI tests
  [have a recording fail](ui-tests.md#recordings-that-fail) to see what it does then.
- **A file is whole or not there**: it has another name until it is finished. When the app goes to the background, or ends,
  it waits a moment for that (2 and 5 seconds at most).

## gallery

[`saveToGallery(source, options?)`](lua-api.md#saving-to-the-gallery) puts a photo, a recording or any finished picture or video
file where the user's others are: the phone's gallery on Android, the user's Pictures and Videos folders on Windows
and Linux; a browser has none and downloads it.

```cmake
imlui_add_app(my_app main.cpp BACKENDS gui SKINS material FEATURES camera gallery PERMISSIONS camera)
```

- **It brings nothing and nothing brings it**: a drawing app saves its pictures with `FEATURES gallery` alone, and an app
  that only shows a camera, or records to its own folder, carries none of it.
- **No permission** on any platform: from Android 10 on, the oldest imlui runs on, an app may add to the shared pictures
  and videos. It can't see or change the others there, and this feature doesn't look at them.
- **A test saves to a temporary folder** of its own ([UI tests](ui-tests.md#how-it-runs)). `IMLUI_GALLERY_DIR=<folder>` in the
  environment has Windows and Linux use that folder's `Pictures` and `Videos` instead of the user's.
- **Not there:** the photos the user has (to pick one: [`filedialogs`](#filedialogs)), deleting, sharing.

## Backends

What an app is shown in, its **backend**, is said in `imlui_add_app`'s `BACKENDS`. It is required, like `SKINS`: the line
says what kind of app it is.

| `BACKENDS` | The program |
|---|---|
| `gui` | The app in an OS window, drawn by the GPU: SDL and the [renderers](architecture.md#renderers). |
| `tui` | The app in the terminal it was started in, drawn in characters. No SDL and no GPU code in the program. |
| `gui tui` | Both. It starts in the first one named; `--backend tui` on the command line, the environment's `IMLUI_BACKEND` or `EngineConfig::backend` picks the other. |

```cmake
imlui_add_app(my_tool main.cpp BACKENDS tui SKINS terminal)
imlui_add_app(my_app main.cpp BACKENDS gui tui SKINS material terminal FEATURES charts)
```

A target made with `add_executable` has `gui`; `imlui_set_backends(my_tool tui)` gives it others.

On Windows an app for `gui` alone opens no console window, in a build to ship (`IMLUI_DEV_PATHS=OFF`). A dev build
keeps its console, as the log shows there. On Android, iOS and the web, `tui` next to `gui` is left out, so one
line builds everywhere.

`tui` is for Windows, Linux and macOS, and wants its own skin, `terminal` (the configure warns when `SKINS` lacks
it): [In a terminal](terminal.md) says how such an app is made, what it looks like and what doesn't show. One feature brings SDL by itself, whatever the backend:
`audio`. `filedialogs` brings it only with `gui`, for the system's dialogs.

A backend isn't in `features()`, as it adds no Lua names. How one is made: [Architecture: Backends](architecture.md#backends).

## Your own features

An app (or a library for apps) declares a feature the same way imlui does, with its own `DESCRIPTION`, and it shows in
the configure's list and the editor like these: [Adding a feature](extending.md#adding-a-feature).

## What becomes a feature

A part of imlui moves out of the core into a feature when either of these holds:

- **It adds about 50 KB or more** to a program that uses it (measured as in [Binary size](architecture.md#binary-size):
  the feature alone on top of the core-only program).
- **It brings something a program would rather not carry unasked:** a platform library, a runtime permission, an
  Android Java part, or a third-party library.

It also needs a clear edge: it is something an app offers to its users (elements or Lua functions a script calls), and
the core can work without it (at most behind a small hook, like docking's `imlui.ui.window_docking`). Tools for the
app's developer stay in the core, whatever their size: they are on in every dev build so that any app gets them
(the memory overlay).

So `imlui.diag` is not a feature. The memory overlay and its leak warnings (`memory_overlay`, `memory_watch`) are
about 25 KB of `imlui_smoke_host` (`clang-ship`: the overlay 14 KB, the warnings 12 KB; the ImGui calls they make are
the core's anyway). They are a tool for the app's developer, with no element and no Lua name, on in every dev build so
that any app is a leak detector while it is developed, and in a release build with `IMLUI_MEMORY_OVERLAY=1`
([Memory stats, the overlay and leak warnings](development.md#memory-stats-the-overlay-and-leak-warnings)); behind
`FEATURES` they would be off unless each app asked for them. The rest of `imlui.diag` (`memory_stats`,
`cache_registry`, 33 KB) is the core's: the caches register with it, and the lifecycle's trim and Lua's
`memoryStats()` read it. If the 25 KB ever matter, the cut is a ship build without the overlay
(`IMLUI_DEV_PATHS=OFF`), at the cost of `IMLUI_MEMORY_OVERLAY=1` there.

[Color emoji](theming.md#fonts) are in the core too, though they add 50.5 KB, just over the line: they are part of
showing text right, with no element and no Lua name of their own, and an app that forgot to name them would show
missing characters.

By this rule `markdown` (13 KB, no library) would stay in the core today. It is a feature because it moved before the
rule was written, and it stays one: moving it back would break apps that name it.
