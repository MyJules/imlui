# Elements

The reference for every built-in element: props with their defaults, signals with their arguments, two-way
props, positional strings and non-visual elements. The Lua side (`state`, `bind`, components, dynamic children,
timers, snackbar) is in the [Lua API](lua-api.md).

Every built-in element is a typed C++ class (`imlui::Element`) registered under its Lua name and aliases, the same
way your own elements are written: see [Registering C++ types](extending.md) (where the built-ins live:
[Module map](architecture.md#module-map)). [`ui.types()`](lua-api.md#types----name--) lists every registered type name,
built-in and your own.

- [Reading this page](#reading-this-page)
- [Common props](#common-props): `id`, `keepUiState`, `visible`, `enabled`, `tooltip`, `tooltipAppearance`, `contextMenu`, `opacity`, `offsetX`/`offsetY`, `scale`, `transition`, sizes, `menu`, stacking
- [Values that come back from C++](#values-that-come-back-from-c)
- [Positional strings](#positional-strings)
- [Choosing by value](#choosing-by-value): the `options` and `value` of `ComboBox`, `SegmentedButton`, `RadioGroup`
- [Windows and overlays](#windows-and-overlays): [ApplicationWindow](#applicationwindow), [Window](#window),
  [DockSpace](#dockspace), [Dialog](#dialog), [BottomSheet](#bottomsheet), [Snackbar](#snackbar), [ImGuiDemo](#imguidemo)
- [Layout](#layout): [Column](#column), [Row](#row), [Box](#box), [Grid](#grid), [ScrollView](#scrollview),
  [ListView](#listview), [Card](#card), [TabBar / Tab](#tabbar--tab), [Section](#section),
  [TreeNode](#treenode)
- [Inline containers](#inline-containers): Repeater, If, Loader, Responsive
- [App bars, navigation and menus](#app-bars-navigation-and-menus): [TopAppBar](#topappbar),
  [NavigationItem](#navigationitem), [NavigationBar](#navigationbar), [NavigationRail](#navigationrail),
  [NavigationSuite](#navigationsuite), [ModalNavigationDrawer](#modalnavigationdrawer), [MenuBar, Menu, MenuItem](#menubar-menu-menuitem),
  [KeyHints](#keyhints)
- [Text and decoration](#text-and-decoration): [Text](#text), [Icon](#icon), [Image](#image),
  [Link](#link), [Divider](#divider), [Spacer](#spacer),
  [Rectangle](#rectangle)
- [Buttons and selection controls](#buttons-and-selection-controls): [Button](#button),
  [IconButton](#iconbutton), [Checkbox](#checkbox), [Switch](#switch), [RadioButton](#radiobutton),
  [RadioGroup](#radiogroup), [Chip](#chip), [SegmentedButton](#segmentedbutton), [ListItem](#listitem)
- [Value inputs](#value-inputs): [Slider](#slider), [SpinBox](#spinbox), [TextField / TextArea](#textfield--textarea),
  [ComboBox](#combobox), [ColorPicker](#colorpicker), [DatePicker](#datepicker), [Calendar](#calendar),
  [TimePicker](#timepicker)
- [Progress, data and drawing](#progress-data-and-drawing): [ProgressBar](#progressbar),
  [CircularProgress](#circularprogress), [BusyIndicator](#busyindicator), [Plot](#plot), [Table](#table),
  [Canvas](#canvas)
- [Media](#media): [AudioPlayer](#audioplayer) · [Video](#video) · [Camera](#camera) · [Microphone](#microphone)
- [Non-visual](#non-visual): [Timer](#timer), [Shortcut](#shortcut)
- [At a glance](#at-a-glance): two-way props, signals, non-visual elements
- [Custom elements](#custom-elements)

## Reading this page

Each element has a short description, a props table, then **Signals** and **Two-way** lines.

| Column | Meaning |
|---|---|
| Prop | The key in the element table. |
| Type | `string`, `number`, `integer`, `bool`, `color` (a [color spec](theming.md#color-specs)), `icon` (an [icon name](theming.md#icons)), `style` (a [text style](theming.md#typography)), `list`, `element` (another element as the value), or `size` (see [sizes](#sizes)). |
| Default | The value used when the prop is unset or is `nil`. `—` means unset: the element picks (it's described in Notes). |
| Notes | What it does. **two-way** marks a prop the element writes back. |

- Sizes and positions are in **dp**.
- Any prop can be a plain value, a binding function or a `bind(...)`
  ([property values](lua-api.md#property-values)). A binding that returns `nil` resets the prop to its default.
- Props marked *raw* aren't C++ properties: the element reads them straight from its table while rendering
  (sizes, element-valued props, a few presence checks). They take the same three forms, except `menu` and `contextMenu` (the
  `Menu` itself, never a binding) and `RadioButton`'s and `MenuItem`'s `group` (read once, on the Lua side). The editor's
  [Lua definitions](extending.md#editor-support-lua-definitions) know them too.
- Signal handlers get `self` first: `onCheckedChanged = function(self, checked) ... end`. A handler runs after the prop
  it reports on has been written back.
- Indices (`currentIndex`, `currentRow`, ...) are 1-based.
- **A choice is made by value.** `ComboBox`, `SegmentedButton` and `RadioGroup` take `options` and a two-way `value`
  that is one option's value, not its position ([choosing by value](#choosing-by-value)).
- **Words have one name each.** `title` heads a container of content (a `Window`, `Dialog`, `Tab`, `Section`, `Menu`,
  `TopAppBar`, a `Plot`, a `Table`'s column). `text` is an item's own words (a `Button`'s, `Checkbox`'s, `ListItem`'s,
  `MenuItem`'s, `TreeNode`'s, what a `Text` shows, what is typed in a `TextField`). `label` names an input field
  (`TextField`, `ComboBox`, `SpinBox`, `DatePicker`, `TimePicker`, `ColorPicker`). `icon` is the glyph that goes with
  the words, before the text, or above it where the design stacks them (a `Dialog`'s hero icon, a primary `Tab` in
  Material, a `NavigationItem` in a bar or a rail); `trailingIcon` is one after the text.
- **Names from a fixed set** (a `variant`, an `align`, `justify`, a text `style`, `fillMode`, ...) are strings,
  checked against the names the Notes list: a name that isn't one of them is reported with the names it takes
  (`Button.variant: ButtonVariant ('filled'|'tonal'|...) expected, got string "tonla"`) and the element keeps its
  previous value. Each set is an `---@alias` in the [Lua definitions](extending.md#editor-support-lua-definitions)
  (`ButtonVariant`, `Align`, ...), so the editor completes the names.
- **Non-visual** elements take no layout space and aren't a layout item: put them anywhere among the children,
  for example a `Dialog` or a `Timer` inside a `Row`.

## Common props

Every element takes these: the renderer handles them, whatever the type (`hovered`, `pressed`, a common `onClicked`,
drag and drop and their handlers for the visual ones only). Any other prop is one of the element's type, listed with
it below; a dev build and a UI test run warn about a prop its type doesn't take
([`element`](lua-api.md#elementname---constructor)).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `id` | string | — | Makes the element reachable by name: `nameField.text` at app level, `ids.nameField` inside a [component or delegate](lua-api.md#element-ids), which has its own scope. Ids are weak (they don't keep the element alive); a duplicate in a scope is reported, and so is an app-level id that collides with a `ui` member or a Lua global, since the name would resolve to that instead. Every constructor registers it (`ui.registerId`), the Lua-side `Repeater`, `ListView`, `If`, `Loader` and `Responsive` included: `ListView { id = "list" }` is `list`. |
| `keepUiState` | bool | `true` for `ScrollView`, `ListView`, `TreeNode`, `TabBar`; else `false` | With an `id`: the element keeps its UI state over a hot reload (a `ScrollView`'s or `ListView`'s scroll position, a `TreeNode`'s open state, a `TabBar`'s tab), matched by its id and its component or delegate scope. `false` opts out. Read when the element is built; other built-in types keep nothing. See [UI state across a hot reload](lua-api.md#state-across-a-hot-reload). |
| `parent` | element | — | *Read-only, Lua side.* The element that lays this one out (inline containers are skipped), `nil` for the root: `self.parent` in a binding or handler. A weak reference, kept in a side table; assigning it has no effect (the next sync drops the field; debug builds report it). See [`self.parent`](lua-api.md#selfparent). |
| `visible` | bool | `true` | `false` skips the element entirely: it isn't rendered and takes no space (after its [`exit`](#enter-and-exit) plays, if it has one). On an inline container it hides all of its children. (A `Grid` keeps a hidden child's empty cell.) A binding runs once a frame, however many passes a layout makes over its children (so do `width` and `height` bindings); a handler that ran in between makes the next pass run it again. |
| `enabled` | bool | `true` | `false` disables the element and everything inside it, with the design's disabled colors. |
| `hovered` | bool | — | *Two-way, opt-in.* Give an element `hovered = false` (or `bind(s, "key")`, or an `onHoveredChanged` handler) and imlui keeps it `true` while the mouse is over the element's rect: in its window or a child window of it (a `Card` and the button inside it are both hovered), not under a popup, and also while a control inside is held down. A `bind()` gets the write; a function binding keeps its own value, and a change is told against the state last given, not against what the function returns (so `onHoveredChanged` runs once per change, not on every frame the mouse stays). Written at the end of the frame the change was seen on, after everything rendered, so a binding reads it from the next frame (which is rendered), and what the handler changes can't move an element from under a press of that frame (the pointer leaves one element and presses another on the same frame: a finger, a fast mouse). Elements that don't ask get no field and cost nothing. Not updated while the element isn't rendered (hidden, culled). An element shown in two places is hovered while the pointer is over either copy. Visual elements only: the [non-visual](#non-visual-elements) ones (`ApplicationWindow`, `Window`, `Dialog`, `Snackbar`, `ModalNavigationDrawer`, `MenuBar`, `Timer`, ...) have no rect in their parent's layout and never get it; for a `Window`, give its content a `Column { hovered = ... }`. |
| `onHoveredChanged` | function | — | `onHoveredChanged(self, hovered)`, after `hovered` changed, at the end of that frame; asks for hover tracking by itself. A Lua handler only: `connect()` doesn't take it. |
| `pressed` | bool | — | *Two-way, opt-in, visual elements.* Give an element `pressed = false` (or `bind(s, "key")`, or an `onPressedChanged` handler) and imlui keeps it `true` from the frame the primary button (a mouse's left button, a finger, the pen's tip) goes down on the element's rect until it is released, also while the pointer is dragged out of the rect (as a held button stays held; there's no separate "pressed inside"). Only the element the press [goes to](#presses-and-clicks) is pressed: a `Card` isn't while the `Button` inside it is. A disabled (`enabled = false`, also an ancestor's) or exiting element isn't pressed, nor is one whose press a touch scroll took. Written like `hovered`: a `bind()` gets the write, a function binding keeps its own value and a change is told against the state last given. Not from keys (Space, Enter). An element shown in two places is pressed while either copy is. Elements that don't ask get no field. |
| `onPressedChanged` | function | — | `onPressedChanged(self, pressed)`, after `pressed` changed; asks for press tracking by itself. A Lua handler only. |
| `focused` | bool | — | *Two-way, opt-in.* Give an element `focused = false` (or `bind(s, "key")`, or an `onFocusedChanged` handler) and imlui keeps it `true` while the keyboard focus is on its control or on a control inside it: a `TextField` being typed in (clicked, tabbed to or given [`focus()`](#focus)), a control whose focus ring shows (reached with Tab or the arrows, or given `focus()`: Space and Enter act on it), a `Column` while one of its fields has the focus, a clickable `Card` focused itself. A control only clicked (a `Button`, a `Slider`), which shows no ring and takes no key, isn't focused, nor is any while nothing has the focus (an app that just started, until a Tab). The same in a window and in a terminal; whether the app's window has the OS's focus is [`window.focused`](lua-api.md#the-window). Written like `hovered`: a `bind()` gets the write, a function binding keeps its own value and a change is told against the state last given. Written at the end of the frame the change was seen on, after everything rendered (the tree and the overlays), so a binding reads it from the next frame (which is rendered). The input of that frame went to what was on screen: a click on a list row takes the focus from a search field above it on the very frame it presses the row, and a handler that then hides the field's row moves the list only on the next frame, so the press still goes to the row. Not updated while the element isn't rendered (hidden, culled, out of a `ListView`'s range). An element shown in two places is focused while either copy is. Elements that don't ask get no field and cost nothing. |
| `onFocusedChanged` | function | — | `onFocusedChanged(self, focused)`, after `focused` changed, at the end of that frame (see `focused`); asks for focus tracking by itself. A Lua handler only. |
| `onClicked` | function | — | *Visual elements whose type has no `onClicked` of its own* (a `Card`, a `Column`, `Text`, `Image`, ...): `onClicked(self, x, y)` on a click, a press and a release on the element's rect (out and back in before the release still clicks), with `x`, `y` in dp from its top-left corner, as on a `Canvas`. Presses that an item inside takes don't click it (see [Presses and clicks](#presses-and-clicks)); neither does a disabled or exiting element, nor a touch drag a scroll view took (past the touch slop). With one, the element is a keyboard stop: Tab reaches it (Material's focus ring around its rect) and Space or Enter clicks it, at its center. Types that declare their own (`Button`, `IconButton`, `ListItem`, `Chip`, `Canvas`, `NavigationItem`, `RadioButton`, `MenuItem`, `Menu`; the [signals table](#signals)) keep theirs, with their own arguments, and the renderer doesn't call it. A Lua handler only: `connect()` doesn't take it on such an element. |
| `windowDrag` | bool | `false` | *Visual elements.* `true`: the element's rect is a **drag area** of a window without the system title bar ([`ApplicationWindow { titleBar = false }`](#applicationwindow)). A press there where nothing inside takes the pointer (a `Button`, a `TextField`, any control: an item ImGui reports hovered) moves the window, a double click maximizes or restores it, and a drag to a screen edge snaps it, as on a system title bar: the OS does all of it, through the window's hit test, which reads the drag areas the last frame rendered (see [Architecture](architecture.md#windows-without-a-title-bar)). Only the part in view counts (clipped by its window); none while the element exits; it stops being one on the frame it stops rendering or turns `false`. A [`TitleBar`](#titlebar) is one by itself. In a window with the system title bar it does nothing. |
| `dragValue` | any | — | *Visual elements.* The element can be dragged to another one inside the app, as this value (a binding is read when the drag starts; `nil` or `false`: it can't be dragged). With `dragPreview`, `dragging` and `onDraggingChanged`: see [Drag and drop](#drag-and-drop). |
| `onDropped` | function | — | *Visual elements.* `onDropped(self, drop)`: things can be dropped on the element, files and text from other programs and other elements' `dragValue`. With `onDragOver`, `dropHovered` and `onDropHoveredChanged`: see [Drag and drop](#drag-and-drop). |
| `tooltip` | string | — | A plain tooltip (inverse surface colors, `bodySmall`) on hover, also while disabled, placed at the element (centered on it, 4dp above it, below it when the window has no room above; it doesn't follow the mouse), and on an element with a common `onClicked` while Tab focuses it. None for an empty text (a binding that returns `nil` or `""`) or inside an exiting element. Read only while the element is hovered (or focused): a binding that formats the text costs nothing otherwise. |
| `tooltipAppearance` | string | `"normal"` | The tooltip's look: `"normal"` or `"inverted"` (Fluent 2's inverted tooltip, dark in both themes; see [Theming](theming.md#the-fluent-design)). Material's plain tooltip is already the inverse surface, so it draws both alike. Another value is reported, and `"normal"` is used. Read with `tooltip`, only while it shows. |
| `contextMenu` | `Menu` | — | *Raw.* A [`Menu`](#menubar-menu-menuitem) opened at the pointer by a right click on the element, a long press of a finger (0.5s, without moving), or the Menu key or Shift+F10 while the keyboard focus is on the element or inside it (under the focused item). Visual elements only; see [`contextMenu`](#contextmenu). |
| `opacity` | number | `1` | *Visual elements.* 0 to 1 (clamped; a string Lua reads as a number, `"0.5"`, counts as that number, as for the sizes; anything else, or a value that isn't finite, counts as unset): fades everything the element draws, its child windows (`Card`, `ScrollView`, a `Box`'s layers) included. Nested opacities multiply. At `0` the element still lays out, renders and takes input: it is only invisible, so a transition can fade it in (use `visible = false` to remove it). |
| `offsetX`, `offsetY` | number | `0` | *Visual elements.* dp: moves what the element draws, right and down (at most 1e6 either way). See the notes below the table. |
| `scale` | number | `1` | *Visual elements.* Scales what the element draws about the center of its rect. `scaleX` and `scaleY` multiply it on one axis (`scale = 2, scaleX = 0.5`: 1 x 2). Each, and their product, is kept within -10000 to 10000; 0 shrinks it to a point, a negative scale mirrors it. |
| `transition` | table | — | Animates the props it names to whatever value they resolve to: the visual props, `width`/`height` between two fixed sizes, and the element type's number and color props. A value per prop: a duration in ms, `{ duration, easing }`, `{ spring = true }` or `{ stiffness, damping }`, or `false`; `default` applies to every animatable prop it doesn't name. See [Transitions](#transitions). |
| `enter` | table | — | *Visual elements.* The visual props' values it starts from when it appears (`visible` turns true, its first frame, added by an `If`, `Loader` or `Repeater`): `{ opacity = 0, offsetY = 12 }`. They move from there to what the props resolve to. See [Enter and exit](#enter-and-exit). |
| `exit` | table | — | *Visual elements.* The visual props' values it moves to before it goes (`visible` turns false, taken out by an `If`, `Loader` or `Repeater`). It keeps its slot and takes no input meanwhile, and is removed once they settle. See [Enter and exit](#enter-and-exit). |
| `enterOnStart` | bool | `true` | `false`: the `enter` doesn't play on the tree's first frame (the app's start, a hot reload). |

The visual props (`opacity`, `offsetX`/`offsetY`, `scale`/`scaleX`/`scaleY`) take plain values or bindings, and
change how the element is drawn, never its layout: it keeps its slot, its size and its place for whatever follows,
and the renderer moves, scales and fades what the element drew after drawing it
([how](architecture.md#how-the-common-props-work)). So:

- **Hit-testing doesn't follow.** Clicks, hover (`hovered`, `tooltip`), presses (`pressed`, a common `onClicked`) and
  keyboard focus stay on the element's laid out rect, not where it is drawn: a button that shrinks while `pressed`
  stays pressed under the pointer.
- **Its parent still clips it.** A moved or scaled element is cut by the clip rect it renders in (its parent's: a
  `ScrollView`, a `Card`, a `Grid` cell's column, the window; a `Box`'s later layer is cut by the box's, not by its
  own rect) at its new place; its own clip rects move with it. So is an overshoot: an `outBack` tween or a spring
  with `damping` below 1 on `offsetX`/`offsetY` or `scale` that carries the element past its parent's edge is cut
  there. Leave room for it inside the parent (its `padding`, a margin of `Spacer`s, a track narrower than the
  parent), or move the parent instead.
- **What lands in view is drawn.** ImGui's own clipping (a widget outside the clip rect, the lines of a text outside
  it) and imlui's culling (a stack's children out of view) look at the layout, not at the drawing. So while a moved
  or scaled element renders, the clip rect they look at is widened to what its transform brings into view, placed by
  the element's size on the last frame: `Column { scale = 0.5, ... }` shows its lower children, a shrunk `Text` its
  lower lines, and content laid out outside the clip rect shows once moved into it. Not on the element's first frame
  (its size isn't known yet), not past a scale of 1/16 (below it, only what 1/16 would show), and not for its parent:
  a stack still culls a child by the child's laid-out rect, so give the offset to the container rather than to a
  child laid out of view. Hover inside it is tested against the same wider clip rect, at the laid-out place.
- **Child windows follow, popups don't.** The child windows the element opens (`Card`, `ScrollView`, `Box` layers,
  a `NavigationRail`'s list) are moved, scaled and faded with it, and so is what it draws on the foreground draw list
  (a `Slider`'s value bubble; it keeps that list's clip rect, the whole viewport); popups, menus, tooltips, a `Dialog`
  or a `Window` are windows of their own and aren't.
- **An error doesn't undo them.** When an error cuts the render pass short, what an element drew before it is still
  faded and moved (its clip rects aren't moved then).
- **Unset, they cost nothing** per frame, and `opacity = 1` with no offset or scale costs no drawing work either. A
  field written later (also with `rawset`) is seen on the next render. An element with a metatable of its own (made
  from a prototype) reads all of them every frame, a few lookups. See
  [How the common props work](architecture.md#how-the-common-props-work).

### focus()

Every element (but the inline containers) has the method `element:focus()`: it gives the keyboard focus to the
element's control on the next frame, as if the user had reached it with Tab.

```lua
TextField { id = "search" }
Shortcut { "Ctrl+F", onActivated = function() search:focus() end }

Dialog { open = bind(s, "asking"), title = "Delete it?",
         actions = { Button { "Cancel", id = "cancel" }, Button { "Delete" } } }
watch(s, "asking", function(open) if open then cancel:focus() end end) -- Enter cancels
```

- **A button, a switch, a slider, ...** shows its focus indicator, and Space or Enter activates it. It isn't clicked.
- **A `TextField`** is edited, its text selected: what is typed replaces it. A `TextArea` comes back to its caret.
- **A field already being edited** (also a `SpinBox`'s number, a picker's text) stays as it is: the caret, the
  selection and the scroll position. To select its text, call [`select()`](#textfield--textarea).
- **An element with a common `onClicked`** (a clickable `Card`) is focused itself.
- **Any other element** gives it to the first control inside it: `form:focus()` starts at the form's first field. One
  without a control leaves the focus where it was. So does a disabled one, or one that plays its `exit`.
- **Not on screen yet** (a hidden page, a closed `Dialog`, behind a modal dialog): it takes the focus once it shows, or
  the dialog over it is closed, unless another `focus()` came after it. Out of view in a scrolling container, it is
  scrolled to; a `ListView` item that isn't built has to be brought into view first (`positionViewAtIndex`).

A type registered from C++ with a `focus` method of its own keeps it.

Which element has the focus is the common prop [`focused`](#common-props), with `onFocusedChanged`:

```lua
TextField { id = "search", focused = false }
Text { "Enter searches", visible = function() return search.focused end }
Column { onFocusedChanged = function(_, f) s.editing = f end, TextField { ... }, TextField { ... } }
```

### Presses and clicks

A press goes to the innermost element under the pointer that takes it, so `pressed` and a common `onClicked` nest:

- A control inside takes its own presses: a `Button` in a clickable `Card` clicks the button, not the card, and the
  same goes for a `Slider`, a `TextField`, a `Switch`, a `ScrollView`'s scrollbar, or a disabled control (it takes the
  press and does nothing with it). The card's padding and its plain content (`Text`, an `Image`) click the card. So does
  [selectable text](#selectable-text), unless the press becomes a drag, which selects; a link in a text is a control.
- A nested element with `pressed` or a common `onClicked` takes the presses on its rect before its ancestors.
- An element with `pressed` and its own control (`Button { pressed = false }`) is pressed while its control is held.
- An item hovered first keeps the pointer also when it allows overlap: a `Table` row in a clickable `Card` clicks
  the row. A `TextField`'s padding and label are the field's: a press there focuses the field, not the card.
- Disabled (`enabled` turns false) or starting its exit while held, an element is released at once, also with the
  pointer outside it. One that stops rendering while held (hidden, removed, also by its own `onPressedChanged`) is
  released on the next frame: `pressed = false` (a `bind()` writes its source) and `onPressedChanged(self, false)`,
  as on a release, so a push-to-talk button always hears the end of the press. One that keeps rendering but stops
  asking for it while held (its `pressed` and `onPressedChanged` set to `nil`) is forgotten: nothing is written.

Hover is unaffected: `hovered` is still true for a card and the button inside. (How presses are routed:
[How the common props work](architecture.md#how-the-common-props-work).)

```lua
local p
p = Card { pressed = false, onClicked = function(self, x, y) print("card at", x, y) end,
           scale = function() return p.pressed and 0.97 or 1 end, transition = { scale = 100 },
           Text { "Tap the card" }, Button { "Not the card", onClicked = function() print("button") end } }
```

**Cost.** An element without `pressed`, `onPressedChanged`, `onClicked` (or `hovered`, `onHoveredChanged`) pays
nothing for them, and neither does a type with an `onClicked` of its own (a `Button`). On the frame a press starts,
every visual element makes one quick test to find the innermost one. Details:
[How the common props work](architecture.md#how-the-common-props-work).

**Keyboard focus.** [`focus()`](#focus) focuses an element from a script. A click on an element with a common `onClicked` gives it the keyboard focus, as a click on a
`Button` does. ImGui's first Tab after the mouse (while no focus ring shows) shows the ring on the focused element
itself, the one just clicked, for a `Button` and a clickable `Card` alike; the next Tab goes on to the following stop.
Focused, it shows its `tooltip`. A press of an element with `pressed` only (not a Tab stop) leaves the focus where it
was.

**Not supported:** `pressed` from keys (Space or Enter click a focused element but don't press it), presses of the
other mouse buttons, and `connect(el, "onClicked", fn)` on a type that doesn't declare `onClicked`.

### Drag and drop

An element with `onDropped` is a **target**: files and text dragged from other programs, and elements of the app, can be
dropped on it. An element with `dragValue` is a **source**: it can be dragged to a target.

```lua
Card { dropHovered = false,
       color = function(self) return self.dropHovered and "primaryContainer" or nil end,
       onDragOver = function(self, drop) return drop.external or drop.value.kind == "photo" end,
       onDropped = function(self, drop)
           if drop.files then for _, path in ipairs(drop.files) do importPhoto(path) end
           elseif drop.value then album:add(drop.value) end
       end,
       Text { "Drop photos here" } }

Card { dragValue = photo, dragging = false, opacity = function(self) return self.dragging and 0.4 or 1 end,
       dragPreview = function() return Image { source = photo.source, width = 96 } end,
       Text { photo.name } }
```

| Prop | Type | On | Notes |
|---|---|---|---|
| `onDropped` | function | target | `onDropped(self, drop)`, for what was dropped. It makes the element a target. |
| `onDragOver` | function | target | `onDragOver(self, drop)`: return `false` to refuse. Called on each frame something is over the element, and once more as it is dropped. An error refuses too. Without it, everything is taken. |
| `dropHovered` | bool | target | *Two-way, opt-in*, as `hovered`: `true` while something the element takes is over it. `onDropHoveredChanged(self, hovered)` follows it. An element shown in two places is drop-hovered while either copy is. |
| `dragValue` | any | source | What is dragged: any Lua value (a function is a binding, read as the drag starts). `nil` or `false`: not draggable. |
| `dragPreview` | element or function | source | What shows beside the pointer (above a finger): an element that is nowhere else, or a function called once as the drag starts that returns one. An element that fills is as wide as the source. Unset: a label with the element's `text`, or with the value when it is a string or a number, else an empty box of the element's size. |
| `dragging` | bool | source | *Two-way, opt-in*: `true` from the start of the drag to its end. `onDraggingChanged(self, dragging)` follows it; `false` comes after the target's `onDropped`, and also when there was no drop. |

`drop` is a table:

| Field | |
|---|---|
| `x`, `y` | Where it is, dp from the target's top-left corner. |
| `value`, `source` | An element of the app was dragged: its `dragValue`, and the element. |
| `external` | `true`: it comes from another program. |
| `files` | Paths, when it was files (and folders). Only in `onDropped` and the last `onDragOver`: the system doesn't say earlier what is dragged. [`readFile`](lua-api.md#file-dialogs-and-the-users-files) reads them. |
| `text` | The text, when it was text. As `files`, only once it is dropped. |

- **Nested targets**: the innermost one under the pointer that takes it gets it. One that refuses leaves it to the
  target around it. Disabled elements, elements playing their `exit`, and what is behind a modal dialog get nothing.
- **A drag starts** from a press that [goes to](#presses-and-clicks) the source itself (not to a popup it opened: a
  `ComboBox`'s list, a `DatePicker`'s calendar), so a `Slider` in a draggable row
  still slides. On a [selectable `Text`](#text) inside, dragging drags the source; a double click still selects a
  word. With a mouse or a pen it starts after 4dp, and the source isn't clicked then. A finger drags the source after
  holding it for 0.4 s, or at once in a direction no [`ScrollView`](#scrollview) around it scrolls: scrolling a list of
  draggable rows works as ever.
- **Near the edge of a scrolling view** (40dp) the view scrolls, and the wheel scrolls too. The source may be scrolled
  away, or removed: the drag goes on with its value.
- **Escape cancels**, and nothing else sees that Escape (a `Dialog` stays open). So do Back, and the app losing the focus.
- **No highlight of its own**: a target shows `dropHovered` as it likes. The mouse shows "not allowed" over what doesn't
  take an app's element.
- The system lets the user drop on the window only once a target was on screen.

**Not supported**: dragging out to other programs (SDL has no way to), dropping anything but files and text, dragging with
the keyboard (offer a menu or buttons as well), and `connect()` on these handlers. On Linux it depends on the desktop what
can be dropped; on Android other apps rarely offer anything. In a browser
[files are copies, and folders are left out](getting-started.md#web-experimental).

**Cost.** An element with neither `dragValue` nor `onDropped` pays nothing
([how](architecture.md#how-the-common-props-work)).

### Transitions

`transition` makes props move to a new value instead of jumping there. The props keep their usual values (plain
values or bindings); whenever one resolves to something else, it animates from where it is to the new value:

```lua
local s = state { open = false }

Card {
    width   = function() return s.open and 400 or 200 end,
    opacity = function() return s.open and 1 or 0.6 end,
    offsetY = function() return s.open and 0 or 8 end,
    transition = {
        width   = 200,                                         -- ms, the "standard" easing
        opacity = { duration = 150, easing = "outCubic" },
        offsetY = { spring = true },                           -- or { stiffness = 300, damping = 0.8 }
    },
}

ProgressBar { value = function() return s.done / s.total end, transition = { value = 300 } }
Column { padding = function() return s.dense and 4 or 16 end, transition = { padding = 250 } }
```

| Entry | Meaning |
|---|---|
| a number | A tween of that many ms, with the `"standard"` easing (Material 3's). |
| `{ duration = ms, easing = name }` | A tween; `duration` defaults to 200 ms (at most 60 s: a longer one is cut to it), `easing` to `"standard"`. The easings: `linear`, `inQuad`, `outQuad`, `inOutQuad`, `inCubic`, `outCubic`, `inOutCubic`, `outBack` (overshoots by about 10%; a type's own number prop eased from 0 or more to a target of 0 or more stays at 0 or more, so a spacing or a padding eased down doesn't overshoot to a negative value), `standard`. A new value while it moves bends the curve towards it and keeps its progress, so the move still ends on time. |
| `{ spring = true }`, `{ stiffness = 300, damping = 0.8 }` | A spring that keeps its velocity, so a target that changes mid-way bends the motion instead of restarting it: the best fit for a value that changes all the time (a progress that streams in). `stiffness` 170 and `damping` (the ratio) 1 by default: 1 doesn't overshoot, below 1 overshoots and rings, above 1 is slower (at most 10, and a stiffness of at most 1000000: a larger one is cut to it). A stiffness or damping makes the entry a spring, unless it says `spring = false` (a tween then). A spring has no `duration`: one given is reported and ignored. |
| `false` | No transition for that prop (to leave it out of `default`). |
| `default = ...` | The entry for every animatable prop the table doesn't name. |

- **What animates.**
  - `opacity`, `offsetX`/`offsetY`, `scale`/`scaleX`/`scaleY`.
  - `width` and `height` between two fixed sizes (a change to or from fill or automatic jumps: there is no
    size to ease from).
  - The element type's own float and double props (a `Slider` or `ProgressBar` `value`, a `Column`'s or `Card`'s
    `padding`, a `Grid`'s `spacing`), optional ones too (a `Card`'s `rounding` and `spacing`, a `Column`'s, `Row`'s
    or `ScrollView`'s `spacing`, a layout container's `paddingLeft`, ...: between two values it eases, to or from unset
    (the type's default) it jumps).
  - Its color props (a `Text`'s or `Icon`'s `color`, a `Card`'s, an `Image`'s `tint`: each channel eased; a role, a
    hex or a table alike). A color that becomes or was unset (the theme's default) jumps, and so does every color
    when the theme changes: the new theme's colors appear at once, not faded in.
  - Not: integer and choice props and strings, the raw props a type reads itself (an `ApplicationWindow`'s or
    `Dialog`'s `spacing`), and the number props an in-between value means nothing for: a `Slider`'s or `SpinBox`'s
    `min`, `max` and `stepSize`, a `SpinBox`'s `value`, a
    `Timer`'s `interval`, a `Snackbar`'s `shownAt` and `duration`.
  - `default` covers every prop that animates and skips the others; an entry that names one that doesn't is reported
    once in the error overlay, and the prop takes its new value at once. A prop that is unset takes its default at
    once.
- **Only what C++ reads is eased.** The table, and a `bind()`'s source, keep the target value. A value the widget sets
  itself (a `Slider` dragged with `value = bind(s, "volume")`, a field it writes back) is taken at once, never eased;
  a handler that then changes it again (rounds what the user picked) eases from the widget's value.
- **No animation on appear.** An element's first frame shows its values as they are; so does a new element after a
  hot reload. To animate an appearance, give it an [`enter`](#enter-and-exit).
- **One value a frame.** Layouts read a size on several passes; each sees the same value, and the animation moves at
  the frame rate (frame-rate independent, frames requested while it moves, none once it settles).
- **Not rendered, not moving.** A culled or hidden element's animation stays where it was and goes on from there when
  the element comes back, unless that is more than 600 frames later: a visual prop or a size then starts at its
  target, as if at rest; a type's own prop goes on from the value its element holds (where it was when it stopped
  being rendered) to the target. A plain-value prop that moves is synced every frame until it settles.
- **Settling.** A move ends on its target: a tween at its duration, a spring once it is close enough to it (for a
  type's own number prop, within 1/10000 of its value), or once a frame's step no longer moves it. Then no frame is
  requested for it any more.
- **A `transition` binding** (`transition = function() ... end`) is read once a frame: a new spec applies from the
  next frame that reads it.
- **Cost.** Without a `transition`, an element pays one raw lookup of it where a prop could ease (a set visual prop,
  a fixed `width` or `height` a layout reads, the sync of a type with a number or color property), and nothing for a
  fill or auto size while no element has eased a size. With one, a hash lookup more.
- An easing name that isn't one of the above, or an entry that isn't a number, a table or `false`, is reported once in
  the error overlay, and that prop doesn't animate.

### Enter and exit

`enter` and `exit` animate an element's appearance and its removal. `enter` gives the values its visual props start
from when it appears, and `exit` the values they move to before it goes. `transition` says how each one moves:

```lua
local s = state { open = false }

Card {
    visible    = function() return s.open end,
    enter      = { opacity = 0, offsetY = 12 },   -- where it starts when it appears
    exit       = { opacity = 0, scale = 0.95 },   -- where it goes before it is removed
    transition = { opacity = 150, offsetY = { spring = true }, scale = 120 },
}

If { condition = function() return s.open end,     -- on an If, Loader or Repeater: its content's
     enter = { opacity = 0 }, exit = { opacity = 0 }, transition = { opacity = 150 },
     Card { ... } }

Repeater { model = function() return s.items end, key = function(item) return item.id end,
           enter = { opacity = 0, offsetX = -16 }, exit = { opacity = 0 },
           delegate = function(item) return Row { ... } end }  -- per row added or removed
```

- **Enter.** When the element appears, each prop `enter` names starts at its `enter` value and moves to what it resolves
  to. It appears when its `visible` turns true, on its first frame, and when an `If`, a `Loader` or a `Repeater` adds
  it (an `If`'s condition turns true, a `Loader`'s item becomes it, a row the model added). The first frame of the
  tree (the app's start, a hot reload) plays it too; `enterOnStart = false` skips it there, and only there.
- **One enter at a time.** An element that appears on the same frame as its nearest ancestor with an `enter`, while
  that ancestor's enter plays, doesn't play its own: the ancestor brings it in. This holds however they appear: the
  tree's first frame, a page a `Loader` brings in, an `If`'s content, a `Repeater` row's content, or `visible`. (An
  element that was shown before its parent was hidden doesn't play its own when the parent comes back either.) The
  ancestor doesn't have to be the parent: a `Column` without an `enter` in between doesn't change it. An element that
  appears in an ancestor shown already (a row added to a list on screen) plays its own.
- **Exit.** When its `visible` turns false, or its `If`, `Loader` or `Repeater` takes it out (the condition turns
  false, the item changes, the model drops the row), the element keeps rendering in its slot while each prop `exit`
  names moves to its `exit` value. It is removed on the frame after they all settled. A `Repeater` row exits where it
  was, between the rows around it; a `Loader`'s old item exits before the new one, which enters meanwhile.
- **How they move.** By the prop's `transition` entry (its `default` without one); a prop `transition` doesn't name
  moves by a 200 ms tween with the standard easing, while the enter or exit plays. `transition = { opacity = false }`
  makes it jump, and `transition = { default = false }` makes every prop it doesn't name jump. An exit starts where
  each prop is: a prop that moved after the enter (`offsetX` bound to a drag) exits from there. Only the visual props (`opacity`, `offsetX`/`offsetY`, `scale`/`scaleX`/`scaleY`) enter and exit;
  the values are clamped like the props (`opacity` 0..1, offsets in dp).
- **No input while it exits.** Clicks, hover and keyboard don't reach it (ImGui's disabled item flag, without the
  disabled look: it fades out as it was; a disabled element inside it still looks disabled). An item inside that
  was active (a focused `TextField` being typed in, a held control) is released when the exit starts, and Tab skips
  the controls inside. `hovered` is false from then on (with `onHoveredChanged`), and no tooltip shows inside it:
  neither its own `tooltip` nor that of any element in it. An `exit` with nothing to move (empty, or bad and reported) doesn't exit: the element goes at once.
- **Its slot stays, then collapses at once.** What follows doesn't move until the exit ends. (`width` and `height`
  don't ease to 0 in this version.)
- **Shown again mid-exit, it turns around** from where its props are, to what they resolve to: no jump.
- **It ends.** An exit lasts until its props settle, at most 2 s (or its longest tween, if longer): a spring that rings
  doesn't keep it. One that stops being rendered (culled, its parent hidden) is over at once. Then no frame is
  requested for it.
- **On an `If`, `Loader` or `Repeater`,** `enter`, `exit`, `transition` and `enterOnStart` are its content's: each
  child that doesn't set one gets the container's while the container shows it. They are written into the child's
  table when the container first shows it, and taken back when it stops showing it (its exit ended, or it had none),
  so a page kept in a table and shown by another `Loader` later gets that one's, or none. The child's own fields are
  never changed. `enterOnStart` and `transition` are given only to a child that then has an `enter` or `exit`. The
  container's `transition` is for the enter and exit: the child gets its entries for the visual props, and its
  `default` only for the visual props the `enter` or `exit` names, so a container's `default` doesn't ease a child's
  `width` or colors. (A `transition` binding is passed as it is.) A child's own `enter` or `exit` plays on its
  container's changes too.
- **Inline rows.** A row that is itself an `If`, `Loader` or `Repeater` (`Repeater { delegate = function(it) return
  If { ... } end }`) gets them as its own, so they apply to what it shows: an added row's children enter, and a
  dropped row's children exit in its place. Taken back, they are taken back from what it shows too, so an inline
  page (an `If` kept in a table) shown by another `Loader` later passes on that one's, or none.
- **What counts as a removal.** The container keeps an exiting child until its exit ends; then it is dropped like any
  other child. A `Repeater` row whose key comes back while its old delegate exits gets a new delegate, which enters
  after it; a `Loader` item, an `If` child or a row that is the same table turns around. A delegate rebuilt **in the
  same place** replaces the old one without an exit, and doesn't play the container's `enter`: without a `key`, the
  same index (only the rows past the model's new end exit, and the rows past its old end enter); with one, the same
  key (a C++ list model's changed row). So a `model` that returns new item tables on every call doesn't exit and
  rebuild every row on every frame. Give the `Repeater` a `key` to animate removals in the middle of the list.
  A `Loader` item replaced on the call right after the one that showed it is dropped the same way (an `item` function
  that builds a new element on every call never exits nor enters): give `exit` a stable item, kept in a table or
  built once. A delegate's or item's **own** `enter` still plays on each new element. An item, child or row taken
  out and back on the same frame doesn't exit on it, and one whose exit had ended already enters again.
  `ListView` rows don't exit (a removed row goes at once), and a row it builds as it scrolls in plays its own `enter`.
- **Not rendered, not kept.** The container references an exiting child weakly once a frame goes by without it
  rendering (its container culled, in a hidden tab): its exit is over then, the child is dropped on the container's
  next call, and it can be collected (a `Timer` in it stops) even if the container never renders again. One that
  another place shows meanwhile (a page kept in a table, in the tab switched to) is shown there: it turns around when
  that is on the very next frame, else it enters.
- **Errors.** An `enter` or `exit` that isn't a table, a name that isn't a visual prop, and a value that isn't a
  finite number are reported once in the error overlay; the other entries work.
- **Cost.** Without `enter` and `exit`, an element pays nothing more per frame (its sync tells it has neither, see
  the visual props), two raw lookups while hidden, and an `If`, `Loader` or `Repeater` one field read per call. With
  them, an element at rest costs a hash lookup. A `Repeater` with them compares nothing per row while its list didn't
  change (a call costs about what it costs without them), and allocates nothing per call while rows exit.

### Sizes

Props of type `size` (mostly `width` and `height`, read *raw*) share one set of rules, applied the same way by every
element and control, so a fill is exactly the available width (or height) everywhere:

| Value | Meaning |
|---|---|
| `> 0` | A fixed size in dp. |
| `"fill"` | All the space that's left. |
| `0` (or unset) | Automatic: the element's own default, given in its table: its natural size, or `0 (fill)` for the elements that fill by default (`Card`, `TextField`, `Slider`, `Grid`, `ScrollView`, `TopAppBar`, ...). |

The available width is the space the parent gives: the width of a `Column` with `width` (less its
[padding](#padding)), a `Grid` cell, the content of a `Card` or `ScrollView`, else the window's. A fill is at least 1px. Heights fill the
space left below the element in its window or scroll region.

Anything else is reported. The numbers `-1` (fill) and `-16` (fill, less 16dp) that older scripts have, and
`fillWidth = true`, are errors that say what to write now: `"fill"`. To leave space beside a fill, give the container a
`padding`, or put what needs the space next to it in the same `Row` or `Column`, where a fill takes what the others
leave:

```lua
Column { height = "fill",
    ListView { height = "fill", ... },   -- what the line below leaves
    Text { "F1 Help" },
}
```

Only the elements whose table lists `width` / `height` read them. `Window`'s `width`/`height` and
`ModalNavigationDrawer`'s `width` are plain dp numbers instead (no `"fill"`).

### `menu`

`Button` and `IconButton` take `menu = Menu { ... }` (*raw*): clicking the button opens the menu's children as an
anchored dropdown (at least 112dp wide) under the button. The `Menu`'s own `visible = false` keeps it from
opening (and closes it while open); its `enabled = false` disables every item in it. See [Menu](#menubar-menu-menuitem).

### `contextMenu`

Every visual element takes `contextMenu = Menu { ... }` (*raw*): the same `Menu` (`MenuItem`s, `Divider`s, submenus,
a `Repeater` of items) as a popup at the pointer, drawn by the design's menu. It opens on

- a **right click** on the element (on its release, as desktop context menus do);
- a **long press** of a finger on it: held 0.5s without moving past the touch slop (8dp). What the finger pressed
  lets go, so lifting it neither clicks nor picks an item;
- the **Menu key or Shift+F10** while the keyboard focus (shown, after Tab or the arrow keys) is on the element or
  on a control inside it: the menu opens under the focused item and takes the focus, so the arrow keys and Enter
  choose an item.

The **innermost** element with a menu under the pointer (or around the focus) opens its own; its ancestors' stay shut.
A row of a `ListView` or a `Repeater` delegate has its own (built with the row, so its items see the row's data). An
element doesn't track anything for it until it has one (its table's stamp says so): an element without one costs
nothing. Not on a disabled element, or one inside an exiting element. Like `menu`, the `Menu`'s own
`visible = false` keeps it shut, and `enabled = false` disables its items. Escape or a click elsewhere closes it.

```lua
ListView { model = function() return files.items end, delegate = function(file)
    return ListItem { file.name, contextMenu = Menu {
        MenuItem { "Open", onClicked = function() files.open(file) end },
        MenuItem { "Rename", onClicked = function() files.rename(file) end },
        Divider {},
        MenuItem { "Delete", onClicked = function() files.delete(file) end } } }
end }
```

A `selectable` [Text](#text)'s right click is its own: its `menu` (or the default Copy / Select all), and without a
`menu`, its `contextMenu` in place of the default one.

### Stacking containers

Elements that stack their children top to bottom (`ApplicationWindow`, `Window`, `Dialog`, `Column`,
`ScrollView`, `ListView`, `Card`, `Section` (while expanded), `Tab`, `ModalNavigationDrawer`,
`BottomSheet`) also take:

| Prop | Type | Default | Notes |
|---|---|---|---|
| `spacing` | number | ImGui item spacing | Vertical gap between visible children, in dp. Declared by `Column`, `ScrollView`, `ListView` and `Card`; *raw* on the others. |
| `align` | `"start"` \| `"center"` \| `"end"` | `"start"` | Horizontal position of each child in the available width, by its width (see below). A child that fills is as wide as the stack, so `align` doesn't move it. A property of every stacking container: another name (a typo, `"right"`, `"top"` or `"bottom"`) is reported, once, when it is written, with the names it takes, and the children are placed at the start meanwhile. |
| `cull` | bool | `true` | *Raw.* `false` renders every child, also those out of view. By default a child out of view whose size is known is skipped and only its size is laid out (its bindings don't run); positions and the scroll range are the same either way. See [Culling](architecture.md#culling); `ui.setCulling(false)` turns it off everywhere. |

Non-visual children are rendered in place and don't count for the spacing. Children that hold the item being edited
or dragged, the keyboard focus, an open popup or a non-visual element (a `Dialog`, a `Timer`) are never culled. A
[`Shortcut`](#shortcut) is the exception: it goes with what holds it, and isn't active while that is culled.

**Long lists belong in a `ListView`.** Culling skips the rendering of a child out of view, not the visit: a stack
still reads each child's `visible` and lays out its cached size, every frame, so a `Column` (or a `Repeater` in
one) of 10,000 children costs 10,000 cheap steps a frame even when 20 are in view, and builds every delegate up
front. A [`ListView`](#listview) builds and visits only the items in and near view, so a frame costs the same for any
length.

**How `align` knows a child's width before drawing it** (the rules are in
[Sizes can take a frame to settle](behavior.md#sizes-can-take-a-frame-to-settle)):

- Every built-in element whose size follows from its props, the font and the theme knows it up front (its *intrinsic
  size*: `Text`, `Icon`, `Button`, `Checkbox`, `Chip`, `TextField`, `ProgressBar`, `Image`, ...). So do `Column`,
  `Row`, `Card`, `Section`, `TopAppBar` and `NavigationBar` when all their children do. They're in place on every
  frame, the first included.
- Any other child (a custom element without an intrinsic size, a stack holding one, a `ScrollView`, `Grid`, `Table`,
  `TabBar`, `TreeNode`) is placed by its width on the last frame. When that changed, another frame follows right away,
  so the layout settles by itself even when nothing else is redrawing (a `Timer` changing a label, a script setting a
  prop). See [what still lags](architecture.md#layout).
- On a child's very first frame, when neither is known, it is laid out but not shown, and appears in place on the
  next frame. The same goes for `Row` (see there: only where a wrong width would shift its siblings), `TopAppBar`
  actions and `NavigationRail` destinations.
- A size, once measured, is kept while the child is hidden (another tab, an `If` branch, a collapsed section, for at
  least a minute), so a child that comes back is in place on its first frame.
- A child that fills needs no measured width: it is as wide as the stack.

**Where an aligned stack aligns.** A stack without a `width` of its own (a `Column` with an `align`) aligns its children
in the available width when its parent lays it out in a box (a window, a `Column` with `align = "start"`, a `Card`,
a `Row`'s fill), so `Column { align = "center", ... }` at the top of a page centers its children in the page. Where
its parent places it by its own width (a child of a `Row` that doesn't fill, a child of an aligned stack, a
`NavigationRail`'s `header`), it is as wide as its widest child, its intrinsic width, and aligns the children in
that: `Row { Column { align = "center", Text { "42" }, bar, Text { "Jan" } }, ... }` is a bar chart's column, as
wide as its bar or its labels. A stack that holds a fill fills (in a `Row`, its share) and aligns in that.

## Values that come back from C++

Whole numbers reach Lua as **integers**: `math.type(v) == "integer"`, and `tostring(v)` is `"5"`, not `"5.0"`.
[`LuaConvert`](extending.md#value-conversion) pushes a floating-point value that is a whole number as a Lua
integer, and integer-typed props as integers. That covers every value the element hands to Lua: two-way
write-backs, `on<Prop>Changed` values and signal arguments. So `TabBar.currentIndex`, a `Slider` value with an
integral `stepSize`, a `TabBar`'s `onCurrentIndexChanged(self, index)` and `Canvas.onClicked`'s whole `x`, `y` are
integers. Fractional values stay floats. The `value` of a `ComboBox`, `SegmentedButton` or `RadioGroup` is the
exception: it comes back as the option holds it, so a float option value stays a float. The Canvas painter's fields (`p.width`, `p.mouseX`, ...) are pushed as
plain numbers (floats).

Every write-back also emits **`on<Prop>Changed(self, value)`** if the element table has that handler (for example
`onCheckedChanged`, `onCurrentIndexChanged`, `onOpenChanged`), besides the element's own signals. For
`TextField.text` and `ColorPicker.color` the generated name is the declared signal (`onTextChanged`,
`onColorChanged`): it runs once per edit.

A two-way prop is written back the way it was given ([property values](lua-api.md#property-values)): a plain value
is replaced in the element table, a `bind(...)` writes its source, and a function binding is left alone (it owns
the value, so the element's change only lasts until the next frame's sync).

## Positional strings

These elements take a positional string as their default property, `text` unless the table says otherwise:
`Button { "OK" }` is `Button { text = "OK" }`, and `Button "OK"` works too. An explicit value of that prop wins.

| Element | The positional string is |
|---|---|
| `Text` | the text |
| `Icon` | the `icon` (the glyph's name) |
| `Image` | the `source` (`Image { "logo.png" }`) |
| `Link` | the label, and the URL unless `url` is set |
| `Divider` | the label |
| `Section` | the `title` |
| `TreeNode` | the label |
| `NavigationItem` | the label |
| `MenuItem` | the label |
| `Button` | the label |
| `IconButton` | the `icon` |
| `Checkbox`, `Switch`, `RadioButton` | the label |
| `Chip` | the label |
| `ListItem` | the headline |
| `Tab` | the `title` (`Tab { "Music", icon = "music_note", ... }`) |
| `Shortcut` | its key chord (`keys`, not a text): `Shortcut { "Ctrl+S", onActivated = save }`, or a list of them: `Shortcut { { "UpArrow", "K" }, onActivated = up }` |

Labels and titles are shown as written: a `##` in one is text (`Button { "Issue ##42" }` shows `Issue ##42`), not
ImGui's hidden-ID marker. That holds for every element with a label or title (`Button`, `Checkbox`, `Switch`,
`RadioButton`, `RadioGroup`'s options, `Chip`, `Link`, `Divider`, `Menu`, `Dialog`, `Window`, ...).

Other elements ignore a positional string. Elements in the array part are always children. A first value that is a
table but not an element (a plain list) is the default property's value instead, as a `Shortcut`'s list of chords; for
a property that takes no table it is reported (`Text { { "a" } }`: a text is expected). A `nil` among them (`cond
and X {} or nil`, a variable not set yet) is skipped, and the children after it render in their places: the children
run to the largest positive index, not to the border `#t` gives (which Lua 5.5 may put at the first hole). A table
with more holes past its array part than children + 16 (`t[1000000] = X {}`) ends at that border instead.

## Choosing by value

`ComboBox`, `SegmentedButton` and `RadioGroup` show a list of `options` and select the one whose value is `value`.

```lua
local s = state { size = "Medium", sort = "name" }
ComboBox { label = "Size", options = { "Small", "Medium", "Large" }, value = bind(s, "size") }
SegmentedButton {
    options = { { "Name", value = "name", icon = "sort" }, { "Date", value = "date" } },
    value = bind(s, "sort"),
    onValueChanged = function(self, sort) refresh(sort) end,
}
```

- **An option** is a string, which is both its text and its value, or a table: the text first, then an optional
  `value` and an optional `icon` (`{ "Name", value = "name", icon = "sort" }`). Without `value`, the text is the
  value.
- **A value** is a string, a number or a boolean, and keeps its Lua type: a pick writes back exactly what the option
  holds, so an integer stays an integer and a float stays a float. Values compare as in Lua: `2` and `2.0` are the
  same value, `2` and `"2"` are not.
- **`value` is two-way.** A pick writes it (a `bind()` writes its source) and then calls `onValueChanged(self, value)`.
  Without a `value` prop the control works on its own: it starts with nothing selected and shows what the user picks.
- **Nothing selected.** With `value = nil`, or a value no option has, nothing is selected: a `ComboBox` shows its
  empty field, a `SegmentedButton` no selected segment, a `RadioGroup` no selected button. Nothing is written back
  and no handler runs until the user picks.
- **Two options with the same value:** the first one is the selected one, and a pick of the other changes nothing.
- **`options` changes** (a new list, a list edited in place, a binding that returns another list): the selection
  follows `value`, wherever its option now is.
- **A malformed option** (no text first, a `value` that isn't a string, number or boolean, an `icon` that isn't a
  string) or such a `value` is reported in the error overlay with its place, for example
  `ComboBox.options[2][1]: the option's text (a string) expected, got nil`. The control keeps its last good options.
- **A translated app** gives each option an explicit `value`: the text changes with the language, the value doesn't,
  so the state and the saved settings stay valid (`{ tr("Small"), value = "small" }`).

---

## Windows and overlays

### ApplicationWindow

The root element. It fills the native window, with no decoration, and stacks its children. Non-visual.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `title` | string | — | Native window title, applied every frame while the prop exists (so it can be a binding). Without it, the host's configured title, `"imlui"` by default. The one way to set the title: a root that isn't an `ApplicationWindow` shows the configured one. |
| `width`, `height` | number | — | *Raw, read by the engine.* Native window size in dp at 100 % zoom (times the monitor content scale), applied at load when both are `> 0`. On hot reload it's applied again only if it changed. While the app runs, [`window.width`/`height`](lua-api.md#the-window) read and change the size. |
| `padding` | number | `24` | Content padding. |
| `color` | color | — | Background. Unset: the theme's window background (`surface`). |
| `scrollable` | bool | `true` | `false`: the window doesn't scroll, neither by a scrollbar nor by the wheel (content taller than it is cut off at its bottom). The scroll views inside it still scroll. |
| `scrollbars` | `"bars"`, `"overlay"` or `"none"` | `"bars"` | How the window shows that its content scrolls, as a [ScrollView](#scrollview)'s `scrollbars`, and the default for every ScrollView, ListView and navigation region inside it that has none of its own. A phone's look on phones only: `scrollbars = byPlatform { mobile = "overlay", default = "bars" }` ([Platform](lua-api.md#platform)). |
| `safeArea` | bool | `true` | `true`: the content is laid out inside the [safe area](#the-safe-area), clear of a phone's status bar, navigation or gesture bar and display cutout, while the background (`color`) still fills the whole window, under the bars. `false`: the content covers the whole window too, for an app that draws under the bars itself ([`safeArea()`](lua-api.md#window-size-and-adaptive-layouts) gives the insets). On a desktop the safe area is the whole window: no difference. |
| `imageCacheBudget` | integer | — | Bytes of decoded image pixels (4 per pixel) the image cache keeps; `0`: no limit, a negative value reads as `0`. Applied every frame while the prop exists (so it can be a binding); without it the cache keeps its default, 64 MiB (the process pays about twice the pixels with Direct3D 12: [Architecture](architecture.md#images)). Over the budget, the images drawn least recently are evicted after a frame (never one drawn in that frame or the one before) and decoded again when next drawn. |
| `imageCacheIdleSeconds` | number | — | Seconds an image may go undrawn before the image cache releases it (its texture and its memory), within the budget too; `0`: never, a negative value reads as `0`. Applied every frame while the prop exists; without it the cache keeps its default, 30 s. Also while the app is idle (rendering no frames): the engine wakes once per batch of images to release (a quarter of the idle time apart at the closest). An image drawn in the last two frames (on screen) is never released; a released one is decoded again when next drawn. |
| `imageAtlas` | bool | `true` | `true`: images smaller than 128 x 128 pixels share textures, atlas pages of 512 x 512, once 16 of them are loaded at the same time (fewer cost less as textures of their own). A texture costs at least 64 KiB with Direct3D 12, so an app with hundreds of icons saves most of their GPU memory ([Architecture](architecture.md#images)). `false`: every image has a texture of its own; images already in a page stay there until they are released. Applied every frame while the prop exists. Images draw the same either way. |
| `menuBar` | element | — | *Raw.* A [`MenuBar`](#menubar-menu-menuitem) at the top. |
| `icon` | string \| `false` | imlui's icon | *Raw, read by the engine* when the script loads (and on every reload, also when the file changes). The native window's icon (title bar, task bar, Alt+Tab): a PNG or JPEG resource name, `"app:/icon.png"` or relative to the folder of the entry script. A square image with a transparent background, 256 x 256 pixels, scales best; the OS scales it to each size it shows. Unset: imlui's own, `imlui:/icon/icon.png`. `false`: imlui sets none (the OS default; on Windows the executable's icon). The executable's own icon, which Explorer and a pinned task bar button show, is a build setting: [`imlui_set_app_icon`](getting-started.md#1-adding-imlui-to-your-project). An icon already set stays when a reload asks for none. Android has no window icon (the launcher shows the app's, [`imlui_add_app`](getting-started.md#android)'s): the prop sets only the notifications' icon there. Nor has a browser's tab: it shows the page's icon (`index.html`'s, the web build's), and the prop sets none. A missing or undecodable file is reported like a script error. |
| `viewports` | bool | `false` | *Raw, read by the engine* when the script loads (and on every reload). `true`: a [`Window`](#window) dragged out of the app window becomes an OS window of its own (ImGui's multi-viewports) and merges back when dropped inside it; its menus and popups stay on its monitor. Windows, macOS and Linux on X11 only: elsewhere (Wayland, the web) it does nothing and windows stay inside the app window. |
| `docking` | bool | `false` | *Raw, read by the engine* when the script loads (and on every reload). `true`: [`Window`](#window)s dock, into a [`DockSpace`](#dockspace) or onto each other (dragged by the title bar onto another window, which shows where it can go: a tab, or a side). A `DockSpace` needs it. The app window itself never docks. Needs the `docking` [feature](getting-started.md#optional-features) (`FEATURES docking`): without it `true` is an error naming the feature, and docking stays off. |
| `maximized` | bool | `false` | *Raw, read by the engine* when the window first shows: `true` opens it maximized, from its `width` x `height` (what a restore returns to). A reload doesn't apply it again (the user may have changed the window since). To reopen the window as the user left it, use `persist`. |
| `fullscreen` | bool | `false` | *Raw, read by the engine* when the window first shows: `true` opens it fullscreen (filling its monitor, no mode change; leaving fullscreen returns to `maximized` or `width` x `height`). A reload doesn't apply it again. [`window.fullscreen`](lua-api.md#the-window) changes it while the app runs. |
| `persist` | bool | `false` | *Raw, read by the engine.* `true`: the window opens as the user left it the last time: its normal size (the one a restore returns to, [`window.normalWidth`, `window.normalHeight`](lua-api.md#the-window)), maximized or not, fullscreen or not, and the [zoom](lua-api.md#scaling-and-zoom). `width`, `height`, `maximized` and `fullscreen` are then the first run's. Applied when the script first loads, before the window shows, so it doesn't jump; a reload doesn't apply it again, and the saved zoom wins over a `window.zoom` the script's top level wrote. A saved size that makes no sense (zero, negative, not a number, past 100000 dp) is ignored, and one larger than the monitor is shrunk to its work area, as `width`/`height` are. The position isn't kept: the window opens centered, as without `persist` (a monitor that is gone would leave it off-screen). Saved in the file `imlui-window.lua` of the app's [storage](lua-api.md#storage) folder, 1 second after the window was last changed (a drag, a maximize, a zoom), at quit and when the app goes to the background; only when it changed, and never while minimized. Needs the app's name ([`ui.app`](lua-api.md#storage) or `app`): without it, an error. In a terminal it does nothing (the terminal's size and zoom aren't the app's). In a [UI test](ui-tests.md) there is no window: it does nothing. |
| `titleBar` | bool | `true` | *Raw, read by the engine* when the script first loads, before the window opens (a reload that changes it applies at the next start, and says so in the log). `false`: the OS window has no system title bar or frame, and the app draws its own: a [`TitleBar`](#titlebar), or any elements with [`windowDrag = true`](#common-props). The window still moves from those drag areas, maximizes or restores on a double click there, snaps (Aero snap: dragged to a screen edge or corner, Win+arrows), minimizes and maximizes from the task bar, and resizes from a 6dp band along its edges (not while maximized); on Windows 11 it keeps the frame's shadow and rounded corners. The caption buttons are the `TitleBar`'s, or the script's own through the [`window`](lua-api.md#window-controls) object: `window:minimize()`, `window.maximized = not window.maximized`, `window:close()`. Both renderers. Windows only is tested; on macOS and Linux SDL makes the window borderless with the same hit test, untested. |
| `renderer` | `"auto"` \| `"opengl"` \| `"gpu"` \| `"direct3d12"` \| `"vulkan"` \| `"metal"` | `"auto"` | *Raw, read by the engine* when the script first loads, before the window opens (a reload that changes it applies at the next start, and says so in the log). What the window renders with: `"opengl"`, OpenGL 3.3 core; `"gpu"`, [SDL_GPU](https://wiki.libsdl.org/SDL3/CategoryGPU) with the platform's driver (Direct3D 12 on Windows, Metal on Apple, Vulkan elsewhere); or one SDL_GPU driver by name. `"auto"` is `"direct3d12"` on Windows (memory that stays flat through resizes and long runs, and little CPU while something animates, for a slightly higher start and about 0.05 s more to open than `"opengl"`, 0.2 s on Windows 10; see [Architecture](architecture.md#renderers)), `"vulkan"` on Android, and `"opengl"` elsewhere, until SDL_GPU is checked there. Both draw the same pixels (an 8-bit, non-sRGB swapchain, as OpenGL's framebuffer). When the renderer asked for can't start (no such driver, a GPU SDL_GPU can't drive, no OpenGL 3.3), the window falls back to the other one and logs a warning; [`renderer()`](lua-api.md#misc) tells the app which one runs. The environment variable `IMLUI_RENDERER` (same names) overrides it, for tests and for a machine whose driver misbehaves. An unknown name is reported like a script error. |
| `app` | string | — | *Raw, read when the window is made* (by the constructor). A shorthand for [`ui.app { org, app }`](lua-api.md#storage), which names the app from the script's first line; given both, they must agree (a mismatch is an error here). The app's name, which names its [storage](lua-api.md#storage) folder: the per-user folder the OS gives the app, `%APPDATA%\org\app` on Windows, `~/Library/Application Support/org/app` on macOS, `~/.local/share/org/app` elsewhere (created on first use). A plain folder name (no `/`, `\`, `:`, `..`, ...); a bad one is an error at the constructor. `ui.storage` works from the moment the window is made: in handlers, components, bindings, not in code that runs before (a script's top level above `return ApplicationWindow { ... }`, its children's tables): use `ui.app` for that. Without either, `ui.storage` and `DockSpace { persist }` report that it's missing. |
| `org` | string | — | *Raw, read when the window is made.* The organisation the storage folder is under (optional, needs `app`): `org\app`. Without it, the folder is `app` alone. |
| `spacing`, `align` | | | See [stacking containers](#stacking-containers) (`spacing` is *raw*). |

#### The safe area

On a phone the app window is edge to edge: it covers the whole screen, under the status bar, the navigation or gesture
bar and a camera cutout. The **safe area** is the part of the window none of them covers; the platform reports it (SDL's
`SDL_GetWindowSafeArea`: on Android the system bars' and the cutout's insets; in a browser CSS's `safe-area-inset-*`) and it changes as the bars do (three
buttons or gestures, a rotation). On a desktop it is the whole window, and nothing below changes anything there.

- The `ApplicationWindow` lays its content out inside the safe area and paints its background under the bars
  (`safeArea = false`: the content goes under them too).
- A [`NavigationBar`](#navigationbar) along the safe area's bottom edge owns the bottom inset, as on Android and iOS:
  its background goes on under the gesture or navigation bar (and the side insets it touches, in landscape), while its
  destinations stay above it. A [`TopAppBar`](#topappbar) along the top edge does the same under the status bar, and a
  [`NavigationRail`](#navigationrail) along the left edge under a cutout or a system bar there (in landscape), and under
  the top and bottom insets it touches. A bar that isn't along that edge (padding between) keeps its background to
  itself. A [`NavigationSuite`](#navigationsuite) gets all of it right in each of its layouts.
- The overlays keep to the safe area: [dialogs](#dialog) center in it, menus, flyouts, pickers and tooltips stay inside
  it, a [`ModalNavigationDrawer`](#modalnavigationdrawer)'s sheet reaches under the bars but its items stay inside, and
  the [snackbar](#snackbar) sits above its bottom edge, and above a bottom `NavigationBar`, never over it.
- In fullscreen the bars are hidden and only the cutout is left of the insets, on one side in landscape. The display's
  round corners are in no inset: keep what lies along the edges there, a player's controls for one, about 16dp away
  from them.
- [`safeArea()`](lua-api.md#window-size-and-adaptive-layouts) returns the insets in dp (`{ top, right, bottom, left }`),
  and UI tests set them with [`native.injectSafeArea`](lua-api.md#native) to lay an app out as a phone would.

The app's activity decides whether the window is edge to edge on Android (imlui's `ImluiActivity` makes it so, see
[Getting started](getting-started.md#android)): one that isn't gets no insets, and nothing changes.

#### The on-screen keyboard

While a phone's on-screen keyboard is up, the content lays out in what it leaves: the bottom of the safe area is the
keyboard's top edge (or the bars', where they reach higher), so the `ApplicationWindow`'s content, a `ScrollView` that
fills it, the dialogs and the snackbars all end above the keyboard, as Android's `adjustResize` would have them; the
window itself doesn't pan.

A bottom navigation bar doesn't ride up on the keyboard: the keyboard slides **over** it, as over a Compose
`Scaffold`'s bottom bar or an iOS tab bar. A [`NavigationBar`](#navigationbar) along the safe area's bottom (and a
[`NavigationSuite`](#navigationsuite)'s bar) stays where it is and shows only what the keyboard leaves of it, from its
top (`max(0, 80dp - overlap)`, the overlap being how far the keyboard reaches above the safe area's bottom); it is laid
out at that height, its destinations keep their place and its background doesn't go on under the keyboard. So while
the keyboard slides up it covers the bar first, and only then does the content above move; once it is up the bar is
gone and the content ends at the keyboard's top. A snackbar sits above what shows of the bar, and above the keyboard
once the bar is covered. When the keyboard goes down the bar comes back. A bar that isn't along the safe area's bottom
(one inside a page, say) keeps its height, and anything else at the bottom of the content (a `Row` of buttons below a
`ScrollView` that fills) still ends above the keyboard. The field being typed in is then scrolled into view above the keyboard, the
whole field with a 16dp margin (just the caret's line when the field is taller than the room): its `ScrollView`, and
the views around it, scroll when the field is tapped, when the keyboard comes up, slides or changes height, and as
the text is typed, not otherwise (a user may scroll it away meanwhile). The keyboard sliding in moves the content
with it, frame by frame.

- A field's [keyboard props](#textfield--textarea) (`inputType`, `capitalize`, `autocorrect`, `imeAction`) pick the
  keyboard; a [`SpinBox`](#spinbox) brings up a number pad by itself.
- When the system hides the keyboard (Back, the keyboard's own hide key) the field stops being edited (its text
  stays), and a tap on it brings the keyboard back. A tap on a field still being edited shows a hidden keyboard again.
  A rotation keeps the field edited and its keyboard up.
- [`keyboardInset()`](lua-api.md#window-size-and-adaptive-layouts) returns how high the keyboard reaches (dp, 0 while
  it is down), and UI tests bring one up with [`native.injectKeyboard`](lua-api.md#native). `safeArea()` leaves the
  keyboard out.

On a desktop there is none, and nothing of this applies.

### Window

A floating ImGui window in the design's colors (Material: `surfaceContainerLow`, an `outlineVariant` border). It
stacks its children. Non-visual. Each `Window` element is its own ImGui window, which keeps its position and size
when the title changes.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `title` | string | `"Window"` | Title bar text. |
| `open` | bool | `true` | **two-way**, in the same three forms as a [ModalNavigationDrawer](#modalnavigationdrawer)'s `open` (a plain value, `bind(...)`, or a function binding the window hides under until it has returned `false` and then `true` again). `false` hides the window. When the prop is present the window has a close button, which closes it (`onOpenChanged(self, false)`, also under a function binding). |
| `x`, `y` | number | `60`, `60` | Position from the app window's top-left corner, applied when the window first appears. Negative values or values past the app window's size place it outside, where it shows only with the root's `viewports = true`. |
| `width`, `height` | number | `0` | Size, applied when the window first appears (if either is `> 0`). With `autoResize`, the minimum size. |
| `autoResize` | bool | — | Fits the window to its content, every frame: it grows and shrinks back with it. Unset: `true` when neither `width` nor `height` is set. Inside, a fill (`width = "fill"`, a `TextField`, a `Divider`, ...) is `width` wide less the padding, or 240dp when `width` is unset, never the window's current width (which follows the content); text wraps where the window would reach the app window's right edge (a window dragged out of it: its monitor's). |
| `titleBar`, `resizable`, `movable` | bool | `true` | Window chrome. |
| `dock` | string | — | Docks the window into a [`DockSpace`](#dockspace): its `name` (the central area) or an area of its `layout`. It docks on the first frame the area is rendered, and again when the layout is built again (`resetLayout()`, a reload); in between the user may undock it, or dock it elsewhere. Changing `dock` docks it anew. While the area isn't rendered the window floats (a name no DockSpace renders is logged as a warning); a window already docked in a DockSpace that isn't rendered (hidden, culled) stays docked, hidden with it, and comes back with it. Setting `dock` to `nil` and back docks it anew too. The window must render **after** its DockSpace (later in the tree): ImGui undocks a window submitted before its dock space, so that is reported as an error. A layout that names the window by its `layoutName` or `title` (a [saved one](#saving-the-arrangement), or an area's `windows`) places it there instead, once per build. Needs the `docking` [feature](getting-started.md#optional-features): without it `dock` is warned about once and the window floats. |
| `layoutName` | string | — | What a [saved dock layout](#saving-the-arrangement) names the window by: a stable identity, kept when the `title` changes (a document name, a dirty marker, a translation), which also tells apart windows with the same title. Unset: the `title`. App-wide: a second window shown with the same `layoutName` is reported. A closed window keeps its place in saved layouts until another one shows with its `layoutName`. |
| `dockable` | bool | `true` | The user can dock the window (needs the root's `docking = true`). |
| `menuBar` | element | — | *Raw.* A [`MenuBar`](#menubar-menu-menuitem). |
| `spacing`, `align` | | | See [stacking containers](#stacking-containers) (`spacing` is *raw*). |

A docked window takes its dock area's size: `x`, `y`, `width`, `height` and `autoResize` apply only while it floats,
and inside a docked window a fill takes the area's width.

**Two-way:** `open`. A close by the close button emits `onOpenChanged(self, false)`, under a function binding too
(which isn't written).

### DockSpace

An area that [`Window`](#window)s dock into: dragged onto it by the title bar, a window docks as a tab or beside
another, splitting the area; the splitters between areas move. `Window { dock = ... }` docks one from the start. Needs
`ApplicationWindow { docking = true }` (without it, it's reported and takes its size empty). Visual: it fills the
available width and the remaining height, so in an `ApplicationWindow { padding = 0 }` it's the whole window.

Part of the `docking` [feature](getting-started.md#optional-features): a program has it when its build names
`FEATURES docking`; elsewhere `DockSpace` raises "the docking feature isn't linked", `ApplicationWindow { docking =
true }` is an error naming the feature (docking stays off) and a `Window`'s `dock` is warned about once. Each skin draws
the dock areas with its dock look (Material's, Fluent's, or the neutral one for a skin without; [Feature
looks](extending.md#feature-looks)). ImGui's own docking code is in every program; the feature is imlui's part.

```lua
return ApplicationWindow {
    docking = true, padding = 0, scrollable = false,
    menuBar = MenuBar { Menu { title = "View", MenuItem { text = "Reset layout", onClicked = function() ds:resetLayout() end } } },
    DockSpace {
        id = "ds", name = "editor",
        -- the scene tree on the left (25%), the rest split: the console below (30%), the central area above
        layout = { split = "left", ratio = 0.25, "scene", { split = "down", ratio = 0.3, "console", "editor.view" } },
    },
    Window { title = "Scene", dock = "scene", TreeNode { text = "Root" } },
    Window { title = "Console", dock = "console", Text { text = "ready" } },
    Window { title = "Viewport", dock = "editor.view", Canvas { height = "fill" } },
    Window { title = "Properties", dock = "editor" }, -- the central area
}
```

| Prop | Type | Default | Notes |
|---|---|---|---|
| `name` | string | `"dockspace"` | What `Window { dock }` names for the central area. App-wide, like the area names: two DockSpaces can't share a name, nor an area name, and an area name can't be used twice in one layout (reported: the first stays, the second DockSpace shows nothing, the second area has no name). |
| `layout` | string \| table | — | *Raw.* The initial layout: an area name, or `{ split = "left"\|"right"\|"up"\|"down", ratio = 0.5, first, second }`, which splits the area in two, `first` on the `split` side taking `ratio` of it, `second` the rest; each an area name, another split, or `nil` (an area without a name). An area may also be a table, `{ area = "name", windows = { "Name", ... }, selected = "Name" }` (each field optional): the `Window`s with those names (`layoutName`, else `title`) dock there as tabs, in that order, the `selected` one in front; and the root may have `floating = { "Name", ... }`, windows left floating. Built on the first frame the DockSpace renders (so again after a reload, which makes new elements) and by `resetLayout()`. A bad `split` or `ratio` (not between 0 and 1), or a bad area field, is reported; a `windows` or `floating` list runs to its largest index, so a `nil` in it is reported and the names after it kept. A layout nested deeper than 32 splits (one that contains itself) or of more than 1024 areas and splits is reported and left out: one area without a name. |
| `resizable` | bool | `true` | The splitters move. One beside split areas too small to show stays until they have room. |
| `splittable` | bool | `true` | A window can be docked beside another (splitting the area), not only as a tab. |
| `autoHideTabBar` | bool | `false` | An area holding one window shows no tab bar. |
| `persist` | string | — | A [`ui.storage`](lua-api.md#storage) name (`"layout.lua"`): the arrangement is kept there between runs. See [Saving the arrangement](#saving-the-arrangement). Needs `ApplicationWindow { app }` (reported otherwise). |
| `width`, `height` | size | fill | *Raw.* See [sizes](#sizes); unset, the available width and the remaining height. |

**Methods:**

- `resetLayout()`: builds `layout` again on the next frame (reading it then, so a changed layout applies),
  undocking every window (closed ones too), then docks the `Window`s that name an area of it again. With `persist`, it also deletes the
  saved arrangement, so the reset holds at the next start.
- `saveLayout() -> table`: the current arrangement, in `layout`'s form (see [below](#saving-the-arrangement)); `nil`
  before the DockSpace first rendered.
- `saveLayoutText() -> string`: the same as text, a Lua table constructor, to store.
- `loadLayout(layout) -> ok, why`: builds `layout` (a table, or the text of `saveLayoutText()`) on the next frame
  instead of the `layout` prop: `true`. A malformed one changes nothing and returns `false` and why (the errors,
  each naming where, joined by `"; "`: `loadLayout: malformed layout text`), **without reporting it**: a stored
  layout that no longer reads (an older version's, a damaged file) is the app's to handle, so a quiet check leaves no
  error overlay, and an `IMLUI_EXIT_AFTER_FRAMES` run doesn't fail over it. The `layout` prop is the app's own code:
  its errors are reported.

**Methods for the keyboard**, to call from a [`Shortcut`](#shortcut): imlui binds no keys to
them ([an example](terminal.md#docking)). Each works on the area that has the keyboard focus, or had it last, and
returns whether it did anything.

- `focusArea(to) -> bool`: the focus goes to the area on that side (`"left"`, `"right"`, `"up"`, `"down"`), or to the
  `"next"` or `"previous"` one, round the end: to the control that had it there, or the first. With the focus outside
  the DockSpace it goes to the area that had it last, whatever `to` is.
- `selectTab(to) -> bool`: shows the `"next"` or `"previous"` tab, round the end, and focuses its window.
- `moveWindow(side) -> bool`: moves the window the area shows. Out of an area with other tabs, it gets an area of its
  own on `side` of it (unless `splittable = false`); alone in its area, it becomes a tab of the area on that side. So
  the same key twice takes a tab to the area beside its own.
- `resizeArea(side, by) -> bool`: moves the area's border on `side` outwards by `by` (dp, 16); where that is the
  DockSpace's edge, the opposite border the same way. `false` at an area's smallest size, with `resizable = false`,
  and for a `by` that isn't a number (`0/0`).

**Signals:** `onLayoutChanged(self, layout)`: the user changed the arrangement (moved a splitter, docked, undocked or
moved a window, selected a tab); `layout` is `saveLayout()`'s. Told once the mouse button is up (at the end of a
drag, not during it), and not for a build (the first frame, `resetLayout()`, `loadLayout()`) nor for a resize of the
DockSpace (the ratios follow its size). Nor for what the script does to the `Window`s: one it adds, drops (from a
`Repeater`'s model, say), opens or closes through `open`, renames, or docks elsewhere through `dock` changes what
`saveLayout()` gives, but isn't told; a window the user closes with its close button is.

#### Saving the arrangement

imlui keeps no `imgui.ini`: each start builds `layout`, and what the user arranged is lost unless the app saves it.
`saveLayout()` describes the arrangement in `layout`'s form, with the windows in it: the splits and their ratios,
each area's name (where the build named it), its `Window`s by name (each window's `layoutName`, else its `title`)
in tab order and the selected one, and at the root the `floating` windows whose `dock` names this DockSpace or one of its areas.
An area without a name, and with no window left that could open in it, isn't in it (but the central one).
An area's name stays with its windows: when another is docked beside them, and when an area next to theirs is emptied
(whose name is the central area's from then on).

```lua
{ split = "left", ratio = 0.25,
  { area = "scene", windows = { "Scene", "Console" }, selected = "Scene" },
  { area = "editor.view", windows = { "Viewport", "Properties" }, selected = "Viewport" },
  floating = { "Log" } }
```

`loadLayout()` builds it again and docks each window it names where it says (a placement by name wins over the
window's `dock`). It degrades gracefully when the app changed since the save:

- a window it names that doesn't exist (any more), or is closed, is ignored; until a window with that name shows,
  `saveLayout()` keeps it where the loaded layout has it (a closed window opens there, also in a later run);
- a window it doesn't name docks at its `dock`, as with the `layout` prop;
- an area name of the `layout` prop it lacks (the user emptied that area, which ImGui merges away, or the app added
  it since) is the central area, so a window docking there doesn't float.

The simplest way to keep it between runs is `persist`, a name in the app's [storage](lua-api.md#storage):

```lua
local ds = DockSpace { name = "editor", layout = defaultLayout, persist = "layout.lua" }
local function resetLayout() ds:resetLayout() end -- also forgets the saved one
return ApplicationWindow { app = "MyEditor", docking = true, padding = 0, scrollable = false, ds, --[[ the Windows ]] }
```

- The first time the DockSpace is built (each start, and after a hot reload), the saved arrangement is loaded instead
  of `layout`, when there is one (a `loadLayout()` before the first frame wins over it).
- Every change the user makes (when `onLayoutChanged` is told, just before it) is saved, and so is a layout the
  script loads with `loadLayout()`, once it is built. The file is replaced atomically. `Window`s the script adds, drops
  or docks elsewhere write nothing by themselves; the user's next change saves the whole arrangement, them included.
- `resetLayout()` deletes it, so the next start builds `layout` too, until the user changes the arrangement again.
- When the app goes to the background (a phone, where the OS may then kill it without a quit), what waited for a later
  frame is saved at once: a loaded layout not settled yet, a deletion `resetLayout()` asked for, a change the user is
  still dragging ([`onBackground`](lua-api.md#onbackgroundfn-onforegroundfn-onlowmemoryfn---stop)).
- The saved file is the app's own, not the script: one that can't be read or is malformed (an older version's, cut
  short, edited by hand) is a logged warning, and `layout` is built; never the error overlay. A failed save is
  logged too. A `persist` name storage refuses, or a missing `ApplicationWindow { app }`, is reported (once).

To keep it elsewhere, or to choose when, do it by hand with `saveLayoutText()`, `onLayoutChanged` and
`loadLayout()`, here through [`ui.storage`](lua-api.md#storage) as well:

```lua
local ds = DockSpace {
    name = "editor", layout = defaultLayout,
    onLayoutChanged = function(self) ui.storage.write("layout.lua", self:saveLayoutText()) end,
}
local root = ApplicationWindow { app = "MyEditor", docking = true, padding = 0, scrollable = false, ds, --[[ ... ]] }
-- After the window named the app, before the first frame: built instead of `layout`.
local saved = ui.storage.read("layout.lua")
if saved then
    local ok, why = ds:loadLayout(saved)
    if not ok then log.warn("ignoring the saved layout: %s", why) end -- `layout` is built instead
end
return root
```

A window's name in a layout is its `layoutName`, else its `title`; both are plain strings in `windows`, `selected`
and `floating`. Give a window a `layoutName` when its title changes (a document's name, a dirty marker, a translation)
or isn't unique: the place is kept by the `layoutName`, and two windows with the same title but different
`layoutName`s get places of their own. Without one, two windows with the same title share a place, and a window
whose title changed since the save docks at its `dock`. A `layoutName` is app-wide: a second window with the same one
is reported (and isn't saved). The text form is read without running Lua (only literals: tables, strings,
numbers, booleans, `nil`, and comments); an area name alone is not text (`loadLayout("scene")` returns `false`).

- Windows docked in a DockSpace show only while it renders: a hidden DockSpace (`visible = false`, another page) hides
  them; they come back with it.
- The arrangement isn't saved between runs by itself (imlui keeps no `imgui.ini`): each start builds `layout`, unless
  the DockSpace has `persist` or the app [saves it](#saving-the-arrangement) and loads it again.
- Look: the skin's dock look ([Theming](theming.md#docking), `docking::DockLook`). Under Material each area is a rounded pane
  (`surfaceContainerLow`, a window's color, 12dp corners) on the app's background, the panes `spacing` (8dp) apart
  with nothing in the gaps; a hovered or dragged splitter shows a short `primary` pill in its gap. An area's tab bar
  lies at the top of its pane: Material 3 secondary tabs (labels in Title Small, `onSurface` selected and
  `onSurfaceVariant` not, state layers, a 2dp `primary` line under the selected tab) over a 1dp `outlineVariant`
  divider. A closable window's tab has its own close button (no close-all button, no window-menu button). A single
  window's area with `autoHideTabBar` is the pane alone. A floating group of docked windows is a pane group of its own,
  with a floating window's outline (Fluent: its shadow). The drop preview is `primary` at 30 %.

### Dialog

A modal dialog, centered over a scrim, with a title (Material: `extraLarge` corners, `headlineSmall`). Escape
closes it, and so does [Back](lua-api.md#onbackfn---stop) (Android's Back button or gesture; first it stops a text
field in the dialog being typed in). It stacks its children. Non-visual. A dialog may open another one from its content: the nested dialog
shows above it, and Escape or Back closes the top-most dialog (or a menu opened from it) first. Sibling dialogs (not
nested in one another) show one at a time: one whose `open` turns true while another is shown waits, still
`open`, and shows the frame after the other closes. Under `design = "fluent"` a dialog that closes (Escape, or
`open` set to `false`) fades and shrinks out over 250ms, with its backdrop, as Fluent UI React v9's does: `open` is
`false` and `onOpenChanged` has run from the start of it, its content still renders meanwhile but takes no input, and a
dialog opened again on the way out comes back from where it was. Under Material it closes at once.

The dialog is at most 90% of the work area tall (the safe area, above the on-screen keyboard while it is up). Content
taller than that scrolls between the title (and hero icon), which stay at the top, and the `actions`, which stay at the
bottom, as Material 3's and Fluent 2's dialogs do: by a touch drag, with a fling and the design's overscroll (Material
stretches, Fluent bounces) as in a [ScrollView](#scrollview), and by the mouse wheel. It shows the app's scrollbars
(the [ApplicationWindow](#applicationwindow)'s `scrollbars`: ImGui's scrollbar at the dialog's right edge, or the
overlay thumb on a phone; in the [terminal](terminal.md)'s box, the column inside its right border). Under Material a 1dp `outlineVariant` divider runs across the dialog under the title while
the content is scrolled down, and over the actions while there is more below; Fluent (v9's DialogBody) draws none.
Content that fits renders as before, and the dialog fits it exactly; it scrolls from the frame after it no longer fits
(a row added, the keyboard came up) and stops once it fits again. A text field being edited stays edited when the
content starts to scroll, and is scrolled into view above the keyboard.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `open` | bool | `false` | **two-way**, in the same three forms as a [ModalNavigationDrawer](#modalnavigationdrawer)'s `open` (a plain value, `bind(...)`, or a function binding the dialog stays closed under until it has returned `false` and then `true` again). Shows the dialog. Closing it (Escape, Back) writes `false` to a plain value or a `bind(...)`. |
| `title` | string | `""` | Headline. |
| `icon` | icon | `""` | Hero icon above the title, which is then centered. |
| `actions` | list | — | *Raw.* The action buttons, a list of elements (`actions = { Button { ... }, Button { ... } }`; a `Repeater` or `If` among them is spliced in): a row at the bottom, below the content, laid out per the design: Material 3's 24dp below the content and 8dp apart, Fluent 2's (v9's DialogActions) 8dp and 8dp. The row ends at the content's right edge (the dialog is at least as wide as its actions), or starts at its left edge (`actionsPosition`). Actions that fill (`Spacer { width = "fill" }`, `width = "fill"`) share the width the others leave, as in a [Row](#row): `{ Button { "Help" }, Spacer { width = "fill" }, Button { "OK" } }` is a start group and an end group. The elements are the dialog's children (`self.parent`). An element given alone instead of a list is reported. |
| `actionsPosition` | `"end"` \| `"start"` | `"end"` | Where the `actions` sit when none of them fills (v9's DialogActions `position`). |
| `width` | size | — | *Raw.* A fixed width. Unset: 280–560dp, fitting the content: the dialog grows with its widest child and shrinks back with it, and wrapping text wraps at 560dp. A fill inside (`width = "fill"`, a `TextField`, a `Divider`, ...) is as wide as the minimum (232dp, inside the 24dp padding) or the title, whichever is wider, never the dialog's current width; `align` places the children in the widest of them. |
| `spacing`, `align` | | | See [stacking containers](#stacking-containers) (`spacing` is *raw*). |

**Two-way:** `open`. A close (Escape, Back) emits `onOpenChanged(self, false)`, under a function binding too (which
isn't written).

```lua
local s = state { confirm = false }
Button { "Delete", onClicked = function() s.confirm = true end }
Dialog { title = "Delete file?", icon = "delete", open = bind(s, "confirm"),
    Text { "This can't be undone.", wrap = true },
    actions = {
        Button { "Cancel", variant = "text", onClicked = function() s.confirm = false end },
        Button { "Delete", variant = "text", onClicked = function() remove(); s.confirm = false end },
    },
}
```

v9's `fluid` (an action group that spans the whole body instead of its grid column) has no counterpart: the row
always has the dialog's whole width to itself, and a fill among the actions makes it span that width. v9's narrow
layout (actions stacked and stretched below 480px of viewport) isn't followed either: a `Button` sizes itself, so
the dialog can't stretch it.

### BottomSheet

A modal bottom sheet (the sizes are Material's): a scrim (`scrim` at 32%) over the whole window and a `surfaceContainerLow` sheet
with `extraLarge` (28dp) top corners at elevation 1 that slides up from the bottom edge, a drag handle (32 x 4dp,
`onSurfaceVariant` at 40%) centered in a 48dp strip at its top. It draws above the app content. Its children stack in
a scrolling region with `padding` around them. Non-visual: put it anywhere, for example as a child of the
`ApplicationWindow`.

- **Size.** As tall as its content (measured on the frame before, so a sheet whose content changes height follows a
  frame later), up to 72dp below the top of the [safe area](#the-safe-area); taller content
  scrolls inside it (the wheel, a finger, the scrollbar). At most `maxWidth` wide (Material's 640dp): a narrower
  window (a phone) has it edge to edge, a wider one centered.
- **Safe area and keyboard.** The sheet's background reaches the window's bottom edge, under a phone's navigation
  bar; its content stays above it. While the [on-screen keyboard](#the-on-screen-keyboard) is up the content stays
  above it too: the sheet grows by the keyboard's height (up to its top limit, then the content shrinks and
  scrolls), and the field being typed in scrolls into view.
- **Closing.** A click on the scrim (above or beside the sheet), Escape or [Back](lua-api.md#onbackfn---stop)
  (a menu or popup opened from the sheet takes the key first) closes it, and so does **dragging it down**: a finger
  anywhere on the sheet drags it once its content is scrolled to the top (a drag down first scrolls the content back),
  the mouse (or a pen) by the handle's strip. Let go past half the sheet's height, or moving down faster than
  1000dp/s, it closes, sliding on from where it was let go; else it goes back up. The scrim lightens as it is dragged.
  A sheet opened from another's content shows above it.
- **Keyboard.** When it opens, its first control has the focus. Tab, Shift+Tab and the arrows go through its controls
  alone, scrolling to the one with the focus, and Enter and Space press them; content without a control scrolls with
  the arrows. Closed, it gives the focus back to what had it before, as a `Dialog` or a menu opened from it does.
- **Fluent** (`design = "fluent"`): Fluent 2 web has no bottom sheet, so it is v9's OverlayDrawer at the bottom with
  the grabber of Fluent 2's mobile BottomSheet: the `backgroundOverlay` backdrop, a `neutralBackground1` pane with
  `shadow64` and the overlay radius (`borderRadiusXLarge`, 8dp) on its top corners, a `neutralStroke1` handle; it
  slides as v9's OverlayDrawerMotion (in over 250ms along `curveDecelerateMid`, out along `curveAccelerateMin`).
  The behaviour is the same.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `open` | bool | `false` | **two-way**, in the same three forms as a [ModalNavigationDrawer](#modalnavigationdrawer)'s `open` (a plain value, `bind(...)`, or a function binding the sheet hides under until it has returned `false` and then `true` again). Shown while true. |
| `maxWidth` | number | `640` | The sheet's widest (dp). |
| `padding` | number | `16` | Padding around the content (dp). With the handle, the content starts 48dp below the sheet's top or `padding` below the handle, whichever is lower. |
| `dragHandle` | bool | `true` | Shows the drag handle and its strip; the mouse drags the sheet by the strip. A finger drags the sheet with or without it. |
| `spacing`, `align` | | | See [stacking containers](#stacking-containers) (`spacing` is *raw*). |

**Two-way:** `open`. A close by a drag, the scrim, Escape or Back emits `onOpenChanged(self, false)`, under a function
binding too (which isn't written); the script setting `open = false` emits nothing.

While it shows, [`rectOf`](lua-api.md#element-ids) finds it: the rect of its content region.

```lua
local s = state { details = false }
IconButton { icon = "info_outline", onClicked = function() s.details = true end }
BottomSheet { open = bind(s, "details"), spacing = 8,
    Text { "Details", style = "titleLarge" },
    Text { "Humidity 40%" },
    Button { "Done", onClicked = function() s.details = false end },
}
```

A sheet is meant for phones; on a wide window a [Dialog](#dialog) may suit better. Pick one by size class:
`If { condition = function() return sizeClass() == "compact" end, BottomSheet { ... }, otherwise = Dialog { ... } }`
(both bound to the same state), or a `Responsive`.

### Snackbar

The snackbar: Material 3's snackbar, Fluent 2's Toast under design `"fluent"`. There is one app-wide instance, created
by the prelude and rendered by the engine as an overlay above everything; you show it with
[`ui.snackbar(text, opts)`](lua-api.md#snackbar) and don't normally create one. Non-visual.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Message. Under Fluent the toast's title (Semibold). |
| `body` | string | `""` | More text below the message; empty for none. Under Fluent the toast's body (Regular, 6dp below the title, in its column); Material's snackbar has no title and body, so its lines follow the message's in the same style. |
| `intent` | string | `"info"` | `"info"`, `"success"`, `"warning"` or `"error"`: under Fluent the toast's icon and its color ([Theming](theming.md#the-fluent-design)); under the `terminal` skin the bar at its left, in `primary`, `success`, `warning` or `error`. Material 3's snackbar has no intents and ignores it. |
| `actionText` | string | `""` | Action button label; empty for none. |
| `shownAt` | number | `-1` | Time it was shown (`ui.time()`, seconds); `< 0` hides it. Written back as `-1` once it has faded out; the action and the close icon move it back to start the fade. |
| `duration` | number | `4000` | Visible time in ms, after a 0.18s slide-in and before a 0.15s fade. A value that isn't a finite number >= 0 is reported, and `4000` is used. |
| `closable` | bool | `false` | Shows a close icon. |

The bar is as wide as its content (the message, the action, the close icon and 16dp padding on each side), 344–672dp,
and at most the viewport less 16dp on each side; the action and the close icon sit at its right edge. A message too
long for the widest bar wraps in what the bar leaves it (word by word, and at `\n`); the bar grows from 48dp by 20dp a
line (68dp for two, as Material 3 specifies) and keeps the action and the close icon on the right, vertically
centered. Its width doesn't change with the wrapping.

It sits 16dp above the bottom of the [safe area](#the-safe-area) (a phone's gesture or navigation bar), and above a
[`NavigationBar`](#navigationbar) along that edge (the bar records its top edge each frame), never over it.

**Signals:** `onAction(self)` when the action is clicked (the snackbar then fades out; the fade is written to `shownAt` before the handler runs, so a handler that shows a new snackbar keeps it).
**Two-way:** `shownAt`.

### ImGuiDemo

Dear ImGui's demo window, for debugging. Non-visual. Only in builds with `IMLUI_IMGUI_DEMO` on, the default for dev
builds ([options](getting-started.md#1-adding-imlui-to-your-project)); in a build you ship (`IMLUI_DEV_PATHS=OFF`)
the element is still there but draws nothing.

Its text inputs are ImGui's own `InputText`, the only ones left in imlui: they take a hardware keyboard (and SDL's
text input) on the desktop, but none of what imlui's text editor gets from imlui: no on-screen keyboard type (a
multi-line or password input asks for plain text), no mirror in a phone's browser (its keyboard can't edit them), no
scrolling into view above an on-screen keyboard, and no input method composition shown in the field (the system draws
none either: the composed text arrives when it is committed).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `open` | bool | `true` | **two-way.** Closing the window writes `false`. |

**Two-way:** `open`.

---

## Layout

### Padding

The layout containers, `Column`, `Row`, `Box`, `Grid`, `Card`, `ScrollView` and `ListView`, take the same five padding
props, with the same meaning in each:

| Prop | Type | Default | Notes |
|---|---|---|---|
| `padding` | number | `0` (`Card`: `16`) | The inset on every side, in dp. |
| `paddingLeft`, `paddingTop`, `paddingRight`, `paddingBottom` | number | `padding` | One side's inset, overriding `padding` there: `Row { paddingLeft = 72, ... }` starts its children 72dp in. |

- **The element's size includes its padding.** A fixed `width` or `height`, a fill, or the natural size (what a `Row`
  or a stack places it by, its content's): `Row { width = 300, padding = 10, ... }` is 300dp wide and its children
  share 280dp; `Column { padding = 16, Text "Hi" }` is the text and 16dp on each side.
- **The children are laid out in what the padding leaves.** They fill it (`width = "fill"` and the elements that fill
  by default), `align` and `justify` in it, wrap text at it, and a fill height (`height = "fill"`, at any depth) ends at
  the bottom padding. A `Box` anchors its children in the box less its padding (a child's margins add to it); a
  `Grid`'s padding is around its table (`spacing` is between the cells).
- **The padding is the element's.** Hovering it hovers the element, a common `onClicked` takes a click on it, and
  [`rectOf`](lua-api.md#element-ids) covers it.
- **In a `ScrollView` or `ListView` it scrolls with the content**: the top padding is above the first child, the
  bottom one below the last, and the scroll range ends there (`scrollToBottom()` shows it). Content wider than the
  view scrolls to its right padding too.
- Negative values are taken as 0. Each side can be animated
  ([`transition = { paddingTop = 200 }`](#transitions)). In a terminal a `Card`'s padding is whole rows on each side
  (at least one: its border is inside it).

The windows (`ApplicationWindow`, `Window`, `Dialog`, `BottomSheet`) and bars (`TitleBar`) have a `padding` of their
own, the same on every side: put a padded `Column` inside for anything else.

### Column

A vertical stack.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `spacing` | number | ImGui item spacing | Gap between visible children (dp). |
| `align` | `"start"` \| `"center"` \| `"end"` | `"start"` | Horizontal position of each child, by its width ([how it knows it](#stacking-containers)). |
| `padding`, `paddingLeft`, `paddingTop`, `paddingRight`, `paddingBottom` | number | `0`, `padding` | The inset on every side, and on one side overriding it: `Column { paddingTop = 80, ... }` starts its children 80dp down. See [Padding](#padding). |
| `justify` | `"start"` \| `"center"` \| `"end"` \| `"spaceBetween"` | `"start"` | With a `height`: the children's vertical distribution in it (`spaceBetween` puts the free space in the gaps). Ignored while a child fills the height. |
| `height` | size | `0` (auto) | *Raw.* The column's own height, padding included: fixed, or `"fill"` for the height left below it. The children with a fill height (`height = "fill"`; a `Spacer { height = "fill" }` too) share in equal parts what the others leave (their intrinsic heights, else last frame's); without such a child, `justify` places them in it. The column is that tall even when its children are shorter; taller children overflow it. `Column { height = "fill", justify = "center", align = "center", Text "Hi" }` centers the text in what is left of the window. |
| `width` | size | `0` (auto) | *Raw.* A fixed or fill width: the column's own, padding included (like a `Card`'s), so `Column { padding = 16, width = "fill" }` fills the available width and its children get that less 16dp on each side. The children's available width is the width less the padding: they fill it (`width = "fill"`, the elements that fill by default), `align` within it and wrap text at it (`Text { wrap = true }`, raw `ImGui::TextWrapped`), also inside a `Row`. Unset, a column that holds a child that fills is as wide as the available width, so it fills itself: a `Row` gives it a share. |

### Row

Children side by side, as a flex row. Children that **fill** share the width the others leave, in equal parts:
`width = "fill"`, an element that fills by default (`0 (fill)` in
its table: `TextField`, `Card`, `Slider`, `Grid`, `ScrollView`, ...), wrapping or aligned text (`Text { wrap = true }`,
`Text { align = "center" }`), `Spacer { width = "fill" }`, and, by their content, a `Column` (without a `width`) that
holds a fill and a `Row` that has fills or a `justify`. Each fill is laid out in its share: it fills it,
wrapping text wraps at it, aligned text aligns in it. Heights are the box's the row is
in: a child's fill height (`height = "fill"`, at any depth) ends where it ends, so in `Column { height = "fill", paddingBottom
= 16, Row { ... } }` at the column's bottom padding. The other children keep their
own width (their intrinsic size, else their width on the previous frame, settling within a frame) and are bounded by
the children after them, so a fill nested inside one stops there. An aligned `Column` without a `width` is one of
them: as wide as its widest child, its children aligned in that (see [stacking containers](#stacking-containers)). `align` centers (or aligns to the top or the bottom) each child
against the tallest, by the same sizes, on whole pixels.

On a child's very first frame its size may not be known yet (no intrinsic size, never rendered). When the row needs
its **width** (the row has fills, or `justify` isn't `"start"`), a guess would shift its siblings far, so the row is
laid out unseen for that one frame and shown in place on the next. When the row only needs its **height** (the
default `align = "center"`, or `"end"`), the child is shown at the top on that frame, the others are aligned among
the known heights, and the next frame (requested) aligns them all: a shift of a few pixels for one frame, much less
noticeable than a row that blinks in.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `spacing` | number | ImGui item spacing | Horizontal gap (dp). |
| `align` | `"center"` \| `"start"` \| `"end"` | `"center"` | Vertical alignment of the children against the tallest: `"start"` is the top, `"end"` the bottom, as across a stack. `"top"` and `"bottom"` are reported. |
| `justify` | `"start"` \| `"center"` \| `"end"` \| `"spaceBetween"` | `"start"` | Horizontal distribution. Ignored while the row has fills. |
| `padding`, `paddingLeft`, `paddingTop`, `paddingRight`, `paddingBottom` | number | `0`, `padding` | Around the children: the row's size includes it, the children share the width it leaves. See [Padding](#padding). |
| `width` | size | `0` (available width) | *Raw.* The row's width, padding included: the children share it less the padding, and `justify` distributes in that. |

`Row { Spacer { width = "fill" }, Button { "OK" } }` right-aligns the button; `Row { TextField {}, Button { "Send" } }`
gives the field what the button leaves; 
`Row { Button { "A", width = "fill" }, Button { "B", width = "fill" } }` gives each button half. Non-visual children take no place in the row.

### Box

Children **layered** over each other instead of stacked. Each child is placed in the box by its own `anchor` and
margins, at the size it renders at (its intrinsic size, else last frame's, like a `Row`'s children; on a child's very
first frame without either it is laid out unseen and shown in place on the next). Later children draw over earlier
ones and take the mouse first, also over a `Card`, a `ScrollView` or anything else that is an ImGui child window: the
first visual child renders in the box's window, and every later one in a transparent child window of its own, as large
as the child, begun after the ones under it. The first visual child keeps the box's window while it is hidden, so
showing or hiding a child doesn't move the others to another window (where ImGui would lose their state: an open
`TreeNode`, a scroll position).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `padding`, `paddingLeft`, `paddingTop`, `paddingRight`, `paddingBottom` | number | `0`, `padding` | The children are anchored in the box less its padding, their margins inside it. See [Padding](#padding). |
| `width` | size | `0 (fill)` | *Raw.* Unset, the box fills the available width (in a `Row`, a share). Padding included. |
| `height` | size | `0` (auto) | *Raw.* Fixed, `"fill"` for the height left below it, or unset for the tallest child with its top and bottom margins; padding included. A child's fill height (`height = "fill"`) fills the box's height less its padding and margins when the box has a height. |

Each child takes these props (any element; elsewhere they do nothing):

| Child prop | Type | Default | Notes |
|---|---|---|---|
| `anchor` | `"topLeft"` \| `"top"` \| `"topRight"` \| `"left"` \| `"center"` \| `"right"` \| `"bottomLeft"` \| `"bottom"` \| `"bottomRight"` | `"topLeft"` | Where it sits: a corner, the middle of an edge, or the center. An unknown name is reported. |
| `margin` | number | `0` | dp between it and the box's edges, on every side: it is anchored in the box less its margins, and a fill width is the box's width less its left and right margins. Negative: past the box's edge (see below). |
| `marginLeft`, `marginTop`, `marginRight`, `marginBottom` | number | `margin` | One side's margin, overriding `margin` there. |

```lua
Box { height = "fill", Text { "Hello, world!", anchor = "center" } }   -- centered in what is left of the window
Box { Card { Text "Inbox" }, Chip { text = "3", anchor = "topRight", margin = 8 } } -- a badge on the card
Box { height = "fill", ListView { ... },                                -- a floating button over a list
      IconButton { icon = "add", variant = "filled", anchor = "bottomRight", margin = 16 } }
```

**A child larger than the box** makes the box as large, as it does a `Column`: `Box { width = 44, height = 44,
IconButton { "settings" } }` is 48 x 48 when the button's touch target is, and is placed as that by what it is in. The
other children are anchored in that size, and a fill (`width = "fill"`, `height = "fill"`) fills it; one that doesn't fill
is laid out in the size the box asks for (a text wraps at its `width`). A child with a negative margin doesn't make the box
larger. So a button over a page taller than its `height = "fill"` box is at the page's end: to have it stay in view, put
the page in a [`ScrollView`](#scrollview) in the box.

Overlapping children are hit in drawing order: the topmost takes the mouse. Two children inside the *same* layer that
overlap follow ImGui's rule instead (the first one submitted is hovered).

**A child placed by its width.** A child that doesn't fill the width is placed by its own width, like a `Row`'s: an
aligned stack without a `width` (`Column { anchor = "center", align = "center", ... }`) is as wide as its widest
child and aligns its children in that, where its anchor put it.

**Negative margins** place a child partly outside the box, as in CSS: `anchor = "topRight", margin = -6` puts a badge
over a card's corner. The overhang doesn't count for layout (the box is as large as without it, and what follows it
doesn't move), and it takes the mouse where it shows. It is cut by the clip rect of the window the box is in (the
app window's, a `Card`'s, a `ScrollView`'s), so it shows only where that window has room around the box: ImGui clips
a window's content half its padding in from its edge. Give the box room in its parent (a `Column`'s `padding`, a
`Spacer`) for an overhang at the edge of a window or a card, or a `padding` of its own: a margin as negative as the
padding puts a child at the box's edge, inside it.

```lua
Column { padding = 8, Box { width = 200, Card { height = 80, Text "Inbox" },
                            Chip { text = "3", anchor = "topRight", margin = -6 } } }
```

### Grid

A table-based grid. The children fill the cells left to right, `columns` per row, and the columns stretch
equally. A hidden child (`visible = false`) keeps its empty cell, so the others don't move when it toggles;
non-visual children take no cell.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `columns` | integer | `2` | Column count, 1 to 511 (ImGui's table limit). A larger value is reported as a script error and capped. |
| `spacing` | number | `8` | Gap between cells (dp). A negative one is reported and `0` is used (`8` for NaN or infinity). |
| `border` | bool | `false` | Cell borders. |
| `clip` | bool | `true` | Clips each cell to its column, which reaches half the `spacing` past the cell on each side, into the gap: the first and last columns as far past the grid's sides (within the view), so what a cell draws just past its rect there (a focus ring, an anti-aliased edge) shows as it does in a middle column. `false` lets what a cell draws reach past it, into the gap and the next cell: a card that grows on hover (`scale`), a shadow. The view the grid is in still clips it. |
| `padding`, `paddingLeft`, `paddingTop`, `paddingRight`, `paddingBottom` | number | `0`, `padding` | Around the table: the columns share the width it leaves. See [Padding](#padding). |
| `width` | size | `0` (fill) | *Raw.* Padding included. |
| `cull` | bool | `true` | *Raw.* `false` renders every cell; by default a row of cells out of view is skipped like a [stack's](#stacking-containers) child (its height is kept; the last row always renders). |

### ScrollView

A scrolling child region that stacks its children.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `width`, `height` | size | `0` (fill the remaining space) | *Raw.* Padding included. |
| `padding`, `paddingLeft`, `paddingTop`, `paddingRight`, `paddingBottom` | number | `0`, `padding` | Inside the view, scrolling with the content: the scroll range reaches the padding at both ends. See [Padding](#padding). |
| `color` | color | — | Background, also the surface color the children draw on. Unset: transparent. |
| `rounding` | number | — | Corner radius (dp). Unset: the skin's (Material: `shape.medium`; Fluent: the `overlayRadius` token). |
| `border` | bool | `false` | Border. |
| `spacing`, `align` | | | See [stacking containers](#stacking-containers). |
| `overscroll` | `"stretch"`, `"bounce"` or `"none"` | the skin's | How a finger pulling the view past its end shows (see **Touch** below). Unset: Material stretches, Fluent bounces. |
| `scrollable` | bool | `true` | `false`: the view doesn't scroll. No scrollbars, content past its size is clipped, and the mouse wheel and touch drags over it scroll the view it is in. A clipped panel with a background (`color`, `rounding`, `padding`), such as a list row, without a `Card`'s shadow or border. |
| `scrollbars` | `"bars"`, `"overlay"` or `"none"` | the ApplicationWindow's | How the view shows that it scrolls: see **Scrollbars** below. Unset: the [ApplicationWindow](#applicationwindow)'s `scrollbars` (`"bars"` when it has none). |
| `zoomable` | bool | `false` | A two-finger pinch (or a trackpad's pinch, or Ctrl + mouse wheel) zooms the view: see **Zoom** below. |
| `zoom` | number | `1` | **two-way.** The zoom factor a pinch or Ctrl + wheel writes, within `minZoom`..`maxZoom`. The view scales nothing itself: its content reads `zoom`. |
| `minZoom`, `maxZoom` | number | `0.5`, `4` | The range a pinch or Ctrl + wheel keeps `zoom` in. |
| `contentX`, `contentY` | number | `0` | **two-way.** The scroll position: dp from the content's left edge and top, written as the view scrolls. Setting one scrolls there: see [Scrolling a ScrollView from a script](#scrolling-a-scrollview-from-a-script). |
| `refreshing` | bool | `false` | **two-way.** The pull-to-refresh indicator shows at the top and spins while `true`: a pull past the threshold writes `true` (then `onRefresh` runs); set it back to `false` when the refresh is done. Setting it `true` from the script shows the indicator without a pull. See **Pull to refresh** below. |

| Method | Notes |
|---|---|
| `scrollTo(x, y)` | Scrolls to `x`, `y` (dp, as `contentX`, `contentY`) on the next frame, clamped to the range; `nil` leaves that axis where it is. |
| `scrollToTop()` | `scrollTo(0, 0)`. |
| `scrollToBottom()` | Scrolls to the end of the content (the horizontal position stays). |

**Signals:** `onRefresh(self)`: a finger pulled the view down past its top and let go past the threshold (see
**Pull to refresh** below); giving the view the handler is what makes it pullable.
**Two-way:** `zoom` (`onZoomChanged(self, zoom)`), `contentX`, `contentY` (`onContentXChanged(self, x)`,
`onContentYChanged(self, y)`), `refreshing` (`onRefreshingChanged(self, refreshing)`).

**Scrollbars.** With `scrollbars = "bars"` (the default), content taller than the view shows a vertical
scrollbar, and content wider than it (a zoomed image, a `Row` of fixed widths, a `Canvas` wider than the view) a
horizontal one, at the bottom; each only while it's needed, in a gutter of its own. With `"overlay"` (a phone's views; set it
app-wide on the ApplicationWindow, per platform with `byPlatform`) there is no gutter and nothing at rest: while the view scrolls (a finger, a fling,
the wheel, `scrollTo`), a thin 4dp thumb shows over its right edge (and over its bottom edge for a horizontal scroll),
held half a second after it stops and then faded out in a quarter of one. The thumb takes no input; it is drawn over
the view's content (cards and nested views too) and under what opens over the view (a dialog, a menu, a tooltip), as
is the pull-to-refresh indicator. `"none"` shows
nothing; the view still scrolls. The rest of this paragraph is about bars.
Children that fill the width (the default for most) never make it wider, and content exactly as tall as the view
less its padding (a 56dp list row with `padding = 12` round 32dp of content) shows no vertical scrollbar at any zoom:
each side's padding is in whole pixels (truncated, like ImGui's own sizes). When the view gets less room (a vertical scrollbar
appears, it is made narrower), the content is laid out in it before a horizontal scrollbar shows. The mouse wheel
scrolls vertically, Shift + wheel (or a horizontal wheel, a touchpad) horizontally. A view that scrolls **only
sideways** (a row of cards, chips or hours) takes the plain wheel too, while the mouse is over it: a notch down scrolls
it to the right (as far as a notch scrolls a page down), up to the left. At its end in the wheel's direction the wheel
goes on to the view around it, once ImGui lets go of the row (a moment after the last notch, or when the mouse moves); a
wheel already scrolling the page keeps scrolling the page as the row slides under the mouse. Ctrl + wheel still zooms,
and a touch screen still drags.

**Keyboard.** Tab and the arrows go straight to the controls in a ScrollView and on past them, as if they were the
page's; the view scrolls to the one with the focus. A view with no control in it that scrolls is a stop of its own:
Enter goes into it, the arrows and Page Up / Down then scroll it, and Tab goes on past it. A
[`ListView`](#listview) is always one stop, which Enter goes into, so Tab doesn't go through each of its items. The
same in a window and in a terminal.

A ScrollView **keeps its scroll position when it moves**. When the same element is rendered somewhere else (under
another parent, for example after a [`Responsive`](lua-api.md#responsive--compact-medium-expanded-large-extralarge-)
or size-class layout switch), its ImGui window is a new one; the element then restores the last horizontal and
vertical scroll offset into it, retrying for a few frames until it sticks (a new window learns its content size
on its first frame, and a content now too short for the offset clamps it). If one element is rendered twice in a
frame, only the first place is tracked.

**Touch.** A finger dragged on the content scrolls it (past an 8dp slop; the item it pressed lets go), and a fast
release flings it, slowing down until it stops or reaches an end; a tap still clicks. The innermost view that scrolls
along the drag's direction takes it; a press on a scrollbar drags the scrollbar. The mouse and the pen don't
drag-scroll. A `ListView` scrolls the same way. See [Pen and touch](lua-api.md#pen-and-touch).

- **Nested views.** Views inside one another that scroll the same way share a drag: the inner one scrolls first,
  and once it is at its end the rest of the drag (and of a fling) scrolls the one around it, and so on outwards.
  Dragged back, the inner one moves first again.
- **Overscroll.** A drag that no view can take any further pulls the inner view past its end: the pull gives less
  the further it goes (a rubber band), at most 48dp (or 15% of the view's height, if less), and springs back in
  about a third of a second when the finger lifts. A fling that reaches the end bounces back from it, at most half
  that far. `overscroll` picks how it shows: `"stretch"` stretches the content away from the pulled end (Material,
  as on Android 12 and later), `"bounce"` shifts it (Fluent, as Windows does under touch), `"none"` shows nothing.
  Only the drawing moves: the layout and what a tap hits stay. The wheel and the scrollbars stop at the ends.

**Pull to refresh.** A view with an `onRefresh` handler can be pulled down past its top by a finger. The skin's
refresh indicator comes down from the view's top edge over the content (the content doesn't move or stretch), half as
far as the finger travels, its arc growing with the pull: Material 3's (Compose's `PullToRefreshDefaults.Indicator`: a
40dp `surfaceContainerHigh` disc at elevation 2, a `primary` arc at 30% opacity until the pull reaches the
threshold), or under Fluent a 36dp `neutralBackground1` disc with `shadow8` and v9's tiny `Spinner` (Fluent 2 web
has no pull to refresh). Let go once the indicator traveled 80dp (160dp of the finger's travel; Compose's
`PositionalThreshold`), the view writes `refreshing = true` and calls `onRefresh(self)`; the indicator rests 80dp
down and spins until the script sets `refreshing` back to `false`, then goes back up. Let go short of it (or dragged
back up first: the pull gives before the content scrolls), it goes back up and nothing runs. While `refreshing` is
`true` another pull doesn't refresh again (it overscrolls as usual).

- **The pull starts at the top.** A drag down scrolls the content back to its top first; only what is left pulls. A
  view whose content fits (it doesn't scroll) still pulls, but dragged up it doesn't stretch past its bottom (nor
  bounce from a fling): only a view that scrolls along that axis stretches, as on Android.
- **Nested views.** Of the views a drag goes through (the inner one first, then the ones around it), the
  **outermost** one with an `onRefresh` handler takes the pull, once every one of them is at its top. A view without
  a handler overscrolls as before.
- **Touch only.** The mouse can't pull, nor can the wheel or a pen: on a desktop keep a refresh button (an
  `IconButton { icon = "refresh" }` in the app bar) or a [`Shortcut`](#shortcut) (`Shortcut { keys = { "F5", "Ctrl+R" }, onActivated = reload }`)
  that does the same thing, setting `refreshing = true` too if you want the indicator to show.
- **`ListView`** takes the same props.

```lua
local s = state { loading = false }
local function reload()
    s.loading = true
    fetchForecast():next(function() s.loading = false end)
end
ScrollView { refreshing = bind(s, "loading"), onRefresh = reload,
    Text { "..." } }
IconButton { icon = "refresh", tooltip = "Refresh", onClicked = reload } -- the mouse's way
```

`onRefresh` runs after `refreshing` was written `true`, so with a `bind(...)` the handler can start the work and leave
the flag alone until it's done. With a function binding (`refreshing = function() return s.loading end`) the view
can't write it: the handler must set the state the function reads, or the indicator goes back up on the next frame.

**Zoom.** With `zoomable = true`, two fingers that land on the view pinch-zoom it: their spread multiplies `zoom`
(kept within `minZoom`..`maxZoom`) and their center pans, and the view scrolls so that the content under the fingers
stays under them. Only the fingers that landed on the view count: a second finger elsewhere on the screen doesn't
zoom it. A trackpad's pinch (macOS, Wayland, Android) zooms about the mouse; the innermost element under the mouse
that handles it takes it, so a `Canvas` with `onGesture` there gets it (as `onGesture`) and the view doesn't zoom,
and of nested zoomable views the inner one zooms. **Ctrl + mouse wheel** over the view zooms it about the mouse too,
by 1.2 per notch (wheel up zooms in; a high-resolution wheel's or a touchpad's fraction of a notch zooms by that power
of 1.2), and the content under the mouse stays under it. The innermost zoomable view under the mouse takes it, and
while Ctrl is held the wheel scrolls neither it nor the views around it (ImGui never scrolls with Ctrl held); the
app's own [`Shortcut { "Ctrl+WheelUp" }`](#shortcut) doesn't fire then, only over a view
that isn't zoomable; Ctrl + Alt (AltGr) + wheel doesn't zoom a view. The view
doesn't scale its content: the content reads `zoom` for its sizes, so it lays out, scrolls and takes clicks at the zoomed size:

```lua
local s = state { zoom = 1 }
ScrollView { zoomable = true, zoom = bind(s, "zoom"), maxZoom = 3,
    Image { source = "app:/map.png", width = function() return 1200 * s.zoom end,
            height = function() return 800 * s.zoom end } }
```

The second finger stops a drag of the first, and the item the first one pressed lets go. A `Canvas` with pointer
handlers inside keeps its fingers (its own `onGesture`); among nested zoomable views, the innermost one under the
first finger zooms.

#### Scrolling a ScrollView from a script

`contentX` and `contentY` are the scroll position in dp, **two-way**: the view writes them as it scrolls (wheel,
scrollbar, keyboard, touch, a zoom about a point), so `bind(s, "y")` follows it and `onContentYChanged(self, y)` is
told each change; a value the script sets scrolls the view there on the next frame. So does `scrollTo(x, y)`
(either may be `nil`), `scrollToTop()` and `scrollToBottom()`.

- **Clamped to the range.** A position past the end scrolls to the end (`scrollToBottom()` is "as far as it goes"),
  a negative one to 0; `contentX`/`contentY` are then written back with where the view really is. NaN is ignored.
- **It waits for the content.** ImGui clamps a scroll to the content size of the frame before, so the position is
  set again on the next few frames until it sticks, like the [restore after a move](#scrollview). Setting `zoom` and a
  position together (to zoom about a point of your own) works: the content grows to the new zoom on the first frame
  and the position lands once it has. The properties keep the last position the view reported until then, and are
  written once it settled (at most 4 frames later).
- **It stops a fling** (the view's, or the one of a chain of nested views it is part of); a finger still dragging the
  view keeps dragging it from there.
- **The last request wins**: a later `scrollTo` replaces an earlier one not applied yet, and on a `ListView`
  `positionViewAtIndex` and `scrollTo` (or `contentY`) replace each other.
- A function binding (`contentY = function() return s.y end`) owns the value, as for any two-way prop: the view
  scrolls back to it on the next frame after the user scrolled. Use `bind(s, "y")` to have both.

```lua
local s = state { y = 0 }
ScrollView { id = "page", contentY = bind(s, "y"), --[[ ... ]] }
Button { "Top", onClicked = function() page:scrollToTop() end }   -- or s.y = 0
Text { text = function() return ("%d dp down"):format(s.y) end }
```

### ListView

A `ScrollView` whose children come from `model` / `delegate` (built on the Lua side and cached like a
`Repeater`'s), **virtualized**: only the items in view, and a margin of half the view's height above and below,
are built and rendered; the rest of the content is empty space of the right height. Without `delegate`, its own
array children are used, like a `ScrollView`. It takes every `ScrollView` prop and method: `contentX`, `contentY`,
`scrollTo(x, y)` and `scrollToTop()` scroll it by position (the item heights it doesn't know yet are estimates, so
prefer `positionViewAtIndex` to reach an item); `scrollToBottom()` reaches the end as `positionViewAtIndex` does. See
[ListView](lua-api.md#listview).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `model` | list, [C++ list model](lua-api.md#c-list-models), number, function or `bind` | — | Items; a number `n` means `1..n`. |
| `delegate` | `function(item, index, ids) -> element` | — | Builds one item's element; `ids` is its own [id scope](lua-api.md#element-ids). |
| `key` | `function(item, index) -> key` | — | *Optional.* Keeps delegates by key instead of by index: see [Repeater](lua-api.md#repeater--model-delegate-). A list model's own keys are used without one. |
| `itemHeight` | number | — | *Optional.* Every item's height (dp). Unset (or not > 0, or infinite): each item is measured when it renders, and the measured ones' average stands in for the others. With a negative `spacing` (with or without `itemHeight`), each item starts at least a pixel below the one before it; a `spacing` that isn't finite is the default one. |
| `followBottom` | bool | `false` | Keeps the view at the end while it is scrolled there: see [Scrolling from a script](#scrolling-a-listview-from-a-script). Also without `delegate`. |
| `cacheSize` | integer | `256` | How many built delegates are kept: at most max(`cacheSize`, 4 x the items shown), the ones shown longest ago dropped first. See below. |
| `firstVisibleIndex` | integer | `0` | *Read-only.* The model index of the first item at least partly in view when the list last rendered (0 before that, with an empty model or without `delegate`); `onFirstVisibleIndexChanged(self, index)` follows it. |

| Method | Notes |
|---|---|
| `positionViewAtIndex(index, mode)` | Scrolls so that item `index` is placed by `mode`: `"beginning"` (default), `"center"`, `"end"` or `"contain"`. Built or not; see below. Without `delegate`, `index` counts its visible children. |
| `scrollToBottom()` | Scrolls to the end (the last item's bottom at the view's bottom), corrected as the items there are measured. |
| `scrollToTop()` | Scrolls to the top (`ScrollView`'s). |

Item heights. With `itemHeight`, finding the items in view costs the same for any length. Without it, the items
are measured as they render, and the content height (the scroll range) is the measured heights plus the average for
the items not rendered yet, so it settles as you scroll. Measured heights are pixels: after a zoom or a move to a
monitor with another scale they are scaled with it until the items render again. When items above the view turn out taller or shorter than
assumed, the scroll moves by the same amount on the next frame, so what is in view stays where it is. A delegate
that returns `nil`, or a hidden or non-visual element, takes no space and no `spacing`; an inline delegate (an `If`,
a `Repeater`) is one item made of its children, stacked.

What virtualization changes:

- **A delegate exists only once it has been in or near view.** Its element, its `id`, its `Timer`s and anything else
  its delegate function does happen when it first scrolls near the view, not when the model gets the item.
- **Built delegates are cached**, so one that scrolls out and back is the same element with its state. Without a
  `key`, the delegate of an index is dropped when the item at that index changes or the model gets shorter; with a
  `key`, when its key leaves a model of at most 256 items (a Lua list's keys are counted again only when one of its
  items is another value than at the last count, so change an item's key by replacing the item, not by editing the
  table in place). Past that, the cache keeps at most
  max(`cacheSize`, 4 x the items shown) delegates (`cacheSize` is 256 by default) and drops the ones shown longest ago:
  keep state that must outlive scrolling far away in the model, not in the delegate, or raise `cacheSize` for a list
  whose delegates are costly to build again (and lower it for one whose delegates hold much). A delegate kept by key
  while rows are inserted or removed above it keeps the `index` it was built with;
  [`delegateIndex(ids)`](lua-api.md#delegateindexids---integer) is where its item is now.
- **Keyboard and gamepad navigation** reach the items that are built: while a nav move picks its target, the
  margin grows by a view's height (as for [culling](architecture.md#culling)), so the arrow keys, Page Up / Down and
  Tab reach the next items and ImGui scrolls to them; a jump further than that (`Home`, `End`, Ctrl+Tab cycling
  through the whole list) stops at the last built item. `element:focus()` reaches the built items too: a request
  doesn't build the rest of the model to look for its element (other containers render everything meanwhile), so an
  item out of range is brought into view first (`positionViewAtIndex`).
- **An item that holds the active item** (a `TextField` being edited, a `Slider` being dragged), the nav focus, an
  open popup or a non-visual element (a `Dialog`, a `Timer`) keeps rendering, at its place, after it scrolled out of
  range, like a culled child would ([culling](#stacking-containers)'s rules); at most 16 such items per list. Rows
  inserted or removed above it move it along with a C++ list model, or with a Lua table model and a `key` (up to 32
  rows away). Without a `key`, a Lua table model's delegates are kept by index, so the ones below a removal are
  built again: the held item is lost (a `TextField`'s edit ends).
- **A model shows at most 4,194,304 (2^22) items.** A longer one (a numeric `model = math.huge`, a count gone wrong)
  shows its first 2^22 items, and the excess is reported once: the measured heights of more would take gigabytes
  (20 bytes an item with measured heights).
- **A model that shrinks while the list renders** (a delegate's handler that calls `model:clear()`) ends the render
  where `__range` returned fewer delegates than asked for; the next frame, requested, shows what the model holds now.
- `cull` and `ui.setCulling` don't change which delegates a `ListView` builds; they apply to its own children when it
  has no `delegate`, and inside each delegate as in any stack.
- With a `key`, items that share a key get one delegate each in the order they're shown, which can pair them up
  differently after scrolling.
- With a [C++ list model](lua-api.md#c-list-models), only the rows of the delegates it builds are converted, a
  frame reads nothing of a model that didn't change, a delegate is rebuilt when its row changed, and the model's
  keys keep delegates without a `key`. **Measured heights belong to the rows**: an insertion or a removal above the
  view, a move or a sort moves them along with their rows (the model's change log), so the content height and the
  items' places stay right without the rows rendering again. A changed row keeps its height until it renders. More
  than 64 changes between two renders of the list leave the heights per index, as for a Lua list, until the items
  render again. With a Lua list, heights are per index.

```lua
ListView { height = 240, spacing = 4, model = function() return todo.items end,
    delegate = function(item) return ListItem { item.title, supportingText = item.note } end }
```

#### Scrolling a ListView from a script

**`followBottom = true`** is the "sticky bottom" of a log, a chat or a live tail. While the view is scrolled to the
end (within a pixel, checked at the start of each frame), anything that makes the content taller keeps it there:
items appended to a Lua list or a [C++ model](lua-api.md#c-list-models), new items that turn out taller than
estimated once they are measured, a view that gets smaller. New items show at the bottom one frame after they arrive.
Scrolling up (wheel, scrollbar, keyboard, `positionViewAtIndex`) stops following; scrolling back to the end starts
it again. A list that starts with `followBottom` starts at the end, and one shorter than its view follows as soon
as it gets longer. A list at its end that nothing changes renders no frames for it.

**`positionViewAtIndex(index, mode)`** scrolls to an item whether or not its delegate was ever built. `index` is
1-based and clamped to `1..#model` (0, negatives and indices past the end are the first and the last item); a `mode`
that isn't one of the four raises an error. The modes place the item's top at the view's top (`"beginning"`, the
default), its middle at the view's middle (`"center"`), its bottom at the view's bottom (`"end"`), or scroll as
little as shows all of it (`"contain"`: nothing when it is in view already; its top wins for an item taller than the
view). Near the ends the scroll range limits it: `positionViewAtIndex(#model)` shows the last item at the bottom.

The call takes effect at the next render, also before the list ever rendered, and asks for the frames it needs.
With `itemHeight` the position is exact and lands in one frame. Without it, the first scroll is by the heights known
then: the measured ones, and their average for the others. The items there are built and measured on that frame,
which moves where the item really starts, so the target is computed again from what is known now, until the scroll is
at it and no height changed: the item is then where it was asked to be (within the pixel ImGui rounds the scroll to).
It usually takes two to five frames, and builds only the items near the target; it gives up after 20 frames of
heights that keep changing (an animated item). Meanwhile it wins over `followBottom` and over keeping the view still
when heights above it change. `scrollToBottom()` is `positionViewAtIndex(#model, "end")`.

These scroll the `ListView`'s own view only: inside a `ScrollView`, the outer view stays where it is.

**Without `delegate`** (a `ListView` of its own children, a `Repeater` in it spliced in) both work too: `followBottom`
keeps the end in view as children come, and `positionViewAtIndex(index, mode)` counts the visible children (a hidden
or non-visual child has no index) and places one by the sizes the children rendered at, stacked with `spacing` as the
stack lays them out, a child never rendered at the others' average; it corrects over the next frames as for a
delegate. `firstVisibleIndex` stays 0.

**A list that isn't rendered applies nothing until it renders again**: scrolled out of view inside an outer
`ScrollView`, culled, on a page that isn't shown. Nothing is lost meanwhile: a `positionViewAtIndex` request is kept
(its 20-frame limit counts rendered frames only) and lands from the next render on, and a list that was at its end
with `followBottom` is still following then, so items that came meanwhile show at the bottom. `firstVisibleIndex`
keeps the value of the last render until then.

```lua
ListView { id = "log", height = 300, followBottom = true, model = backend.logs,
    delegate = function(line) return Text { line.text } end }
Button { "Jump to error", onClicked = function() log:positionViewAtIndex(backend:firstError(), "center") end }
Text { text = function() return "line " .. log.firstVisibleIndex end }
```

### Card

A card that stacks its children.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `variant` | `"elevated"` \| `"filled"` \| `"outlined"` | `"elevated"` | `elevated`: `surfaceContainerLow` with a shadow. `filled`: `surfaceContainerHighest`. `outlined`: `surface` with an `outlineVariant` border. |
| `padding`, `paddingLeft`, `paddingTop`, `paddingRight`, `paddingBottom` | number | `16`, `padding` | Inside the card, between its edges and its children. See [Padding](#padding). |
| `color` | color | — | Container color. Unset: the variant's. |
| `rounding` | number | — | Corner radius (dp). Unset: the skin's (Material: `shape.medium`; Fluent: the `controlRadius` token). |
| `width` | size | `0` (fill) | *Raw.* Padding included. |
| `height` | size | `0` (fit the content) | *Raw.* A fixed height, padding included. A card doesn't scroll: content taller than it is clipped, and the mouse wheel over it scrolls the view it is in. |
| `spacing`, `align` | | | See [stacking containers](#stacking-containers). |

Tab and the arrow keys go straight on to what is in the card: it isn't a stop of its own.

### TabBar / Tab

Tabs. A `TabBar` collects its visible children as tab headers and renders only the selected one, like any
child: a `Tab` renders its content, stacked with its `spacing` / `align`, and its own [common props](#common-props)
apply to it (`enabled = false` disables the page, a `tooltip`, `hovered`). Its children are normally `Tab`s; another
element used as a tab renders as itself, and gives its header through *raw* `title` (default `"Tab"`) and `icon`
props. Non-visual children (`Timer`, `Dialog`, `Window`, `ModalNavigationDrawer`, ...) are not tabs and don't count for `currentIndex`: they render
whichever tab is selected, so a `Dialog` declared in a `TabBar` opens from any tab. Its size is known before it
renders (a `Row` places it right on its first frame): the skin's header (`Skin::tabsSize`), an 8dp gap and the
selected tab's content.

| `TabBar` prop | Type | Default | Notes |
|---|---|---|---|
| `currentIndex` | integer | `1` | **two-way.** The selected tab among the visible ones. Out-of-range values show the nearest tab. |
| `variant` | `"primary"` \| `"secondary"` | `"primary"` | Primary tabs with icons stack the icon over the label (64dp). Secondary tabs use a full-width indicator. |
| `width` | size | `0` (fill) | *Raw.* |

**Two-way:** `currentIndex` (`onCurrentIndexChanged(self, index)` when the user picks a tab).

| `Tab` prop | Type | Default | Notes |
|---|---|---|---|
| `title` | string | `"Tab"` | Positional. Header label, clipped to its tab when wider. |
| `icon` | icon | `""` | Header icon. |
| `spacing`, `align` | | | See [stacking containers](#stacking-containers) (`spacing` is *raw*). |

`visible = false` on a `Tab` hides the tab and its header. A `Tab` outside a `TabBar` renders its content inline.

```lua
TabBar { currentIndex = bind(s, "tab"),
    Tab { "Music", icon = "music_note", Text { "Songs" } },
    Tab { "Videos", icon = "movie", Text { "Clips" } },
}
```

### Section

A collapsible header (48dp, or 64dp with supporting text). The children are indented 16dp while expanded.
The title and supporting text end 16dp before the expand icon (Fluent: at the end padding),
cut with an ellipsis when longer.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `title` | string | `""` | Positional. Header text (`titleMedium`). |
| `supportingText` | string | `""` | Second line. |
| `expanded` | bool | `true` | **two-way.** Open state; `onExpandedChanged(self, expanded)` when the user opens or closes it. |
| `width` | size | `0` (fill) | *Raw.* |
| `spacing`, `align` | | | See [stacking containers](#stacking-containers) (`spacing` is *raw*). |

**Two-way:** `expanded`.

### TreeNode

An ImGui tree node (`bodyLarge`) whose children render inside it (not stacked: no `spacing` / `align`). Part of the
`table` [feature](getting-started.md#optional-features) (`FEATURES table`); elsewhere `TreeNode` raises "the table
feature isn't linked".

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Positional. Label. |
| `expanded` | bool | `false` | **two-way.** Open state; `onExpandedChanged(self, expanded)` when the user opens or closes it. |

**Two-way:** `expanded`.

---

## Inline containers

`Repeater`, `If`, `Loader` and `Responsive` produce children on the Lua side (`__children`), and they're
**inline**: their parent lays the children out as its own, so a `Repeater` in a `Row` flows horizontally. On the
C++ side they're one class (`InlineContainer`) with no props of its own; it only renders when one of them is the
root. `visible = false` hides all of their children. Their `enter`, `exit` and `transition` are their content's (see
[Enter and exit](#enter-and-exit)): a child they take out exits in its place.

| Element | Props (Lua side) |
|---|---|
| `Repeater` | `model` (list, [C++ list model](lua-api.md#c-list-models), number, function or `bind`), `delegate = function(item, index, ids)`, optional `key = function(item, index)`. See [Repeater](lua-api.md#repeater--model-delegate-). Over a list model, a frame does nothing while the model doesn't change, and only the delegates of changed rows are rebuilt (with keys: of new and changed rows). |
| `If` | `condition`, array children, `otherwise` (one element). See [If](lua-api.md#if--condition-children-otherwise--element-). |
| `Loader` | `item` (an element, or a function returning one). See [Loader](lua-api.md#loader--item-). |
| `Responsive` | `compact`, `medium`, `expanded`, `large`, `extraLarge`: the element (or a function returning one, or `false`) for each window size class. See [Responsive](lua-api.md#responsive--compact-medium-expanded-large-extralarge-). |

---

## App bars, navigation and menus

### TopAppBar

The app's top bar. Its children are **actions**, right-aligned in the top row (64dp in Material, 48dp in Fluent, one
row in a terminal) and each vertically
centered by its height (its intrinsic size, else last frame's; see [Stacking containers](#stacking-containers)).
Along the top edge of the [safe area](#the-safe-area) (a phone's status bar above it), its background goes on under
the status bar, while its title and actions stay below it.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `title` | string | `""` | `titleLarge` for `small` and `center`, `headlineSmall` for `medium`, `headlineMedium` for `large`. Cut with an ellipsis to its room: in the top row up to 8dp before the first action (16dp before the bar's end without actions), below it the bar's width less 16dp each side. |
| `variant` | `"small"` \| `"center"` \| `"medium"` \| `"large"` | `"small"` | Height 64, 64, 112 or 152dp. `center` centers the title (at the start, after the navigation icon, when centered it wouldn't clear the icon and the actions); `medium` and `large` put it below the top row. |
| `navigationIcon` | icon | `""` | A leading icon button; empty for none. |
| `color` | color | — | Container color. Unset: the current surface. |
| `scrolledColor` | color | — | Container color while content scrolls under the bar. Unset: the design's (Material: `surfaceContainer`; Fluent: the same as at rest). |
| `liftOnScroll` | bool | `true` | Whether the bar takes `scrolledColor` while the content below it is scrolled (below). |
| `width` | size | `0` (available width) | *Raw.* |

**Signals:** `onNavigationClicked(self)` when the navigation icon is clicked.

**On scroll.** Material 3's top app bar rests in the surface color and takes the on-scroll container color while
content scrolls under it. The content is the first `ScrollView` or `ListView` the bar's parent renders after it that
scrolls vertically (its content is taller than it): a later sibling, or one inside a sibling (a `Loader`'s page, a
`Column` with a header above its list). It tells the bar whether it is scrolled away from its top; the bar eases to its
color (a frame later: it renders first), its background under the status bar too. A view inside that one, or after
it, doesn't count, nor one whose content fits (it doesn't hide a page after it), that scrolls only sideways or has
`scrollable = false`; a bar with no such view after it rests.

```lua
TopAppBar { title = "Inbox", navigationIcon = "menu", onNavigationClicked = function() nav.drawer = true end,
    IconButton { "search" },
    IconButton { "more_vert", menu = Menu { MenuItem { "Settings" }, MenuItem { "About" } } },
}
```

### TitleBar

A window title bar drawn by the app, for an [`ApplicationWindow { titleBar = false }`](#applicationwindow). Its
children are laid out as a [`Row`](#row)'s (`spacing`, `align`, `justify`, fills sharing what the others leave)
between its padding and its caption buttons, and the content as a whole is centered vertically in the bar. Its whole
rect is a drag area (as [`windowDrag = true`](#common-props)): a press where nothing inside takes the pointer moves
the window, a double click maximizes or restores it, a drag to a screen edge snaps it. At its right end, the skin's
**caption buttons**: minimize, maximize (restore while the window is maximized) and close, which do what
[`window:minimize()`, `window.maximized = not window.maximized` and `window:close()`](lua-api.md#window-controls) do; their glyphs are
dimmed while the window isn't the active one. It fills the available width, so put it first in an `ApplicationWindow`
with `padding = 0` (and pad the content below it), or anywhere a bar should be; in a window with the system title bar
only its buttons do something.

Content wider than the room before the caption buttons (fixed widths at a high zoom, a narrow window) is clipped there: it never covers the buttons or takes their clicks. Make the content fit as the room shrinks (hide a subtitle, narrow a field: `window.width`, `sizeClass()`).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `height` | number | the skin's | The bar's height (dp): 32dp under Fluent (Windows 11's caption), 48dp under Material. Taller content makes the bar taller. Under Fluent the caption buttons fill the bar's height, as Windows' do, so keep to Windows' two heights: 32dp for a title, 48dp for a bar with controls in it (WinUI's tall title bar: a search box, 32dp controls with 8dp above and below), as Teams and Outlook do. |
| `buttons` | bool | `true` | `false` leaves the caption buttons out; the content then reaches `padding` from the right end. |
| `color` | color | — | Background. Unset: none, what is under the bar shows (the window's background). |
| `padding` | number | the skin's (16) | Space (dp) before the content, and between the content and the caption buttons (or the bar's right end). |
| `spacing` | number | ImGui item spacing | Horizontal gap between children (dp), as a `Row`'s. |
| `align` | `"center"` \| `"start"` \| `"end"` | `"center"` | The children's vertical alignment against the tallest, as a `Row`'s. |
| `justify` | `"start"` \| `"center"` \| `"end"` \| `"spaceBetween"` | `"start"` | Horizontal distribution in the content area, as a `Row`'s. Ignored while the bar has fills. |

The caption buttons per skin ([Theming](theming.md#the-fluent-design)): under Fluent, Windows 11's own, 46dp wide and
the bar's full height at its very right end, no corners, transparent at rest with the subtle hover and press fills,
the close button Windows' red (`#C42B1C`) with a white glyph; 10dp line glyphs (a line, a square, two overlapped
squares, an X). Under Material, standard icon buttons (48dp targets, 4dp from the end) with the `remove`,
`crop_square` / `filter_none` and `close` icons. Each shows a tooltip ("Minimize", "Maximize" / "Restore Down",
"Close").

```lua
return ApplicationWindow {
    titleBar = false, padding = 0, spacing = 0,
    TitleBar {
        Icon { "sports_esports", size = 18 },
        Text { "My app", style = "bodyMedium" },
        Spacer { width = "fill" },
        TextField { width = 240, placeholderText = "Search" }, -- a control: presses there are the field's
    },
    Column { padding = 24, ... },
}
```

### NavigationItem

A navigation destination. It takes the look of the navigation container it's rendered in:

- **by default** (a `ScrollView` used as a standard drawer, a `ModalNavigationDrawer`, a rail's `header`, a
  `NavigationSuite`'s drawer layout, anywhere else): a drawer item, a 56dp pill with a leading icon, a `labelLarge` label and an optional trailing
  badge text (the badge keeps its width; the label ends 12dp before it, Fluent's the `gap` token, cut with an
  ellipsis when longer);
- **in a `NavigationBar`** (and a `NavigationSuite`'s bar layout): a bar destination, an 80dp tall cell with a 24dp icon in a 64x32dp pill indicator and a
  `labelMedium` label below;
- **in a `NavigationRail`** (and a `NavigationSuite`'s rail layout): a rail destination, 56dp tall, with a 56x32dp indicator and the label below.
  A label too long for the rail's width wraps to a **second line**, centred, at the spaces (a word longer than the
  line is cut under Material; Fluent draws the label smaller to fit it, down to 10dp, and breaks a word too wide even
  then across the two lines), and the destination grows by that line; past two lines the rest is cut with an ellipsis. Both designs
  do this: Material 3's rail allows two-line labels, and Fluent 2's vertical nav items stack a short caption under the
  icon the same way (Fluent breaks the lines by its bold selected label, so a label doesn't reflow when chosen). A bar
  destination keeps one line, cut with an ellipsis.

In a bar or rail the indicator is `secondaryContainer` when selected, the icon `onSecondaryContainer` (selected) or
`onSurfaceVariant`, the label `onSurface` (selected) or `onSurfaceVariant`, and the hover and press layer sits on
the indicator.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Positional. Label. |
| `icon` | icon | `""` | Icon. |
| `selected` | bool | `false` | Selected look. |
| `badge` | string | `""` | Drawer: trailing text. Bar and rail: a small `error` badge on the icon with this text, or a 6dp dot for `"."` (or `"•"`); disabled, the badge takes the disabled colors. |
| `width` | size | `0` (fill) | *Raw.* Drawer items only; in a bar or rail the container sets the width. |

**Signals:** `onClicked(self)`.

How it works: while a `NavigationBar` or `NavigationRail` renders its destinations it opens a `NavigationScope`
(`src/imlui/ui/navigation_scope.cppm`: the style and the destination width), and `NavigationItem` reads the
innermost one. The scope covers everything the container renders, including `Repeater` delegates, and the outer
scope comes back afterwards. A rail's `header`, a `ModalNavigationDrawer`'s sheet and a `NavigationSuite`'s drawer
open a default (drawer) scope; the suite's bar and rail layouts are the `NavigationBar`'s and `NavigationRail`'s own
rendering (`NavigationBar::renderBar`, `NavigationRail::renderRail`).

### NavigationBar

The bottom navigation bar, for compact windows: 80dp tall, one row in a terminal (the skin's height,
`Skin::navigationBarSize`;
taller only for a taller destination), as wide as the available width. Its visible
children are `NavigationItem`s (directly or from a `Repeater`) and share the width equally.

Along the bottom edge of the [safe area](#the-safe-area) (a phone's gesture or navigation bar below it) the bar owns
that inset: its background goes on to the window's bottom edge (and through the side insets it touches), its
destinations stay above the system bar, and the [snackbar](#snackbar) shows above the bar instead of over it. That
holds on a desktop too (with no insets): a snackbar of a window with a bottom navigation bar sits above the bar.

There, a phone's [on-screen keyboard](#the-on-screen-keyboard) slides over the bar rather than pushing it up: the bar
shows, and takes in the layout, only the height the keyboard leaves of it (its top part, the destinations in place),
none once the keyboard is up; the content above it shrinks only after that. When the keyboard goes down it is back.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `color` | color | — | Container color. Unset: `surfaceContainer`. |
| `width` | size | `0` (available width) | *Raw.* |

```lua
NavigationBar {
    Repeater { model = tabs, delegate = function(t, i)
        return NavigationItem { t.name, icon = t.icon, selected = function() return s.tab == i end,
                                onClicked = function() s.tab = i end }
    end },
}
```

### NavigationRail

The navigation rail, for medium windows: 80dp wide and as tall as the available height (at least
80dp). An optional `header` element sits **fixed at the top**, centered, and the destinations stack below it
(28dp under the header, or 12dp from the top without one).

Along the left edge of the [safe area](#the-safe-area) (a phone in landscape: a camera cutout or the three-button
navigation bar on that side) the rail owns that inset: its background goes on to the window's left edge, and under the
top and bottom insets it touches (the status bar), while its header and destinations stay inside the safe area.

When the destinations don't fit, they **scroll** vertically (mouse wheel) and a thin themed scrollbar appears in
the rail's right gutter, **only then**; the destinations keep their place and width, and a 12dp bottom margin
scrolls with them. While they fit there's no scrollbar, and `align` places the group in the height left below the
header With the ApplicationWindow's `scrollbars = "overlay"` it is a thin thumb only while they scroll instead
(as a [ScrollView](#scrollview)'s); so is a `NavigationSuite` drawer's.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `header` | element | — | *Raw.* Rendered centered at the top and not scrolled, e.g. a menu `IconButton` or a FAB (`Button { variant = "fab" }`). It's laid out in the rail's width: a header that fills is as wide as the rail, and an aligned `Column` (`Column { align = "center", ... }`) is as wide as its widest child, centered. It's in drawer style, not a rail destination. |
| `color` | color | — | Container color. Unset: `surface`. |
| `spacing` | number | `12` | Gap between destinations (dp). |
| `align` | `"start"` \| `"center"` \| `"end"` | `"start"` | Vertical position of the destinations below the header, while they fit: `"start"` is the top, `"end"` the bottom. |
| `height` | size | `0` (available height) | *Raw.* |

```lua
NavigationRail {
    header = IconButton { "menu", onClicked = function() nav.drawer = true end },
    Repeater { model = pages, delegate = destination },
}
```

### NavigationSuite

Navigation that adapts to the window, from one declaration: its children are the
destinations (`NavigationItem`s, directly or from a `Repeater`), `content` is the page, and the suite picks the
navigation by the [size class](lua-api.md#window-size-and-adaptive-layouts) of its own width:

| Width | Layout | |
|---|---|---|
| compact (< 600dp: a phone in portrait) | `"bar"` | A bottom [`NavigationBar`](#navigationbar) below the content. |
| medium and wider (a phone in landscape, a tablet, a desktop) | `"rail"` | A [`NavigationRail`](#navigationrail) left of the content. |
| from `drawerFrom` up (unset by default: never) | `"drawer"` | A permanent (standard) navigation drawer left of the content: the `header`, then the destinations as drawer items, 12dp in from its edges (they scroll when they don't fit), on the rail's color. |

It fills the available width and height (`width`, `height` set it), so make it the `ApplicationWindow`'s only child,
with `padding = 0` and `scrollable = false`. The content is laid out in what the navigation leaves (a fill height fills
it: a `ScrollView { height = "fill" }`, a `Column { height = "fill", TopAppBar {...}, ... }`) and clipped to it, so what
overflows neither shows over the navigation nor takes its clicks. The destinations take the look of the layout shown
(see [NavigationItem](#navigationitem)), so the same `selected` bindings and `onClicked` handlers serve all three; the
selection is the app's state and stays.

A rotation (or a resize) switches the layout on the next frame, with no animation. The content is rendered in the same
ImGui ID scope in every layout, so its state stays: scroll positions, a field being typed in, a `Loader`'s page.

**The safe area.** Each layout does what its element does along the [safe area](#the-safe-area)'s edges: the bar owns
the bottom inset (its background under the gesture or navigation bar, snackbars above the bar); the rail and the drawer
own the left one (their background under a cutout or a system bar on that side and under the status bar, their items
inside). In the rail and drawer layouts the snackbar sits above the safe area's bottom as usual. Dialogs aren't
affected. The [on-screen keyboard](#the-on-screen-keyboard) slides over the bar (the content gets the room only once
the bar is covered); next to the rail or the drawer the content ends at the keyboard's top.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `content` | element | — | *Raw.* The page, above the bar or right of the rail or drawer. |
| `layout` | `"auto"` \| `"bar"` \| `"rail"` \| `"drawer"` | `"auto"` | `"auto"` picks by the width as above; any other value forces that layout. Other breakpoints are a function binding: `layout = function() return window.width < 700 and "bar" or "rail" end`. |
| `drawerFrom` | `"medium"` \| `"expanded"` \| `"large"` \| `"extraLarge"` | — | The smallest size class at which `"auto"` shows the permanent drawer instead of the rail (Material 3 suggests expanded and up). Unset: never. A compact width always gets the bar. |
| `header` | element | — | *Raw.* At the top of the rail (centered, like `NavigationRail`'s `header`) or the drawer (a title, a FAB, a menu `IconButton`). The bar doesn't show it. |
| `drawerWidth` | number | `360` | The drawer's width (dp), at most half the suite's. |
| `color` | color | — | The navigation's container color. Unset: the bar's (`surfaceContainer`; Fluent `neutralBackground1`) in the bar layout, the rail's (`surface`; Fluent the window background) in the rail and drawer layouts. |
| `current` | `"bar"` \| `"rail"` \| `"drawer"` | — | *Read only.* The layout shown, written back to the element table when it changes (and on the first frame), with `onCurrentChanged(self, layout)`. |
| `width`, `height` | size | the available width and height | *Raw.* |

**Signals:** `onCurrentChanged(self, layout)` when `current` changes (a rotation, a resize).

`sizeClass()` is the window's; the suite goes by its own width, which for a suite that fills the window is the
window's less the safe area's side insets (a phone 914dp wide in landscape with two 48dp insets: 818dp, medium either
way).

```lua
local s = state { page = 1 }
local pages = { { name = "Inbox", icon = "inbox", view = inbox }, { name = "Sent", icon = "send", view = sent } }

return ApplicationWindow { padding = 0, spacing = 0, scrollable = false,
    NavigationSuite {
        drawerFrom = "large",                                  -- a permanent drawer from 1200dp up
        header = Button { "Compose", icon = "edit", variant = "fab" },
        content = Column { height = "fill", spacing = 0,
            TopAppBar { title = function() return pages[s.page].name end },
            Loader { item = function() return pages[s.page].view end },
        },
        Repeater { model = pages, delegate = function(p, i)
            return NavigationItem { p.name, icon = p.icon,
                selected = function() return s.page == i end, onClicked = function() s.page = i end }
        end },
    },
}
```

### ModalNavigationDrawer

A modal navigation drawer: a scrim (`scrim` at 32%) over the whole window and a `surfaceContainerLow` sheet that
slides in from the left, with `large` rounded corners on its right edge. It draws above the app content. Its
children are stacked in a scrolling region with 12dp padding, in drawer style, so `NavigationItem`s render as
drawer items. Clicking the scrim or pressing Escape or [Back](lua-api.md#onbackfn---stop) closes it (the key is left
to a menu or popup opened from the drawer first). The keyboard focus is on its first item when it opens, stays in it,
and goes back where it was when it closes, as for a [BottomSheet](#bottomsheet). Non-visual: put it anywhere, for
example as a child of the `ApplicationWindow`.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `open` | bool | `false` | **two-way** (see below). Shown while true. |
| `width` | number | `360` | Sheet width in dp, at most 80% of the window. |
| `spacing`, `align` | | | See [stacking containers](#stacking-containers) (`spacing` is *raw*). |

**Two-way:** `open`, in three forms (a close by the scrim, Escape or Back emits `onOpenChanged(self, false)` in each):

- **A plain value** (`open = false`, opened with `drawer.open = true` through its `id`): closing writes `false`
  back to the element.
- **`bind(...)`**: closing writes `false` to the bound state.
- **A function binding** (`open = function() return nav.drawer end`): the function owns the value, so the drawer
  can't write it. Closing hides the sheet locally and emits `onOpenChanged(self, false)`; the drawer then stays hidden
  until the function has returned `false` (the handler, or anything else, updated the state it reads) and then `true`
  again.

```lua
local nav = state { drawer = false, page = 1 }
TopAppBar { title = "Inbox", navigationIcon = "menu", onNavigationClicked = function() nav.drawer = true end }
ModalNavigationDrawer { open = bind(nav, "drawer"), spacing = 0,
    Repeater { model = pages, delegate = function(p, i)
        return NavigationItem { p.name, icon = p.icon, selected = function() return nav.page == i end,
                                onClicked = function() nav.page = i; nav.drawer = false end }
    end },
}
```

Close it from a destination's `onClicked` as above.

### MenuBar, Menu, MenuItem

A `MenuBar` goes in `ApplicationWindow.menuBar` or `Window.menuBar` and holds `Menu`s. A `Menu` in a menu bar is
a title that opens its children as a menu; a `Menu` inside a menu is a submenu; and a `Menu` given as a
`Button`'s or `IconButton`'s [`menu`](#menu) opens as an anchored dropdown. Menu children: `MenuItem`, `Divider`,
`Repeater`, nested `Menu`, ...

`MenuBar` has no props of its own. It is non-visual: it draws in the window's menu bar and takes no space (and no
item spacing) in the window's content.

A menu is as wide as its widest row (at least 112dp; a row is at least 160dp): every row, and a `Divider`, spans that
width, and the menu shrinks back when its rows get shorter.

A submenu lies beside the menu it opens from and covers nothing of it: at its right, or at its left when the right has
no room, edge to edge. `theme { tokens = { submenuGap = 8 } }` sets a gap between them
([Tokens](theming.md#tokens)); the pointer crosses it without the submenu closing. A submenu's own submenu goes on to
the side that one opened at, and turns to the other only without room there. Its top is at its row's,
and it moves up when the bottom edge is too near. One with `enabled = false` stays closed.

| `Menu` prop | Type | Default | Notes |
|---|---|---|---|
| `title` | string | `""` | Title in a menu bar, or the submenu's label. |
| `split` | bool | `false` | *A submenu only.* `true` splits its row in two (Fluent's MenuSplitGroup): the label part is chosen like a `MenuItem` (`onClicked`, the menu closes), and the chevron part after a divider opens the submenu (hovering it, a click, Enter, the right arrow). For the keyboard they are two items, one after the other: down goes to the label, the chevron, then the next row, up the other way round; right goes from the label to the chevron, left back. In a menu bar, or as a `Button`'s `menu`, it does nothing. |

**Signals (`Menu`):** `onClicked(self)` when a `split` submenu's label part is chosen.

| `MenuItem` prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Positional. Label (`bodyLarge`). |
| `icon` | icon | `""` | Leading icon. Having the prop at all reserves the icon slot, so labels line up. |
| `keys` | string | `""` | A key chord written as a [`Shortcut`](#shortcut)'s (`"Ctrl+S"`), shown at the end of the row as the user presses it where the app runs, as [`keyLabel()`](lua-api.md#keylabelkeys---string-keypartskeys---list) labels it (`⌘S` on a Mac, the typed character in a terminal). Display only: it binds nothing; a `Shortcut` element binds the key. A chord it can't read is reported (naming it) and nothing is shown. |
| `supportingText` | string | `""` | A second line under the label, in secondary text (Material: `bodyMedium` in `onSurfaceVariant`, the row 64dp; Fluent: caption in `neutralForeground3`, the row 16dp higher). |
| `checked` | bool | `false` | **two-way.** If the prop is present at all (a value, a binding or a `bind`), the item is checkable: it shows a check mark while checked, toggles on click and keeps the menu open. Other items close the menu. While any item of a menu is checkable, every item of it (a submenu's row too) keeps the check mark's slot, so labels line up: Material shows the check in the icon slot (instead of `icon` while checked), Fluent in a checkmark column of its own before the icon (v9's MenuItemCheckbox). |
| `group` | any value | — | *Lua side, read when the element is created.* A radio item (v9's MenuItemRadio): choosing it sets `checked` to `true` (never back to `false`) and writes `checked = false` to the other `MenuItem`s and [`RadioButton`](#radiobutton)s with the same `group` (through their `bind`s; a function binding is left alone). It is checkable without a `checked` prop. |

**Signals:** `onClicked(self)` when the item is chosen, by a click, a tap or Enter or Space (after a checkable item toggled, a radio item was set). It has no `x`, `y`: the common `onClicked` doesn't run for a `MenuItem`.
**Two-way:** `checked` (checkable items).

```lua
ApplicationWindow { menuBar = MenuBar {
    Menu { title = "File",
        MenuItem { "Open", icon = "folder_open", keys = "Ctrl+O", onClicked = open }, -- shows Ctrl+O, binds nothing
        Divider {},
        MenuItem { "Word wrap", checked = bind(settings, "wrap") },
        Menu { title = "Open recent", split = true, onClicked = openLast,
            MenuItem { "notes.txt", supportingText = "C:/Users/me/Documents" },
        },
    },
    Menu { title = "View",
        MenuItem { "Small", group = "size", checked = bind(view, "small") },
        MenuItem { "Large", group = "size", checked = bind(view, "large") },
    },
},
    Shortcut { "Ctrl+O", onActivated = open }, -- binds the key the menu shows
    ...
}
```


### KeyHints

A line of the keys that work now and what they do: ` ↑↓ move  Space stage  ? help  Ctrl+Q quit`. It goes anywhere
an element goes: a status line at the bottom, a top bar, a dialog's footer, a side panel. Part of the `keyhints`
[feature](getting-started.md#optional-features): a program has it when its build names `FEATURES keyhints`; elsewhere
`KeyHints` raises "the keyhints feature isn't linked". Each skin draws it with its key hints look
([Feature looks](extending.md#feature-looks)): in a terminal each key in the accent color with a space at each side,
then its text in a quieter one; in Material and Fluent each key a small outlined keycap, then the text in the small
body type; under a skin with no look of its own the neutral one, from the skin's colors and tokens.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `orientation` | `"horizontal"` \| `"vertical"` | `"horizontal"` | `"horizontal"`: one line, never wrapped. `"vertical"`: one hint per row, the keys in a column, then the Shortcut's `description` (else its `hint`). |
| `layer` | `"top"` \| `"own"` | `"top"` | `"top"`: the [`Shortcut`](#shortcut)s of the top layer of keys, wherever the `KeyHints` is (a status line under an open `Dialog` shows the dialog's keys), and those with `scope = "app"`: what `ui.shortcuts()` lists. `"own"`: those of the layer it renders in (a dialog's footer shows the dialog's, a status line the window's), as `ui.shortcuts(self)` lists them. |
| `model` | list \| function | — | *Raw.* Instead of the Shortcuts: `{ { key = "Ctrl+S", hint = "save", onActivated = save }, ... }`, or a function that returns such a list (read every frame). `key` is a chord written as a Shortcut's (`"Shift+Slash"`), shown as the user presses it; anything else (`"↑↓"`, `"j/k"`) is a label shown as written. `description` is the text of a vertical list. An entry without a `hint` isn't shown. |
| `width`, `height` | size | horizontal: fill, one line; vertical: natural | *Raw.* Horizontal: the width it is given, and a line as tall as a hint (32dp in Material, 24dp in Fluent, one row in a terminal); a taller `height` has the line in its middle. Vertical: as wide as its widest row and a row per hint. |

**What it shows.** The Shortcuts with a non-empty `hint` (hint-only ones too), higher `priority` first, equal ones in
tree order. A key that a focused control keeps for itself ([the rule](#shortcut): Space on a button Tab went to, what a
text field being typed in takes) isn't shown meanwhile, as its Shortcut wouldn't fire; what Enter or Escape does in the
field is a [hint-only Shortcut's](#shortcut) to say. Neighbours (after that order)
with the same `hint` join their keys: `↑` "move" and `↓` "move" are `↑↓ move` (one-character keys side by side, longer ones with a `/` between). A Shortcut with several chords shows the
first that works, or its `keyLabel` when it has one. Each key is labelled as the user presses it where the app runs, as
[`keyLabel()` and `keyParts()`](lua-api.md#keylabelkeys---string-keypartskeys---list) label it.

**What fits.** In a line, the hints in that order, each one that still fits the width; one that doesn't is skipped, and
a later, shorter one may still fit (so put the keys that must show at a higher `priority`). In a vertical list, as many
rows as the height has, in the same order; a row whose keys are wider than the list is skipped, a text that doesn't fit
is cut with an ellipsis.

**Clicking** (or tapping) a hint does what its key does: it runs the Shortcut's `onActivated`, or a `model` entry's
`onActivated`. A hint-only Shortcut's hint (or a `model` entry without `onActivated`) presses its key, so imlui and the
controls handle it as the key itself: `Escape` closes the dialog. A merged hint does what its first key does. A
hovered hint shows the skin's hover feedback. The hints take no keyboard focus (the keys they show are the keyboard's way), and inside
`enabled = false` they show and take no click. While a modal `Dialog` is up, what is behind it takes no click either:
a hint line there shows the dialog's keys, and one in the dialog's footer can be clicked. Each hint is a
[part](ui-tests.md) of the element named by its hint text, for UI tests: `t:click({ type = "KeyHints", part = "quit"
})`.

A status line, a dialog's footer and a side panel:

```lua
ApplicationWindow {
    Column { height = "fill",
        Shortcut { "Ctrl+Q", hint = "quit", priority = 10, onActivated = quit },
        Shortcut { "Shift+Slash", hint = "help", onActivated = function() s.help = true end },
        Shortcut { "UpArrow", hint = "move", onActivated = up },
        Shortcut { "DownArrow", hint = "move", onActivated = down },
        Content { height = "fill" },
        KeyHints {},                                -- Ctrl+Q quit  ? help  ↑↓ move
    },
    Dialog { title = "Rename", open = bind(s, "renaming"),
        Shortcut { "Ctrl+Enter", hint = "rename", onActivated = rename },
        Shortcut { "Escape", hint = "cancel" },      -- hint-only: clicking it presses Escape
        TextField { text = bind(s, "name") },
        KeyHints { layer = "own" },                 -- the dialog's keys, clickable
    },
}

Row {
    Editor { width = "fill" },
    KeyHints { orientation = "vertical", width = 220 }, -- a row per key, its description when it has one
}

KeyHints { model = { { key = "↑↓", hint = "move" }, { key = "Ctrl+S", hint = "save", onActivated = save } } }
```

---

## Text and decoration

### Text

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Positional. Content. |
| `style` | `TextStyle`: `"displayLarge"` \| ... \| `"labelSmall"` | `"bodyLarge"` | Type-scale role, one of the 15 [type scale](theming.md#typography) names. An unknown name is reported (with the names) and the text keeps its style. |
| `color` | color | — | Text color. Unset: the theme's text color (`onSurface`). |
| `wrap` | bool | `false` | Wraps at the available width (a fixed `Column`'s, a `Grid` cell's, ...). In a `Row`, wrapping text takes a share of the free width and wraps at it. |
| `align` | `"start"` \| `"center"` \| `"end"` | `"start"` | Position of the line in the available width; with `wrap`, of each line in the width it wraps at (centered or right-aligned paragraphs, in parts too). Aligned text fills: it is as wide as the available width (its offset and its widest line), and takes a share of a `Row`. |
| `font` | string | `""` | A [font the theme declares](theming.md#fonts) (`"mono"`, or `"regular"` / `"medium"`), drawn at the style's size. `""`: the style's own face. A declared font that couldn't be loaded (a system font this system hasn't included) draws in the style's face too, quietly. A name the theme doesn't declare also draws in the style's face, and is logged once as a warning (`unknown font 'mono': declare it in ui.theme { fonts = { ... } }`), to catch a misspelt name: to have a font only where its file is there, declare it anyway (see [Fonts](theming.md#fonts), "System fonts"). |
| `size` | number | `0` (the style's) | The text's size in dp, in place of the style's: the style's face and weight at any size, larger than `displayLarge` too (`Text { "21°", style = "displayLarge", size = 96 }`, a hero number). Measured, laid out and rasterized at that size, so it is crisp at any zoom; at least a pixel and at most 512 (see [Typography](theming.md#typography)). A ramp's line height follows in proportion. Animatable. `0`, a negative or a non-finite size: the style's. |
| `spans` | (string \| `TextSpan`)[] | `{}` | The content as parts with a look of their own, in place of `text`. See [Rich text](#rich-text). |
| `format` | `"plain"` \| `"markdown"` | `"plain"` | `"markdown"`: `text` is inline Markdown, turned into spans. See [Markdown](#markdown). `spans` is used as it is either way. |
| `selectable` | bool | `false` | The user can select the text and copy it. See [Selectable text](#selectable-text). |
| `menu` | `Menu` \| `false` | — | *Raw.* A `Menu { ... }` in place of the context menu of `selectable` text (Copy, Select all); `false`: no menu. Unset, a common [`contextMenu`](#contextmenu) replaces the default one. |
| `width` | size | `0` (the text's) | *Raw.* A box of the text's own: the text is that wide whatever it says, so a value that changes (a counter, a clock, digits in a proportional font) doesn't move what follows it. A line is placed in it by `align` and cut with an ellipsis when longer (several lines are clipped); wrapping text wraps at it, each line placed by `align`. A fill width takes a share of a `Row` like any fill. |

**Signals:** `onLinkClicked(self, link)`: a link in the text was clicked, or chosen with Space or Enter.

**Methods:** `selectAll()`, `clearSelection()`, `selectedText()` (`""` without a selection), `copy()` (false without
one). They do nothing on a text that isn't `selectable`.

#### Rich text

`spans` is a list of parts that make one paragraph: they wrap together, also in the middle of a part, never between two
parts of one word.

```lua
Text { wrap = true, spans = {
    "Version ", { "2.1", bold = true }, " is out. Run ", { "update", code = true }, " or read ",
    { "the notes", link = "https://example.com/notes" }, ".",
}, onLinkClicked = function(self, link) ui.openUrl(link) end }
```

A part is a string (or a number), or a table with its text first (or as `text`) and any of these. What isn't set is the
`Text`'s own.

| Field | Type | Notes |
|---|---|---|
| `bold` | bool | In the theme's medium face, the heaviest there is: Roboto Medium, Selawik Semibold. Only where the text is in the regular face; a style that is medium already (`titleMedium`, `labelLarge`) and a part with a `font` don't get bolder. |
| `code` | bool | Inline code: in the theme's font named [`mono`](theming.md#fonts) when it declares one (imlui brings no monospace font), on a tint of the text color. |
| `font` | string | A font the theme declares, as the `Text`'s `font` (an undeclared name is logged once): an italic face is a font like any other. |
| `size` | number | dp, as the `Text`'s `size`. Parts of different sizes share the line's baseline, and the line is as high as its largest. |
| `color`, `background` | color | The text's color, and a color behind it (with rounded corners and a little room on both sides; in a terminal, the part's characters exactly). |
| `underline`, `strikethrough` | bool | A link is underlined unless `underline = false`. |
| `link` | string | Makes the part a link: what `onLinkClicked` gets. Parts next to each other with the same one are one link. |

A `"\n"` in a part breaks the line. With the [`textshaping` feature](features.md#textshaping) each part is shaped:
joined emoji are one glyph, Arabic joins, and a line wraps or is cut with an ellipsis between clusters, never inside
an emoji. The shaping is a part's own: the parts of a line go left to right in their order, so keep a right-to-left
sentence in one part, and a joined emoji too. `spans` takes a binding like any prop: `spans = function() return { ... } end`. The
fields in it don't: bind the list. While the list says the same, a frame only compares it.

**Links.** Over a link the pointer is a hand. Tab reaches it, Space or Enter chooses it; a link on two lines is one stop.
The target is any string. Nothing opens by itself, unlike a [`Link`](#link), whose URL is the app's own: text can come
from anywhere, so the app decides, in `onLinkClicked`, with [`openUrl()`](lua-api.md#misc) or otherwise. Check a
target that isn't yours: `if link:match("^https?://") then ui.openUrl(link) end`.

#### Markdown

`format = "markdown"` reads `text` as a small part of Markdown and shows it as the same spans. It is an
[optional feature](getting-started.md#optional-features): a program reads it when its build names `FEATURES markdown`;
elsewhere setting it reports "the markdown feature isn't linked" (once) and the text shows as typed:

```lua
Text { "**Saved.** See `~/notes.txt` or [undo](undo).", format = "markdown",
       onLinkClicked = function(self, link) if link == "undo" then undo() end end }
```

| Markdown | Shows |
|---|---|
| `**bold**`, `__bold__` | `bold` |
| `~~struck~~` | `strikethrough` |
| `` `code` ``, ``` ``a ` b`` ``` | `code` |
| `[text](target)`, `[text](<a target>)` | a link; the text may hold the others |
| `\*` | the character itself, for any ASCII punctuation |

Everything else is shown as typed: single `*` and `_` (there is no italic face), headings, lists, quotes, fenced code,
HTML, images, link titles and bare URLs. A line break in the text is a line break. Any input is safe and takes time in
proportion to its length; a link target longer than 2048 bytes leaves its link as typed.

#### Selectable text

With `selectable = true`, plain or rich:

- A drag selects, a double click selects a word and a triple click the paragraph (up to the line breaks in the text); held,
  a drag goes on by words or paragraphs. Shift + click moves the selection's end, and so do Shift + the arrow keys, Home
  and End (with Ctrl: by words, to the text's ends). A drag out of a `ScrollView` scrolls it.
- Ctrl+C copies, Ctrl+A selects all; a right click opens a menu with both, its keys labelled as a `MenuItem`'s `keys`
  are (`keyLabel()`, where the app runs). The menu's labels are English: give a `menu` of
  your own for others. What is copied is the plain text: a wrapped line has no line break.
- A click elsewhere takes the selection away, after the click's handler ran: a Copy button can call `text:copy()`.
- A click on selectable text in a clickable `Card` clicks the card, a click on a link chooses the link; a drag from there
  selects and clicks neither.
- Under a finger a drag scrolls, as everywhere. A long press (half a second) selects the word, a drag that goes on from it
  selects more, and the menu opens when the finger lifts. There are no handles to change a selection afterwards.
- A text that changes keeps its selection while the text up to the selection's end stays the same (a log that grows).

The selection is one `Text`'s: it doesn't go on into the next element, and selecting in one clears another's. For a long
passage, use one `Text` (line breaks, `spans`). Only what is in view is drawn, so a hundred thousand characters in a
`ScrollView` are fine; the text is laid out once for a width. With the [`textshaping`
feature](features.md#textshaping) it is shaped as plain text is: a joined emoji (a family, a flag, a skin tone, a
keycap) is one glyph, and a drag, a double click, Shift + an arrow and a copy take it whole, never a piece of it.

```lua
local info
info = Text { "Build 4711, commit 1a2b3c", selectable = true, menu = Menu {
    MenuItem { "Kopieren", onClicked = function() info:copy() end },
    MenuItem { "Alles markieren", onClicked = function() info:selectAll() end } } }
```

### Icon

An icon, of the design's icon pack or another the app links ([Icons](theming.md#icons)).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `icon` | icon | `""` | Positional. The glyph: `Icon { "home" }`. |
| `size` | number | `24` | Size (dp). Below a pixel nothing is drawn; the glyph is drawn at most 1024 pixels tall. The item is the square drawn: at most 1024 pixels, and empty for a size that isn't positive (or NaN). |
| `color` | color | — | Tint. Unset: `onSurfaceVariant`. |

### Image

A PNG or JPEG image from the app's [resources](lua-api.md#resources), or a [file of the user's](#a-picture-of-the-users),
decoded once per name (stb_image) and drawn as a texture. It's drawn at its natural size times the DPI scale (one image pixel per dp) unless
`width`/`height` are set, so it stays sharp only up to its pixel size. When the file changes in a directory mount
(dev builds), the image is decoded again within half a second, without a script reload.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `source` | string | `""` | Positional. A resource name: `app:/img/logo.png`, or relative (`logo.png`, `../img/x.jpg`) to the folder of the script that created the `Image` (a relative name from a binding too). Or a file of the user's: its full path (`"C:/photos/a.jpg"`), on Android a `content://` address ([the rule](lua-api.md#a-file-of-the-users-as-a-source)). Empty: nothing is drawn and no space is taken. |
| `width`, `height` | size | `0` | *Raw.* Unset: the natural size times the DPI scale. Only one set: the other follows the image's aspect ratio. Fill values work. |
| `fillMode` | `"stretch"` \| `"fit"` \| `"crop"` \| `"tile"` | `"stretch"` | How the image fills its size when the aspect ratios differ: stretched; scaled to fit inside, centered; scaled to cover, centered and cut off; repeated at its natural size from the top left. An unknown name is reported (with the names) and the image keeps its fill mode. |
| `rounding` | number | `0` | Corner radius (dp), as a `Rectangle`'s or a `Card`'s. With `fit`, the corners of the drawn image; not applied to `tile`. `rounding` = half the size and `crop` make a circle. |
| `tint` | color | — | Multiplies the pixels (`"primary"`, `"#FFFFFF80"`); its alpha multiplies the opacity (the [common](#common-props) `opacity`, which fades an `Image` like any element). |
| `smooth` | bool | `true` | `false` samples the nearest pixel (pixel art, scaled-up icons) instead of filtering. |
| `alt` | string | `""` | The line of text a [terminal](terminal.md#what-doesnt-show) shows in place of the image, cut at `width` when that is set; without it the image takes no space there. A window doesn't show it. |
| `status` | `"loading"` \| `"ready"` \| `"error"` \| `"none"` | `"loading"` | *Read-only* (`ImageStatus`). `"ready"`, `"error"` (missing or undecodable file), `"none"` (no source), or `"loading"` before the first render and while the file decodes. Decoding starts on the first render that needs it and runs on the background pool, so a large image doesn't stall the UI; the image takes no size until it is ready (set `width`/`height` to reserve its space), and `onStatusChanged` fires when it is. |
| `implicitWidth`, `implicitHeight` | number | `0` | *Read-only.* The image's size in pixels (dp at its natural size); 0 until it's ready. |

Images are PNG or JPEG, at most 16384 pixels on a side and 256 MiB of pixels (4 bytes each, 8192 x 8192:
`maxImageBytes`); a larger one is undecodable, found from its header before anything is decoded. On a
device whose textures can't be that long (some phones and browsers: 4096 or 8192 pixels) a longer one is an error too. A
missing or undecodable file is told by `onError`, and drawn as a
placeholder, 48dp unless sized, by the skin (`Skin::brokenImage`): under Material a `surfaceContainerHighest` box
with a broken-image icon, under Fluent the standard control fill. A file that may be fine but couldn't be loaded at that
moment (no memory for it, held by another program) is tried again after 1, 5 and 25 s; its `status` turns from `"error"` to
`"ready"` when that works.

A JPEG that is stored on its side or mirrored, as phones' cameras do it, is shown upright, in all 8 ways its EXIF orientation
can say. `implicitWidth` and `implicitHeight` are the upright picture's. An orientation in a PNG is ignored.

| Method | Notes |
|---|---|
| `reload()` | Reads the file again, for one that was replaced under the same name. What is shown stays until the new one is there (or an error, when it is gone or broken). |

**Signals:** `onError(self, message)` when the source can't be shown (`image 'app:/logo.png' not found`): once, until it
was shown in between or the message is another. Without an `onError` the message is reported as a script error, in the
error overlay, in a shipped app too: right for the app's own pictures, whose names are the script's, while a file of the user's
may be gone at any time, so give its `Image` an `onError`. `onStatusChanged(self, status)`,
`onImplicitWidthChanged(self, w)`, `onImplicitHeightChanged(self, h)`

```lua
Image { source = "img/avatar.jpg", width = 96, height = 96, fillMode = "crop", rounding = 48 }
Image { source = "app:/banner.png", width = "fill", height = 160, fillMode = "crop", rounding = 12,
        onError = function(self, message) print("no banner: " .. message) end }
```

#### A picture of the user's

A photo that was picked, dropped on the window or [saved to the gallery](lua-api.md#saving-to-the-gallery) is shown by its address:

```lua
local lastPhoto = "last_photo.txt"
local shown = state { photo = ui.storage.read(lastPhoto) or "" } -- also after the app started again

local keepPhoto = async(function()
    local item = await(saveToGallery(await(camera:capture())))
    shown.photo = item.path                 -- "C:/Users/.../IMG_1.jpg", "content://media/..."
    ui.storage.write(lastPhoto, item.path)
end)

local openPhoto = async(function()
    shown.photo = await(pickFile { filters = { { name = "Pictures", extensions = { "jpg", "jpeg", "png" } } } }) or shown.photo
end)

Image { source = function() return shown.photo end, width = 96, height = 96, fillMode = "crop", rounding = 8,
        onError = function() shown.photo = "" end } -- deleted since
```

- **It is kept in memory at about the size it is shown at**: a photo of 12 megapixels (48 MB) in 96 x 96 dp takes under
  a megabyte. It is made smaller by a half, a quarter, an eighth..., so that there is still a pixel for every one on screen. Shown larger
  later, it is read again, and the smaller one is drawn until then; shown smaller for 30 s (`imageCacheIdleSeconds`), it is made
  smaller again. With neither `width` nor `height`, or with `"tile"`, it is kept whole: give a photo a size.
- **To be made smaller it is decoded whole first**, on another thread: a photo of 50 megapixels takes over 300 MB
  for that moment, and two may be decoded at once. In a browser, which has no other threads here, a large one holds up the page.
- **The largest** is the limit above: 256 MiB of pixels, 64 megapixels (a progressive JPEG: 32), 16384 on a side, and
  a file of 256 MB. A larger one is an error that says so. One longer than the device's textures is made smaller, not
  refused as a resource is.
- **A file isn't watched.** One that was replaced is read again when an `Image` starts to show it (a new `Image`, or
  a `source` that was another) and its time or size changed; an `Image` that shows it all the time is told by `reload()`. So is one
  that failed: it isn't tried again by itself unless it was only held at that moment.
- **What isn't a picture** is found by its first bytes: a video of gigabytes given by mistake isn't read.
- **PNG and JPEG alone**: not HEIC or AVIF, as some phones save photos, nor WebP or GIF.

### Link

A clickable text link (`bodyLarge`) that opens a URL in the browser. For a link inside a sentence, see
[Rich text](#rich-text).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Positional. Label. |
| `url` | string | — | URL to open. Unset: `text`. |

### Divider

A 1dp `outlineVariant` line across the available width (Fluent: `neutralStroke2`), or with `orientation = "vertical"`
a 1dp wide line down its height, between the items of a `Row`; or, with a `text`, a label followed by a rule.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Positional. With text, a labeled divider: the text in `titleSmall` `onSurfaceVariant` followed by a rule, across the width (the insets and `orientation` don't apply). |
| `inset`, `insetEnd` | number | `0`, `0` | Start and end insets (dp), on the plain rule; vertical: the top and bottom ones. |
| `orientation` | `"horizontal"` \| `"vertical"` | `"horizontal"` | `"vertical"`: a vertical rule, 1dp wide, `height` high; `width` doesn't apply. It doesn't fill a `Row`'s width as a horizontal one does. |
| `width` | size | `0` (fill) | *Raw.* The plain rule's width. |
| `height` | size | `0` (24dp) | *Raw.* A vertical rule's height: fixed or `"fill"` (a `Row` doesn't stretch it to its own height: give it the row's). |

```lua
Row { spacing = 12, Text { "Draft" }, Divider { orientation = "vertical", height = 20 }, Text { "Saved" } }
Divider { "Advanced" }
```

### Spacer

Empty space.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `width`, `height` | size | `0` (1px) | *Raw.* Fixed space, or `"fill"`: in a `Row`, a fill width is a share of the remaining width (`Row { Text { "Left" }, Spacer { width = "fill" }, Text { "Right" } }`). |

### Rectangle

A filled rectangle with rounded corners and an optional border: a swatch, a bar, a dot, a background. It is the same
under every design, and has no window, padding or shadow: for a shape without content use it, not a `Card`, which opens
an ImGui child window each (it shows when there are hundreds).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `width`, `height` | size | `0` (nothing) | *Raw.* Fixed or `"fill"`. Unset or `0` it is 0 wide or high and nothing shows, so a bar whose bound `width` comes to 0 is empty. |
| `color` | color | `primary` | The fill. |
| `rounding` | number | `0` | The corner radius (dp), at most half the smaller side: a large one gives a pill, or a circle when the sides are equal. |
| `borderWidth` | number | `0` | The border's width (dp; 0: none). It lies inside the size, the fill inside it. At least a pixel. |
| `borderColor` | color | `outlineVariant` | The border's color. |

```lua
Rectangle { width = 16, height = 16, rounding = 4, color = "tertiary" }                 -- a swatch
Rectangle { width = 12, height = 12, rounding = 6, color = "error", tooltip = "Busy" }  -- a dot
Rectangle { width = 80, height = 32, rounding = 999, color = "#00000000", borderWidth = 2, borderColor = "outline" }
Rectangle { width = function() return 200 * s.share end, height = 8, rounding = 4, transition = { width = 200 } }
```

Its numbers and colors ease with a [`transition`](#transitions), and the common props work as on any visual element
(`onClicked`, `hovered`, `offsetX`, `scale`, ...; the rect takes the pointer, the rounded-off corners included). It takes
no children (they are ignored): put them over it in a [`Box`](#box) with a `height`:

```lua
Box { width = 200, height = 48, Rectangle { width = "fill", height = "fill", rounding = 8, color = "secondaryContainer" },
      Text { "Over it", anchor = "center" } }
```

---

## Buttons and selection controls

Every clickable control (these, and `ListItem`, `Section`, `NavigationItem`, `TabBar` tabs, `SegmentedButton`
segments, `ComboBox`, `ColorPicker`, a snackbar's action) takes part in keyboard navigation under every design: Tab
and the arrow keys move the focus to it, Space or Enter activates it (the same signal as a click), and while the
focus came from the keyboard it shows its design's focus indicator (Material's `secondary` ring, Fluent's focus
rectangle). Escape, where it has nothing to close, drops the focus, and Tab goes on from where it was. When the control
with the focus is gone, hidden or disabled, Tab starts again at the window's first control, Shift+Tab at its last.
While the indicator shows, Space and Enter press the control even where the app has a [`Shortcut`](#shortcut) on them;
after a click the `Shortcut` comes first.

### Button

A button: 40dp high in Material, 32dp in Fluent, one row in a terminal. Its height, corners, padding, icon size and
outline follow the theme's [tokens](theming.md#tokens-under-material); the sizes below are Material's defaults.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Positional. Label (`labelLarge`). |
| `variant` | `"filled"` \| `"tonal"` \| `"outlined"` \| `"text"` \| `"elevated"` \| `"fab"` | `"filled"` | How much it stands out. `fab` is a `primaryContainer` FAB: with empty `text` a 56dp square, otherwise an extended FAB. |
| `icon` | icon | `""` | Leading icon (18dp, or 24dp on a FAB). |
| `font` | string | `""` | The label's [font](theming.md#fonts), as on `Text` (an undeclared name draws in the style's face and is logged once). |
| `width` | size | `0` (natural, at least 48dp) | *Raw.* |
| `height` | size | `0` (40dp, FAB 56dp) | *Raw.* |
| `menu` | element | — | *Raw.* A [`Menu`](#menu) opened on click. |

**Signals:** `onClicked(self)`.

### IconButton

A 40dp icon container (`controlHeight`) with a 48dp touch target.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `icon` | icon | `""` | Positional. Icon name: `IconButton { "menu" }`. |
| `checkedIcon` | icon | — | Icon while checked. Unset: the normal icon. |
| `variant` | `"standard"` \| `"filled"` \| `"tonal"` \| `"outlined"` | `"standard"` | |
| `checked` | bool | `false` | **two-way.** If the prop is present at all, the button is a toggle with selected and unselected looks, and a click flips it. |
| `color` | color | — | Icon tint. Unset: the variant's. |
| `menu` | element | — | *Raw.* A [`Menu`](#menu) opened on click. |

**Signals:** `onClicked(self)` (after a toggle flipped `checked`).
**Two-way:** `checked` (toggles).

### Checkbox

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Positional. Label. |
| `checked` | bool \| `"mixed"` | `false` | **two-way.** `"mixed"` is the indeterminate state (some of what the box stands for is checked): Material 3's dash in the filled box, Fluent's filled square in a brand outline. A click writes `true` from `"mixed"` (as Fluent and the web do) and from `false`, `false` from `true`. Another string is reported. |

**Two-way:** `checked`. A click's new value (`true` after a click from `"mixed"`) reaches
`onCheckedChanged(self, checked)`.

```lua
-- A "select all" box: mixed while some are picked.
local s = state { a = true, b = false }
Checkbox { "All", checked = function()
    if s.a and s.b then return true elseif s.a or s.b then return "mixed" end
    return false
end, onCheckedChanged = function(_, on) s.a, s.b = on, on end }
```

### Switch

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Positional. Label. |
| `checked` | bool | `false` | **two-way.** |
| `showIcons` | bool | `true` | The check / close icons in the handle. |

**Two-way:** `checked`. A click's new value reaches `onCheckedChanged(self, checked)`.

### RadioButton

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Positional. Label. |
| `checked` | bool | `false` | **two-way.** Set to `true` when clicked. Without a `group` it's never set back to `false`. |
| `group` | any value | — | *Lua side, read when the element is created.* RadioButtons with the same `group` act as one group: clicking one writes `checked = false` to the others (through their `bind`s; a function binding is left alone). A `MenuItem` with the same `group` is a member too. |

**Signals:** `onClicked(self)` (after `checked` and the group were updated).
**Two-way:** `checked`.

```lua
-- The group keeps plain `checked` values exclusive:
RadioButton { "Small", group = "size" }
RadioButton { "Medium", group = "size", checked = true }

-- Or derive `checked` from state (no group needed):
local s = state { size = "m" }
RadioButton { "Small", checked = function() return s.size == "s" end, onClicked = function() s.size = "s" end }
RadioButton { "Medium", checked = function() return s.size == "m" end, onClicked = function() s.size = "m" end }
```

### RadioGroup

A list of radio buttons, one per option.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `options` | list of options | `{}` | The options ([choosing by value](#choosing-by-value)). An option's `icon` isn't drawn. |
| `value` | string, number or boolean | `nil` | **two-way.** The selected option's value. `nil`, or a value no option has: no button is selected. |
| `orientation` | `"vertical"` \| `"horizontal"` | `"vertical"` | `"horizontal"` lays the options out in a row (16dp apart). |

**Signals:** `onValueChanged(self, value)` when another option is picked.
**Two-way:** `value`.

```lua
local s = state { size = "m" }
RadioGroup {
    options = { { "Small", value = "s" }, { "Medium", value = "m" }, { "Large", value = "l" } },
    value = bind(s, "size"),
}
```

### Chip

A chip: a small choice, filter or action, 32dp high (one row in a terminal).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Positional. Label. |
| `variant` | `"filter"` \| `"assist"` \| `"suggestion"` \| `"input"` | `"filter"` | A `filter` chip with `checked` toggles and shows a check while selected. The other variants only report clicks. |
| `checked` | bool | `false` | **two-way** on a `filter` chip. Selected state. If the prop is present at all (a value, a binding or a `bind`), the filter chip is checkable and a click flips it, as an [`IconButton`](#iconbutton)'s; without it the chip only reports clicks. A function binding keeps the value to itself: the chip shows what it returns, and the script changes it in `onClicked`. |
| `icon` | icon | `""` | Leading icon. |
| `dismissible` | bool | `false` | Adds a dismiss button at the end, a button of its own (Material: the input chip's 18dp remove icon; Fluent: v9's InteractionTag dismiss button). Clicking it, or Delete / Backspace while the chip has the keyboard focus, emits `onDismissed`, not `onClicked`. The chip stays until the handler removes it. |

**Signals:** `onClicked(self)` (for every variant; after a checkable chip flipped `checked`), `onDismissed(self)`.
**Two-way:** `checked` (checkable filter chips). A click's new value reaches `onCheckedChanged(self, checked)`.

```lua
Row { spacing = 8,
    Repeater { model = { "lua", "cpp" }, delegate = function(tag)
        return Chip { tag, checked = bind(sel.tags, tag) }
    end },
}

-- Tags the user can remove:
local tags = state { list = { "lua", "cpp" } }
local function without(list, tag)
    local out = {}
    for _, t in ipairs(list) do if t ~= tag then out[#out + 1] = t end end
    return out
end
Row { spacing = 8,
    Repeater { model = function() return tags.list end, delegate = function(tag)
        return Chip { tag, variant = "input", dismissible = true,
                      onDismissed = function() tags.list = without(tags.list, tag) end }
    end },
}
```

### SegmentedButton

| Prop | Type | Default | Notes |
|---|---|---|---|
A row of joined buttons, one per option, one of them selected.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `options` | list of options | `{}` | The segments ([choosing by value](#choosing-by-value)). An option's `icon` shows on its segment while it isn't selected; the selected segment shows a check instead. |
| `value` | string, number or boolean | `nil` | **two-way.** The selected segment's value. `nil`, or a value no option has: no segment is selected. |
| `width` | size | `0` (natural) | *Raw.* |

**Signals:** `onValueChanged(self, value)` when another segment is picked.
**Two-way:** `value`.

```lua
local s = state { sort = "name" }
SegmentedButton {
    options = { { "Name", value = "name", icon = "sort" }, { "Date", value = "date", icon = "calendar" } },
    value = bind(s, "sort"),
    onValueChanged = function(self, sort) refresh(sort) end,
}
```

### ListItem

A list item of one line (56dp in Material, 40dp in Fluent, one row in a terminal) or two (72dp, 56dp, two rows).
Material's layout: 16dp at the sides, a 24dp leading icon with 16dp
after it, the headline on a 24dp line and the supporting text on a 20dp line, centered in the row.

The headline and the supporting text get the room the leading icon, the trailing icon and the trailing text leave,
16dp from the trailing text (Fluent: the `gap` token), and are cut with an ellipsis when longer. When the room is
tight the trailing text yields first: the headline keeps at least 64dp (or its whole width when shorter), the trailing
text is cut with an ellipsis to make that room, and below 32dp it is dropped and the headline takes its place. Icons
keep their size.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | Positional. Headline (`bodyLarge`). |
| `supportingText` | string | `""` | Second line; makes the item two-line. |
| `spans` | (string \| `TextSpan`)[] | `{}` | The headline as parts with a look of their own, in place of `text`: the same parts as a `Text`'s ([Rich text](#rich-text)). |
| `supportingSpans` | (string \| `TextSpan`)[] | `{}` | The second line as parts, in place of `supportingText`; makes the item two-line. |
| `icon` | icon | `""` | Leading icon. |
| `trailingText` | string | `""` | Trailing label (`labelSmall`). Cut, then dropped, before the headline is cut below 64dp (above). |
| `trailingIcon` | icon | `""` | Trailing icon; with an `onTrailingClicked` a button. |
| `selected` | bool | `false` | Selected look. |
| `width` | size | `0` (fill) | *Raw.* |

**Signals:** `onClicked(self)`, `onTrailingClicked(self)`.

With an `onTrailingClicked` the trailing icon is a button of its own (remove from the list, more): it has its own hover
and focus indicator, a click on it doesn't run `onClicked`, and Tab goes from the item to it, where Space or Enter press
it. The item keeps its size, and the button takes its end: the icon with the padding around it, over the row's height.
Without a handler the icon is a part of the item. The handler is given with the item; one set later doesn't make a button.
A UI test clicks it as the item's [part](ui-tests.md#finding-elements) `"trailing"`: `t:click({ id = "song", part = "trailing" })`.

```lua
ListItem { song.title, trailingIcon = "close",
           onClicked = function() play(song) end,
           onTrailingClicked = function() remove(song) end }
```

The headline and the second line in parts, as a [`Text`](#rich-text)'s:

```lua
ListItem { spans = { "main ", { "↑2", color = "primary", bold = true } },
           supportingSpans = { { "M", background = "tertiaryContainer" }, " src/app.lua" } }
```

They are cut with an ellipsis as the plain text is, a part without a `color` takes the item's (the selected and the
disabled look's too), and a part's own `color` stays. A `link` part looks like a link, but a click is the item's.

---

## Value inputs

### Slider

A slider, 44dp high in Material, 32dp in Fluent, one row in a terminal. A value label appears above the handle while you
drag (in a terminal, in the track, also while it has the keyboard focus). With the keyboard focus (Tab, or a click),
Left/Right move it by `stepSize` (a hundredth of the range when continuous), PageDown/PageUp by a tenth
of the range in whole steps, Home/End to `min`/`max`; each key press emits `onValueChanged` like a drag. Up/Down and Tab move
the focus on; Space or Enter don't change the value. An app's [`Shortcut`](#shortcut) on one of these keys comes before
a slider that was clicked, not before one whose focus ring shows; Space and Enter are always the `Shortcut`s'.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `value` | number | `0` | **two-way.** Kept as a double end to end and written back only when the user moves the slider, so a bound `0.1` stays `0.1`. A stepped value is `min + k * stepSize` without binary noise (three steps of `0.1` are `0.3`), at most the last whole step in the range (`max = 1, stepSize = 0.4` ends at `0.8`); with an integral `stepSize` it is an integer. |
| `min`, `max` | number | `0`, `1` | Range. An empty range (`min >= max`) or one that isn't finite (an infinite or NaN bound, or bounds too far apart for a double) leaves the value alone. |
| `stepSize` | number | `0` | `0` (or below, or not finite) means continuous. Tick marks are drawn when there are at most 40 steps, at least 4dp apart: a short slider with many steps has none, and still stops at each. |
| `format` | printf string \| function | — | Value label. A function gets the value and returns the text (below). Unset: `"%.0f"` if `stepSize >= 1`, else `"%.2f"`. Exactly one `%f`, `%e` or `%g` conversion (flags, width and precision allowed), plus any `%%`. Anything else is reported once and replaced by `"%.2f"`. |
| `width` | size | `0` (fill) | *Raw.* |

A `format` function makes labels printf can't. It runs while the label shows, and is always the format itself, never a
binding. An error in it, or a result that isn't a string, is reported, and the unset format shows.

```lua
Slider { value = bind(s, "position"), max = 300,
         format = function(seconds) return ("%d:%02d"):format(seconds // 60, math.floor(seconds % 60)) end } -- 1:05
```

**Signals:** `onValueChanged(self, value)` while the user changes the value, `onReleased(self, value)` when the handle is
released after the drag or click changed the value (a click on the current value emits neither). Disabling the slider
while it is dragged releases it; one hidden while it is dragged calls `onReleased` when it shows again.
**Two-way:** `value`.

The mouse moves by whole pixels, so a continuous slider gives as many values as its track has pixels, evenly from `min`
to `max`; a short one can't give each hundredth of the range. Where the user should be able to set round values, give
it a `stepSize`.

Inside a scroll view, a finger on the slider waits until it is clear whether the drag scrolls: a drag along the
view's scroll direction scrolls and leaves the value, a drag across it moves the handle, and a tap sets the value
when the finger lifts. A mouse or a pen drags at once, as anywhere.

### SpinBox

A numeric field (56dp) with decrement and increment icon buttons. Typed in on a phone, it brings up a number pad, with
a decimal point when `decimals` > 0 and a minus key, and its action key is Done
([the on-screen keyboard](#the-on-screen-keyboard)).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `value` | number | `0` | **two-way.** Clamped to the range when the user changes it. Typed text that isn't a finite number (`nan`, `inf`) is dropped: the value stays. `onValueChanged` fires only when the user actually changed it. |
| `min`, `max` | number | `-1e9`, `1e9` | Range. With `min > max` the range is empty and the buttons don't clamp. |
| `stepSize` | number | `1` | Button step, added to the value as it is and without binary noise (ten steps of `0.1` from `0` are `1`, three down from `0.3` are `0`). A negative step is taken as its magnitude (the up button still goes up); `0`, NaN or an infinity as `1`. |
| `decimals` | integer | `0` | Shown decimals, clamped to 0..15. |
| `label` | string | `""` | Floating label, cut before the step buttons as on [`TextField`](#textfield--textarea). |
| `variant` | `"filled"` \| `"outlined"` | `"filled"` | `FieldVariant`. An unknown name is reported. |
| `required` | bool | `false` | The label's asterisk, as on [`TextField`](#textfield--textarea). |
| `labelPosition` | `"top"` \| `"side"` | `"top"` | The label's side, as on [`TextField`](#textfield--textarea). |
| `width` | size | `0` (200dp) | *Raw.* |

**Signals:** `onValueChanged(self, value)` when the user changes the value (typing or the buttons).
**Two-way:** `value`.
**Typing** (imlui's own [text editor](#textfield--textarea), its keys, selection, undo and input method's composition):
the whole number is selected when the editing begins, and what is typed is read when it ends (Enter, Tab, a click
elsewhere, the window losing the focus), not while it is typed; Escape puts the value's text back. Only what a number
is written with can be typed: digits, a decimal point (`,` is read as one), `+`, `-` and an exponent's `e`. The
number at the text's start is taken (`12abc` is 12, as it was); a text without one leaves the value as it was.

### TextField / TextArea

A text field with a label (Material: 56dp, `controlHeight` + 16dp, see [tokens](theming.md#tokens-under-material),
the label floating; Fluent: 32dp, a terminal: one row, the label a line above). `TextArea` extends `TextField`: the same props and signals,
multi-line (a terminal: a row a line), with `wrap`, but for the single-line ones, which it doesn't have:
`placeholderText`, `imeAction`, `arrowKeys`, `onAccepted` and `onArrowPressed`. Clicking anywhere in the container (but the trailing icon) focuses the input.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `text` | string | `""` | **two-way.** Content. A NUL character (`"\0"`) ends it: the rest is left out, and reported. |
| `label` | string | `""` | Floating label. One wider than its room is cut with an ellipsis: under Material the room ends where the text does (before the trailing icon), at rest and floating, and while it moves between the two the cut follows its size; the `required` asterisk stays after the cut, and an outlined field's notch is as wide as what is drawn. Fluent's label is cut with an ellipsis at the field's width (above the box) or at its column's less the 12dp gap (`labelPosition = "side"`), the terminal's at the field's columns; in each look a `required` label keeps its asterisk after the cut. |
| `placeholderText` | string | `""` | Hint, shown while focused (or always if there's no label). **Not on a `TextArea`.** |
| `variant` | `"filled"` \| `"outlined"` | `"filled"` | `FieldVariant`. An unknown name is reported. |
| `icon`, `trailingIcon` | icon | `""` | The icons before and after the text. The trailing icon is clickable. |
| `supportingText` | string | `""` | Helper text below. Error-colored while `error` is set. |
| `error` | bool | `false` | Error colors. |
| `required` | bool | `false` | Marks the field as required: an asterisk after the `label` (Material 3: `Label*` in the label's color; Fluent: v9's red asterisk 4dp after it). Only the look: nothing checks the value. No label, no asterisk. A label cut to its room keeps the asterisk after the ellipsis, as after a whole label (Material `Lab…*`, Fluent `Lab…` and the red `*` 4dp after, the terminal `Lab… *`); only the asterisk when not even an ellipsis fits before it. |
| `labelPosition` | `"top"` \| `"side"` | `"top"` | `LabelPosition`. `"side"`, in Fluent: v9's horizontal Field, the `label` at the left in a column a third of the field's width, the box and `supportingText` in the rest (the column stays without a label, so such fields line up). The natural width is the box's and the column. Material keeps its label in the field and ignores it. An unknown name is reported. |
| `password` | bool | `false` | Masks the input and adds a visibility toggle, unless `trailingIcon` is set. |
| `readOnly` | bool | `false` | |
| `inputType` | `"text"` \| `"number"` \| `"decimal"` \| `"email"` \| `"url"` \| `"phone"` | `"text"` | `InputType`: the phone's [on-screen keyboard](#the-on-screen-keyboard) for the field: a number pad (`"decimal"`: with a decimal point and a minus key), an e-mail or URL keyboard, a phone dial pad. With `password`, a password keyboard (a PIN pad for the number types), visible while the password is revealed. A hint for the keyboard only: what is typed isn't checked, and a desktop ignores it. |
| `capitalize` | `"none"` \| `"sentences"` \| `"words"` \| `"characters"` | unset | `Capitalize`: which letters the keyboard capitalizes. Unset: `"sentences"` for `"text"`, `"none"` for the other types and passwords. |
| `autocorrect` | bool | unset | Whether the keyboard corrects and suggests words. Unset: on for `"text"`, off for the other types and passwords. |
| `imeAction` | `"done"` \| `"next"` \| `"search"` \| `"go"` \| `"send"` | unset | `ImeAction`: the keyboard's action key, which accepts the field as Enter does (`onAccepted`). `"next"` then moves the focus to the next text field (one that isn't read-only or disabled; none after it: the editing ends), the keyboard staying up; Enter does the same on a desktop. The others end the editing, and the keyboard goes down. Unset: the keyboard's own key. **Not on a `TextArea`,** whose Enter types a new line. |
| `arrowKeys` | bool | `false` | The plain arrow keys (no modifier) call `onArrowPressed` while the field is edited, instead of moving the caret or the keyboard focus: for a search field that moves the selection in the results under it. Home, End, and the arrows with Shift or Ctrl still move the caret. **Not on a `TextArea`.** |
| `maxLength` | integer | unset | At most this many characters typed or pasted, counted as Unicode code points, as `utf8.len` counts them (`"é"` is one, `"日"` one, an emoji one, but an accent typed as a combining mark is a character of its own, and an emoji made of several, a flag or a family, is several). A paste is cut to fit, at a character's start (a letter isn't cut from its accent). A `text` the script sets is shown whole, a longer one too: then typing adds nothing and erasing works, until it fits. Unset (`nil`): no limit. |
| `inputFilter` | function | unset | `function(character) return true end`: whether a character typed or pasted may go in, called for each one as it comes (a string of one code point: a combining mark or a part of an emoji sequence on its own), an input method's when it commits them. `false` or `nil` leaves it out; the rest of a paste goes in. An error is reported (the error overlay) and lets the character in. Not called for a `text` the script sets. It may read the field but not edit it: its `select()`, `undo()` and `redo()` raise an error while it runs. |
| `selectionStart`, `selectionEnd` | integer | `1`, `0` | **two-way.** The selection, in Lua's positions: bytes of `text`, 1-based, inclusive, so `text:sub(f.selectionStart, f.selectionEnd)` is the selected text. Nothing selected: the caret is before `selectionStart`, and `selectionEnd` is `selectionStart - 1` (as `string.find` reports an empty match). Always at a character's start and end (never inside a UTF-8 sequence), within the text. Kept when the editing ends (a field remembers where it was, as an HTML input does), and in a text the script sets (at most at its end). Setting one keeps the other (moved along when they would cross); [`select()`](#textfield--textarea) sets both and the caret's end. The bytes are those of the text as the editor holds it: a `text` the script sets with `"\r\n"` or an invalid UTF-8 sequence counts as `"\n"` and U+FFFD, what an edit writes back (until one, and after Escape, `text` is as the script set it). |
| `canUndo`, `canRedo` | bool | `false` | *Read-only.* Whether `undo()` / `redo()` have something to do: an edit made while the field lives (not only while it is edited), none in a `readOnly` field. |
| `width` | size | `0` (fill) | *Raw.* |
| `height` | size | `0` (`TextArea`: 120dp) | *Raw.* **`TextArea` only;** a single-line field is always 56dp. |
| `wrap` | bool | `true` | **`TextArea` only.** Long lines wrap at the area's width, between words (a word longer than the width is cut). `false`: a line is as long as it is, and the view scrolls sideways to the caret while the area is edited. A `password` never wraps. |

**Signals:** `onTextChanged(self, text)` on every edit, `onAccepted(self, text)` on Enter or the keyboard's action key
(not on a `TextArea`), `onCanceled(self)` when Escape ends the editing (the `text` goes back to what it was when it
began; the field takes that Escape, a [`Shortcut`](#shortcut) doesn't see it),
`onTrailingClicked(self)`, `onArrowPressed(self, direction)` with `arrowKeys` (not on a `TextArea`): `"left"`,
`"right"`, `"up"` or `"down"`, again as a held key repeats, `onSelectionChanged(self, selectionStart, selectionEnd)`
once when the selection or the caret moved (by the user, an edit, `undo()` or a script; not on each frame): a
selection its handler makes is told to the props without calling it again.
**Two-way:** `text`, `selectionStart`, `selectionEnd`. A `text` the script sets while the field is being edited (a
handler, a binding) shows at once, the caret where it was (at most at the end): `onTextChanged = function(self, t)
self.text = t:upper() end` upper-cases as it is typed. A `select()` after it selects in the new text (an inline
completion). Setting the text it already has changes nothing. A text the
script sets starts a new undo history: `canUndo` becomes `false`.
[`focus()`](#focus) starts the editing from a script; while the field is being edited it does nothing.

**Methods:** `select(from, to)`, `undo()`, `redo()`.

- `select(from, to)` selects the bytes `from` to `to` of `text` (1-based, inclusive), the caret after `to`. With
  `from` past `to + 1` it selects `to` to `from` with the caret before `to` (Shift + an arrow then moves that end),
  and `select(n, n - 1)` puts the caret before byte `n` with nothing selected. A position inside a character takes the
  whole character in (the start goes back to its first byte, the end on to its last); positions are clamped to the
  text (`select(1, #f.text)` is everything). A field being edited shows it at once; one that isn't keeps it for its
  next editing: Tab or `focus()` then keeps it instead of selecting all, scrolled into view (a click puts the caret where
  it clicks). A
  password's positions are those of its real text; a read-only field selects too.
- `undo()` takes the last edit back, as Ctrl + Z does (an edit is a run of typing up to a blank or a pause, a paste, an
  erase), and `redo()` does it again, as Ctrl + Y: whether the field is being edited or not, so an Undo button that
  takes the focus from the field works, however long ago the editing ended. The `text` follows, written back and
  with `onTextChanged`, as any edit. Nothing without one (`canUndo`, `canRedo`). The history lives with the field:
  500 edits or 1 MiB of text at most, the oldest dropped first (the cache registry reports it as `textField.sessions`).

```lua
-- An Undo / Redo toolbar over a TextArea: the buttons follow what the area can do.
Row {
    Button { "Undo", icon = "undo", onClicked = function() notes:undo() end, enabled = function() return notes.canUndo end },
    Button { "Redo", icon = "redo", onClicked = function() notes:redo() end, enabled = function() return notes.canRedo end },
}
TextArea { id = "notes", label = "Notes", text = bind(form, "notes") }
-- A PIN: four digits at most, nothing else typed or pasted goes in.
TextField { label = "PIN", password = true, inputType = "number", maxLength = 4,
            inputFilter = function(c) return c:match("%d") ~= nil end }
-- The selection from a script: select the word "world", or put the caret at the end.
greeting:select(7, 11)
greeting:select(#greeting.text + 1, #greeting.text)
```
**Editing** (imlui's own editor, in both): a click puts the caret, a drag selects, a double click selects a word (a
drag after it goes on by words), a triple click selects all (in a `TextArea`, the paragraph), Shift + click extends the
selection. Under a finger a tap puts the caret when the finger lifts, a drag scrolls the view and leaves the caret
where it was, and a long press (half a second) selects the word, as in [selectable text](#text). The keys are ImGui's: Ctrl + arrows by words, Ctrl + Backspace / Delete erase a word,
Ctrl + A, C, X, V, Ctrl + Z to undo and Ctrl + Y or Ctrl + Shift + Z to redo (an undo puts back the selection the edit
replaced); the history lasts as long as the field (`undo()` and `redo()` reach it from a script); Escape putting the text back
and a text the script sets clear it.

**An input method's composition** (Japanese, Chinese or Korean IME, a dead key on some systems) shows in the field,
where it is typed, underlined in the text's color (the part being converted underlined twice as thick), the caret where
the input method puts it; the input method's candidates show under its start. What is being composed isn't the
`text`: no `onTextChanged`, nothing in the undo history, until the input method commits it, which comes as typed text,
one undo step. While it composes the input method has the keys (Enter, Backspace, the arrows are its own); Escape
drops the composition, a second one ends the editing. A click, in the field or elsewhere, Tab or the field ending
drops it too (what SDL does when the text input stops: the composition is canceled, not committed); the press that
does selects nothing by a drag, as the text shifts under it. A password
field doesn't show it (what is committed goes in); a read-only one takes none. Android's keyboards and a phone's
browser send no composition: the word being typed comes in as text, as before.

**Several lines** (a `TextArea`): its lines are the design's line height apart (the body text's, as a `Text`'s lines;
the same whether it is edited or not), and the text scrolls in the area, with a scrollbar when it is longer, the wheel
and a finger (a fling too; at its end the view around it scrolls on). Long lines wrap (`wrap`).

| Key / mouse | In a `TextArea` |
|---|---|
| Enter, Shift + Enter, keypad Enter | A new line. Ctrl + Enter ends the editing (no `onAccepted`: a `TextArea` has none). |
| Tab, Shift + Tab | The next or previous control, as in a single line (a tab isn't typed; a pasted one is kept). |
| Up, Down | A line up or down, as near the same x as it has: over a shorter line and on, the caret comes back to where it started from. Ctrl + Up / Down scroll the view a line, the caret staying. |
| Page Up, Page Down | As many lines as the area shows, the view with them. |
| Home, End | The start or end of the line as it shows (a wrapped line's: End stays on it). Ctrl + Home / End: the text's start and end. |
| Shift + any of them | Extends the selection. |
| a drag | Selects across lines; held above or below the area (or beside an unwrapped one), it scrolls on and selects. |
| a triple click | Selects the paragraph (to its line break); a drag after it goes on by paragraphs. |

Copy and cut need a selection in a `TextArea` (a single line without one copies all of it). On macOS, Cmd + Left /
Right go to the line's ends and Cmd + Up / Down to the text's. Dragging the scrollbar, or a finger scrolling the
area's text, doesn't end the editing. An area keeps where it is scrolled when the editing ends and when it begins again.

```lua
-- A search field that keeps the focus while the arrows and Enter work on the results.
TextField { id = "search", icon = "search", text = bind(s, "query"), arrowKeys = true,
            onArrowPressed = function(_, direction) moveSelection(direction) end,
            onAccepted = function() open(s.selected) end }
Shortcut { "Ctrl+F", onActivated = function() search:focus() end }
TextField { id = "nameField", label = "Name", icon = "person", text = bind(form, "name"),
            onAccepted = function(_, text) submit(text) end }
TextArea { label = "Notes", height = 160, text = bind(form, "notes") }
-- A sign-in form on a phone: an e-mail keyboard with Next, then a password keyboard with Done.
TextField { label = "E-mail", inputType = "email", imeAction = "next", text = bind(form, "email") }
TextField { label = "Password", password = true, imeAction = "done", onAccepted = function() signIn() end }
TextField { label = "Amount", inputType = "decimal" }
```

### ComboBox

A field with a list to choose from: a text field's look, with the menu anchored below.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `options` | list of options | `{}` | The options ([choosing by value](#choosing-by-value)). An option's `icon` shows in the menu. |
| `value` | string, number or boolean | `nil` | **two-way.** The selected option's value. `nil`, or a value no option has: nothing is selected and the field is empty. |
| `label` | string | `""` | Floating label, cut before the arrow as on [`TextField`](#textfield--textarea). |
| `icon` | icon | `""` | The icon before the selected option. |
| `supportingText` | string | `""` | |
| `variant` | `"filled"` \| `"outlined"` | `"filled"` | `FieldVariant`. An unknown name is reported. |
| `error` | bool | `false` | |
| `required` | bool | `false` | The label's asterisk, as on [`TextField`](#textfield--textarea). |
| `labelPosition` | `"top"` \| `"side"` | `"top"` | The label's side, as on [`TextField`](#textfield--textarea). |
| `width` | size | `0` (240dp) | *Raw.* |

**Signals:** `onValueChanged(self, value)` when another option is picked.
**Two-way:** `value`.

```lua
local s = state { size = "Medium" }
ComboBox { label = "Size", options = { "Small", "Medium", "Large" }, value = bind(s, "size") }
```

### ColorPicker

A swatch with the hex value. Clicking it opens a picker popup: a saturation/value square, a hue bar (an alpha bar
too with `alpha`) and a hex field. A press on the square or a bar picks there and a drag (the mouse or a finger) goes
on picking (a finger's drag is the picker's: the page under the popup doesn't scroll with it); the keyboard reaches the hex field, not the square and bars. The picker is imlui's own, drawn as Dear
ImGui's `ColorPicker4` with a hue bar was (the right-click menu ImGui's had, to switch to a hue wheel, is gone). Part of the
`colorpicker` [feature](getting-started.md#optional-features): a program has it when its build names
`FEATURES colorpicker`; elsewhere `ColorPicker` raises "the colorpicker feature isn't linked". Each skin draws it with
its color field look (Material's, Fluent's, or for a skin without one the neutral look: the skin's own text field
showing the hex value with the swatch at its end; [Feature looks](extending.md#feature-looks)).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `color` | color | — | **two-way.** Any color spec; written back as `"#RRGGBB"` (`"#RRGGBBAA"` with alpha). Unset shows white. |
| `label` | string | `""` | Material shows it in the field, above the hex value: one wider than the field is cut with an ellipsis before the palette icon. Fluent's sits above the box (`labelPosition`), cut with an ellipsis at the field's width, as its other fields' labels. A `required` label keeps its asterisk after the cut. |
| `alpha` | bool | `false` | Adds an alpha bar. Without it the color stays opaque, also when the hex field gets `#RGBA` or `#RRGGBBAA`. |
| `required` | bool | `false` | The label's asterisk, as on [`TextField`](#textfield--textarea). |
| `labelPosition` | `"top"` \| `"side"` | `"top"` | The label's side, as on [`TextField`](#textfield--textarea). |
| `width` | size | `0` (natural) | *Raw.* |

The hex field applies a whole `#RRGGBB` or `#RRGGBBAA` as you type, and the short `#RGB` / `#RGBA` only when the edit
ends (Enter, or the field loses focus), so typing `#123456` doesn't pass through `#112233` and `#11223344`. The `#`
may be left out there (the field holds hex digits only), unlike in a color spec. A text that isn't a color when the
edit ends stays with the skin's error colors until it is edited (after Enter the field keeps the keyboard), and Escape
puts back the color from before the edit. Under the neutral look the hex field has the keyboard as the popup opens:
Enter on the field, type a color, Enter.

**Signals:** `onColorChanged(self, hex)`.
**Two-way:** `color`.

### DatePicker

A text field for a date that opens a calendar: Material's docked date picker, or Fluent's `DatePicker`. Part of the
`calendar` [feature](getting-started.md#optional-features) with `Calendar` and `TimePicker`: a program has them when
its build names `FEATURES calendar`; elsewhere each raises "the calendar feature isn't linked" (`dateLocale()` is the
core's and works without it). Each skin draws the calendar and the popups with its calendar look (Material's,
Fluent's, or for a skin without one the neutral look: each day the skin's own button, the selected one filled and
today outlined, the days one Tab stop with the arrow keys between them, a day taken at once, the time list the skin's
own menu; [Feature looks](extending.md#feature-looks)). Under every look the field is typed in, in the locale's format
(`dateLocale()`): Enter or leaving the field takes the text, Escape puts the date back, and a text that isn't a date
(or is outside `min` and `max`) shows the error colors and emits `onRejected`. Its icon opens the popup; the neutral
look's is the skin's pack's calendar (`calendar_today`, `event`, ... or a chevron), and with none of those in the pack
the whole field opens it and isn't typed in.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `date` | string | `""` | **two-way.** `"YYYY-MM-DD"` (years 0001 to 9999); `""` is none. Shown as it is when it is outside `min` and `max`. |
| `min`, `max` | string | `""` | The first and the last date that can be picked; `""` for no limit. With a `min` after the `max` none can (the months still turn). |
| `dateEnabled` | function(date) | — | Whether a day between them can be picked: `function(date) return not holidays[date] end`. Called for each day a calendar shows, on each frame it is open, so keep it quick. |
| `label` | string | `""` | The field's label. |
| `placeholderText` | string | — | Shown while the field is focused and empty (always while empty without a `label`). Unset: what to type (`MM/DD/YYYY`, by the locale's format). |
| `supportingText` | string | `""` | Helper text below the field, error-colored while it shows an error. |
| `variant` | `"filled"` \| `"outlined"` | `"filled"` | `FieldVariant`. |
| `error` | bool | `false` | The error colors. The field shows them on its own while its text is rejected. |
| `required` | bool | `false` | The label's asterisk, as on [`TextField`](#textfield--textarea). |
| `labelPosition` | `"top"` \| `"side"` | `"top"` | The label's side, as on [`TextField`](#textfield--textarea). |
| `clearable` | bool | `false` | The user can empty the field, by deleting its text or with the popup's Clear. Without it an emptied text goes back to the value. |
| `editable` | bool | `true` | The value can be typed. `false`: the whole field is a button that opens the popup (which it is for a finger in any case). |
| `locale` | table | — | How this one writes dates and times, over the app's ([`dateLocale`](lua-api.md#datelocalet---locale)'s fields). |
| `width` | size | `0` (280dp) | *Raw.* |

**Signals:** `onDateChanged(self, date)` (picked, typed or cleared), `onRejected(self, text)`.
**Two-way:** `date`.

```lua
local trip = state { from = "2026-12-18", to = "", at = "09:30" }
DatePicker { label = "From", date = bind(trip, "from"), min = os.date("%Y-%m-%d") }
-- A range is two pickers: the second starts where the first ends.
DatePicker { label = "To", date = bind(trip, "to"), min = function() return trip.from end, clearable = true }
TimePicker { label = "Leaving at", time = bind(trip, "at"), minuteStep = 15 }
```

**Dates are strings.** A date is the ISO 8601 text of a calendar day, a time that of a time of day: no instant, so no
time zone can move a birthday to the day before, as with a Unix time. They compare and sort with `<`, work as table
keys, print and save (`ui.storage`, JSON) as they are, and a [binding](lua-api.md#bindt-key--bindgetter-setter) sees
each change, which it wouldn't inside a `{ year, month, day }` table. No date is `""`, not `nil`, so a `state`'s field
can hold it. `os.date("%Y-%m-%d")` is today; `date:match("(%d+)-(%d+)-(%d+)")` takes one apart, and
`os.time { year = y, month = m, day = d + 7, hour = 12 }` through `os.date` counts days. A value that isn't one
(`"2026-02-30"`) is reported as a script error, and the field shows none.

**Typing.** The text is read when the field is left, on Enter and as the popup opens (a field hidden while it is edited,
by a tab switched with a `Shortcut`, reads it when it shows again, unless the value was set to another one meanwhile), in
the order of the locale's format and leniently: any separators (`12/7/26`, `12-07-2026`), none (`12072026`), without a year (this one), with the
month's name (`7 dec`), or as `YYYY-MM-DD`. What isn't a date that can be picked stays in the field with the error
colors and `onRejected` is called; the value stays. Escape brings the value's text back, and so does choosing in the popup, also the value there was. A text edited back to the value's own is no
change, so a format that leaves out the year or the century doesn't lose it. The text the field writes itself is always
read back, in any language; a word that names a weekday and a month (`mar` in Spanish) is taken for what gives a date.

**The popup.** It opens by the field's icon or the Down key, for a finger by a tap anywhere on the field: the on-screen
keyboard would cover what the popup is for. The keyboard focus is on the selected day (else today): the arrows move by
a day and a week, Page Up and Page Down by a month, with Shift by a year, Home and End to the week's ends, Enter or Space picks, Escape
closes; Tab goes through the buttons. The heading opens the months and the years. Material marks a clicked day and
takes it with OK (Enter on a day takes it at once), Fluent takes a click. Today follows the clock (`os.date`), past
midnight too. The popup stays inside the window and its safe area; in a window narrower than 600dp, or opened by touch,
Fluent's days are 44dp instead of 28dp. The looks are in [Theming](theming.md#the-fluent-design).

**In UI tests** its parts have names for [`rectOf`](lua-api.md#element-ids) and [`part`](ui-tests.md#finding-elements): `"open"` (the field's icon);
each day as its date (`"2026-12-24"`), month (`"2026-12"`) and year (`"2026"`); `"previous"`, `"next"`,
`"previousYear"`, `"nextYear"`; the headings `"month"` and `"year"` (Material), `"title"` and `"year"` (Fluent); `"ok"`,
`"cancel"` (Material), `"today"` (Fluent) and `"clear"`. The neutral look has `"previous"`, `"title"`, `"next"` and
`"clear"` (a time list's rows as their time, `"14:30"`, under every look that lists them).

### Calendar

A month's days in the layout, to pick a date: what a `DatePicker` shows in its popup, with its keys and parts
(`FEATURES calendar`, as [`DatePicker`](#datepicker)). A click picks in both designs. It shows the date's month, else today's. It draws no background: put it in a `Card` for one.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `date` | string | `""` | **two-way.** As [`DatePicker`](#datepicker)'s. Another month shows when it is set to one there. |
| `min`, `max` | string | `""` | As `DatePicker`'s. |
| `dateEnabled` | function(date) | — | As `DatePicker`'s. |
| `locale` | table | — | As `DatePicker`'s. |
| `width` | size | `0` (natural) | *Raw.* Wider or narrower cells. |

Natural size: 336 x 392dp (Material), 196 x 255dp (Fluent; 308 x 399dp in a window narrower than 600dp).

**Signals:** `onDateChanged(self, date)`.
**Two-way:** `date`.

```lua
Card { Calendar { date = bind(s, "day"), locale = { firstDayOfWeek = "monday" },
                  dateEnabled = function(date) return not booked[date] end } }
```

### TimePicker

A text field for a time of day (`FEATURES calendar`, as [`DatePicker`](#datepicker)). It opens Material's time input
(a box for the hour and one for the minute, AM and PM) or Fluent's list of times (v9's `TimePicker`).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `time` | string | `""` | **two-way.** `"HH:MM"` or `"HH:MM:SS"` on the 24-hour clock, whatever the locale shows; `""` is none. Written back with the seconds when `seconds` is set. Why a string: [DatePicker](#datepicker). |
| `min`, `max` | string | `""` | The first and the last time that can be picked; `""` for no limit. With a `min` after the `max` none can: a range over midnight isn't one. Without `seconds`, a `min` that has them starts at the next whole minute (`"09:15:30"` at 9:16); a `time` already between the two stays allowed. |
| `seconds` | bool | `false` | Shows and takes seconds too. |
| `minuteStep` | integer | — | The minutes between the times Fluent's list offers (unset: 30) and the neutral look's (unset: 15), and what Up and Down step by in Material's minute box (unset: 1): to its next multiple within the hour, so with 45 to `00` and `45`, and from 60 on to `00`. Any other minute can still be typed. 1 to 1440. |
| `label` | string | `""` | The field's label. |
| `placeholderText` | string | — | Shown while the field is focused and empty (always while empty without a `label`). Unset: what to type (`HH:MM AM`, by the locale). |
| `supportingText` | string | `""` | Helper text below the field, error-colored while it shows an error. |
| `variant` | `"filled"` \| `"outlined"` | `"filled"` | `FieldVariant`. |
| `error` | bool | `false` | The error colors. The field shows them on its own while its text is rejected. |
| `required` | bool | `false` | The label's asterisk, as on [`TextField`](#textfield--textarea). |
| `labelPosition` | `"top"` \| `"side"` | `"top"` | The label's side, as on [`TextField`](#textfield--textarea). |
| `clearable` | bool | `false` | The user can empty the field, by deleting its text or with the popup's Clear. Without it an emptied text goes back to the value. |
| `editable` | bool | `true` | The value can be typed. `false`: the whole field is a button that opens the popup (which it is for a finger in any case). |
| `locale` | table | — | How this one writes dates and times, over the app's ([`dateLocale`](lua-api.md#datelocalet---locale)'s fields). |
| `width` | size | `0` (280dp) | *Raw.* |

**Signals:** `onTimeChanged(self, time)` (picked, typed or cleared), `onRejected(self, text)`.
**Two-way:** `time`.

The time can be typed as `14:30`, `2:30 pm`, `2 pm`, `9` or `930`. It opens, is rejected and is used with the keyboard as
the [DatePicker](#datepicker). In Material's boxes two digits move on to the next one, Up and Down step, A and P choose
the half of the day, Enter takes the time and Escape leaves it. Fluent's list starts at the time (else at the current
one), its Clear above it, always in view. Parts for UI tests: `"open"`; Material's `"hour"`, `"minute"`, `"second"`, `"am"`, `"pm"`, `"ok"`, `"cancel"`;
Fluent's rows by their times (`"14:30"`); `"clear"`.

---

## Progress, data and drawing

### ProgressBar

A bar that shows how far something is (Material: with a gap and a stop indicator).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `value` | number | `0` | 0..1. Clamped; NaN (`done / total` with `total == 0`) shows 0. |
| `indeterminate` | bool | `false` | Animated. |
| `width` | size | `0` (240dp) | *Raw.* |

### CircularProgress

| Prop | Type | Default | Notes |
|---|---|---|---|
| `value` | number | `0` | 0..1. Clamped; NaN shows 0. |
| `indeterminate` | bool | `false` | Spinning. |
| `size` | number | `0` (the design's) | *Raw.* Diameter (dp); not > 0 is the design's: 48dp in Material, 32dp in Fluent, one character in a terminal, running or not. Not a size: `"fill"` doesn't apply. |
| `thickness` | number | `4` | Stroke width (dp). Unset: the design's, 4dp under Material and 3dp under Fluent (v9's medium Spinner). |

### BusyIndicator

An indeterminate circular indicator.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `running` | bool | `true` | While `false`, the space is still reserved. |
| `size` | number | `0` (the design's) | *Raw.* Diameter (dp); not > 0 is the design's: 48dp in Material, 32dp in Fluent, one character in a terminal, running or not. Not a size: `"fill"` doesn't apply. |
| `thickness` | number | `4` | Stroke width (dp). Unset: the design's, 4dp under Material and 3dp under Fluent (v9's medium Spinner). |

### Plot

A line or bar chart with a grid, a gradient area and a hover readout. Part of the `charts`
[feature](getting-started.md#optional-features): a program has it when its build names `FEATURES charts`; elsewhere
`Plot` raises "the charts feature isn't linked". Each skin draws it with its chart look (Material's, Fluent's, or
the neutral one for a skin without; [Feature looks](extending.md#feature-looks)), whose tokens are
`charts.lineWidth`, `charts.areaOpacity` and `charts.barRadius` ([A feature's tokens](theming.md#a-features-tokens)).
In a terminal it is characters, under any skin: the line in braille dots, bars in eighths of a cell, evenly
spaced labels, the readout on a cell column ([Charts and canvas lines](terminal.md#charts-and-canvas-lines)).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `values` | list of numbers | `{}` | Data. A value that isn't finite is a gap: `0/0` (NaN, kept as it is, where a size or position reads it as 0), `math.huge` or `-math.huge`, in a window and in a terminal alike: no point, bar or readout, the line breaks around them, and the automatic range ignores them. A line with more values than the plot has pixel columns is drawn through each column's lowest and highest value, so a long series costs what its width does. The range and those values are worked out when the values change (a new list, not the same one given again) or the plot's size, place or range does, and kept from frame to frame otherwise. |
| `kind` | `"lines"` \| `"bars"` | `"lines"` | An unknown name is reported. |
| `fill` | bool | `true` | Gradient area under lines. |
| `title` | string | `""` | Chart title; `""` for none. |
| `color` | color | — | Series color. Unset: `primary`. |
| `min`, `max` | number | — | Setting either one fixes the range (the other defaults to 0 or 1). Unset: an automatic range, which includes 0 for bars. The axis labels have up to 3 decimals, or as many more as a smaller step needs. |
| `width` | size | `0` (fill) | *Raw.* |
| `height` | size | `0` (160dp) | *Raw.* |

### Table

A data table: a header and selectable rows, inside an outlined card. It can sort its rows, let the user resize its
columns, select several rows, show elements in its cells, and scroll under its header. Part of the `table`
[feature](getting-started.md#optional-features): a program has it when its build names `FEATURES table`; elsewhere
`Table` raises "the table feature isn't linked". Each skin draws it with its table look (Material's, Fluent's, or the
neutral one for a skin without, whose rows are as tall as the skin's list rows; [Feature
looks](extending.md#feature-looks)).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `columns` | list of strings or [columns](#table-columns) | — | *Raw.* A title each, or a table that says more about the column. Nothing is drawn without columns. At most 511 are shown (ImGui's table limit); more are reported as a script error. |
| `rows` | list of rows, or a [C++ list model](lua-api.md#c-list-models) | — | *Raw.* A row is a list of cell values, or a table whose fields the columns' `key`s name. Values are converted to strings (`nil` is empty). Only the rows in view are drawn and read (`ImGuiListClipper`; every row is `rowHeight` tall), so a long table costs what its visible rows do. A row that isn't a table (a `nil` among the rows too) draws empty and is reported as a script error when it comes into view; the rows run to the largest index, so the ones after a `nil` are drawn. |
| `height` | size | unset | *Raw.* Set, the table is that tall and its rows scroll under the header, which stays; the scrollbar is beside the rows only. Unset, it is as tall as all its rows. |
| `width` | size | `0` (fill) | *Raw.* With or without the card. |
| `sortable` | bool | `false` | A click on a header sorts the rows by its column, the next one the other way round. See [Sorting](#sorting-a-table). |
| `sortColumn` | integer | `0` | **two-way.** The column the rows are sorted by; `0`: they are shown in their own order. Works without `sortable` too. |
| `sortDescending` | bool | `false` | **two-way.** From the largest to the smallest. |
| `resizable` | bool | `false` | The user can drag the edge between two headers to resize the columns; a double click on it fits the column to its content. The widths last as long as the element: they aren't saved. |
| `selection` | `"single"`, `"multiple"`, `"none"` | `"single"` | What a click on a row selects: `currentRow`, `selectedRows`, or nothing (`onRowClicked` still comes). |
| `currentRow` | integer | `0` | **two-way.** The selected row; `0` means none. With `selection = "multiple"`, the row clicked last (it isn't highlighted by itself). |
| `selectedRows` | list of integers | `{}` | **two-way.** The selected rows with `selection = "multiple"`, ascending. |
| `key` | `function(row, index) -> key` | — | *Optional, raw.* Keeps the elements the columns' `cell` functions built by key instead of by the row's index, as a [ListView](#listview)'s `key` does. |
| `rowHeight` | number | `52` | Row height (dp). Below 1 it is reported and `1` is used (`52` for NaN or infinity). Unset, the skin may pick its own: Fluent's rows are 44dp (Fluent 2's Table). |
| `border` | bool | `true` | Wraps the table in an outlined card. |

**Signals:** `onRowClicked(self, row)`, after the rows are drawn: the handler may change `rows`.
**Two-way:** `currentRow`, `selectedRows`, `sortColumn`, `sortDescending`.

```lua
Table { columns = { "Name", "Size" }, rows = function() return files end, currentRow = bind(s, "file"),
        onRowClicked = function(_, row) open(files[row]) end }
```

**Several rows.** With `selection = "multiple"` a click selects one row, Ctrl + click adds or removes one, Shift + click
selects the rows from the last one clicked (with Ctrl, in addition to the ones selected), and Ctrl+A selects all while a
row has the keyboard focus. The focused row's Space and Enter select as a click does, with Ctrl and Shift too. An app's
[`Shortcut`](#shortcut) on one of these keys comes before a table that was clicked, not before one whose
focus ring shows. A finger has no Ctrl, so its tap adds or removes a row. The table doesn't change the selection
when `rows` does: after removing rows, set `selectedRows` too.

#### Table columns

| Field | Type | Notes |
|---|---|---|
| `title` | string | The header's label. |
| `key` | string | The field of a row it shows (`row[key]`). Unset: the row's value at the column's place (`row[2]` for the second). |
| `width` | number | Its width (dp). Unset or `0`: it shares what the other columns leave equally with the others without one. With `resizable`, the width it starts with; a changed `width` is used again. |
| `align` | `"start"`, `"center"`, `"end"` | Where the header and the cells go across the column. `"end"` suits numbers. |
| `format` | `function(value, row) -> text` | The text shown for a value. Sorting uses the value itself, so sizes and dates sort right however they are written. Called for each visible row on each frame, so keep it cheap. |
| `cell` | `function(row, index, ids) -> element` | Builds the element shown instead of text; `ids` is the row's own [id scope](lua-api.md#element-ids). `nil`: an empty cell. |
| `sortable` | bool | `false`: a click on its header doesn't sort a `sortable` table. |

Text too long for its column ends in an ellipsis.

```lua
Table {
    height = 400, sortable = true, resizable = true, selection = "multiple", selectedRows = bind(s, "picked"),
    rows = function() return s.files end,
    columns = {
        { title = "Name", key = "name" },
        { title = "Size", key = "size", width = 110, align = "end", format = function(v) return v // 1024 .. " KB" end },
        { title = "Done", key = "done", width = 90, align = "center",
          cell = function(file) return Checkbox { checked = bind(file, "done") } end },
        { title = "", width = 72, sortable = false,
          cell = function(file) return IconButton { icon = "delete", onClicked = function() remove(file) end } end },
    },
}
```

**Elements in cells** are built like a `ListView`'s delegates: when their row first comes into view, then kept while the
row at that index (or with that `key`) is the same; past 256 rows, those shown longest ago are dropped. Sorting keeps
them. They are centered in the row and don't make it taller, so give the table a `rowHeight` they fit in. A control in a cell takes its
own clicks; the rest of the cell selects the row. They are built again when a column's title or `key` changes, or whether
it has a `cell`; the function itself may be a new one on each read (`columns = function() ... end`). A control's handler may
change `rows`, as the delete button's above does: the next frame shows the rows left. A row's cells are the children of
one `Row` (their [`parent`](lua-api.md#selfparent)), the cell of column `c` at index `c` and `false` for a column without
a `cell`.

#### Sorting a Table

Sorting changes the order the rows are **shown** in. `rows` stays as it is, and every index (`currentRow`,
`selectedRows`, `onRowClicked`, a cell's `index`) is the row's place in `rows`, so `rows[index]` is always the row meant.

- Numbers are compared by value and come before text. Text is compared without its case, letter by letter in Unicode's
  order (`"file10"` comes before `"file2"`). `false` comes before `true`. Rows without a value come last both ways, and
  equal rows keep their own order.
- The order follows the rows: a new list, added or removed rows, and a C++ model's changes. A value edited in place moves
  its row in a table of up to 4096 rows; in a longer one it doesn't until `rows` is another list or its length changes
  (or the sort does), since checking them all on each frame would be slow. While a control in a cell is in use (a
  `TextField` being typed in), the order stays.
- For another order (natural numbers in names, a language's own alphabet), give the rows a field that sorts right, use it
  as the `key`, and show the text with `format = function(_, row) return row.name end`.

### Canvas

Custom drawing from Lua. The canvas is an invisible button, and `onPaint` draws on it on every rendered frame,
clipped to its rectangle. Frames are [rendered on demand](architecture.md#frame-loop), so a canvas whose drawing
changes over time (it reads `p.time`) needs `animated = true`. In a terminal its strokes are braille dots, one dot wide,
and its fills the cells' backgrounds ([Charts and canvas lines](terminal.md#charts-and-canvas-lines)).

| Prop | Type | Default | Notes |
|---|---|---|---|
| `width` | size | `0` (fill) | *Raw.* |
| `height` | size | `0` (200dp) | *Raw.* `"fill"` fills the remaining height. |
| `animated` | bool | `false` | Requests a frame every frame while the canvas is rendered, so time-based drawing keeps moving. |

**Signals:** `onPaint(self, p)` draws with the painter `p`; `onClicked(self, x, y)`, with the position in dp
relative to the canvas; `onPointerPressed(self, e)`, `onPointerMoved(self, e)` and `onPointerReleased(self, e)` for
a pointer stroke on it; `onPointerHovered(self, e)` and `onPointerLeft(self, e)` for the mouse or the pen over it
without pressing; `onGesture(self, g)` for two or more fingers.

**Pointer events.** A stroke is a mouse button held on the canvas, the pen's tip touching it, or each finger that
lands on it: `onPointerPressed` when it goes down, `onPointerMoved` as it moves (for a pen, every sample the tablet
sent since the last frame, so a stroke keeps the pen's rate and pressure curve), `onPointerReleased` when it lifts.
A stroke that starts beside the canvas isn't its own. `e` is a `PointerEvent`:

| Field | Meaning |
|---|---|
| `e.x`, `e.y` | Position in dp relative to the canvas. |
| `e.pointer` | `"mouse"`, `"touch"` or `"pen"`. |
| `e.id` | The finger (unique while it touches, so several fingers draw several strokes); `0` for the mouse and the pen. |
| `e.pressure` | 0..1: the pen's pressure; `1` for a mouse button and a finger without pressure; `0` on release. |
| `e.tiltX`, `e.tiltY` | The pen's tilt, -90..90 degrees (left to right, top to bottom); `0` otherwise. |
| `e.rotation` | The pen's barrel rotation in degrees; `0` otherwise. |
| `e.distance` | 0..1: how far the pen is above the tablet while it hovers; `0` otherwise (and on a pen that doesn't report it). |
| `e.slider` | 0..1: the pen's finger slider or wheel (an airbrush's); `0` otherwise. |
| `e.tangentialPressure` | 0..1: the pressure on the pen's barrel (tangential pressure); `0` otherwise. |
| `e.eraser` | The pen's eraser end is in use. |
| `e.barrel` | The pen's barrel button is held. |

The axes a pen doesn't have stay `0`; SDL reports each one the tablet driver gives.

**Hover.** `onPointerHovered(self, e)` follows the mouse moving over the canvas with no button held, and the pen
moving (or changing: its distance, tilt, a button) in range above it without touching, every hover sample the tablet
sent; `e.pressure` is `0`. `onPointerLeft(self, e)` follows when the hovering pointer leaves the canvas, or the pen
leaves the tablet's range. A press ends the hover without `onPointerLeft` (a stroke follows); after the release the
hover starts again. For a brush preview:

```lua
local brush
Canvas { height = 400,
    onPointerHovered = function(_, e) brush = { e.x, e.y, 2 + 6 * (1 - e.distance) } end,
    onPointerLeft = function() brush = nil end,
    onPaint = function(_, p) if brush then p:circle(brush[1], brush[2], brush[3], "outline", true) end end }
```

**Gestures.** While two or more fingers are on the canvas, `onGesture(self, g)` reports, each frame they moved, what
changed since the last one: `g.scale` (the fingers' spread, `> 1` apart), `g.rotation` (the first two fingers' angle,
degrees clockwise), `g.dx`, `g.dy` (their center's move, dp), at `g.x`, `g.y` (the center, relative to the canvas),
with `g.fingers` the count. A trackpad's system pinch (macOS, Wayland, Android) over the canvas arrives as a gesture
with only `scale` (and `fingers = 2`). Multiply `scale` and add `rotation`, `dx`, `dy` up for a zoomable view.

A canvas with any of the four pointer handlers keeps the fingers that land on it: a `ScrollView` around it doesn't
scroll with them ([Pen and touch](lua-api.md#pen-and-touch)). The pen and the fingers drive ImGui's mouse too, so
`onClicked` and the painter's mouse fields follow them.

**Painter fields** (dp, plain numbers):

| Field | Meaning |
|---|---|
| `p.width`, `p.height` | Canvas size. |
| `p.mouseX`, `p.mouseY` | Mouse position relative to the canvas (the pen's or the first finger's while they drive it). |
| `p.hovered`, `p.pressed` | Mouse state over the canvas. |
| `p.pointer` | What drives the mouse: `"mouse"`, `"touch"` or `"pen"`. |
| `p.pressure` | The pen's pressure (0..1); `1` while the mouse or a finger holds the canvas, else `0`. |
| `p.tiltX`, `p.tiltY`, `p.eraser`, `p.barrel` | The pen's tilt, eraser end and barrel button while it drives the mouse (also hovering: a brush preview); `0` and `false` otherwise. |
| `p.rotation`, `p.distance`, `p.slider`, `p.tangentialPressure` | The pen's other axes while it drives the mouse (as in a `PointerEvent`); `0` otherwise. |
| `p.time` | Seconds since start. |

**Painter methods** (`src/imlui/lua/painter.cppm`). Coordinates are in dp from the canvas's top-left corner;
colors are color spec strings or `{r, g, b, a}` tables (anything else uses the default). Rectangles and circles
are drawn with the crisp shape helpers: true corner radii, smooth arcs and pixel-snapped strokes.
Horizontal and vertical lines are pixel-snapped bands a whole number of pixels thick; diagonal lines and polylines
use ImGui's anti-aliased lines. A line runs through the middle of the pixels at its ends, `(x + 0.5, y + 0.5)` in
pixels, whatever its direction (the band of an axis-aligned line is centered there); a polyline's stroke is centered
on its points as given. Both stay as they were before ImGui 1.93, whose `AddLine` no longer adds that half pixel: the
painter adds it.

| Method | Defaults |
|---|---|
| `p:line(x1, y1, x2, y2, color, thickness)` | `color = "onSurface"`, `thickness = 1` |
| `p:rect(x, y, w, h, color, rounding, outline, thickness)` | `color = "primary"`, `rounding = 0`, `outline = false` (filled), `thickness = 1` |
| `p:circle(cx, cy, r, color, outline, thickness)` | `color = "primary"`, `outline = false` (filled), `thickness = 1` |
| `p:text(x, y, text, color, style, font)` | `text` is a string or number (anything else raises an error), top-left at `(x, y)`, `color = "onSurface"`, `style = "bodyMedium"` (a `TextStyle` name; any other value raises an error), `font` = a [named font](theming.md#fonts) (unset: the style's face; an undeclared name: the style's face, logged once) |
| `p:icon(cx, cy, name, size, color)` | centered on `(cx, cy)`, `size = 24`, `color = "onSurfaceVariant"`; a size below a pixel draws nothing, the glyph is at most 1024 pixels |
| `p:polyline({x1, y1, x2, y2, ...}, color, thickness, closed)` | `color = "primary"`, `thickness = 1`, `closed = false`. The points run to the list's largest index; a pair with a `nil` or a value that isn't a number is left out, and the points after it are drawn. |
| `p:polygon({x1, y1, x2, y2, ...}, fill)` | A filled polygon, anti-aliased, concave allowed, in either winding. `fill` is a color (`"primary"`) or a [gradient fill](#canvas-gradients). The points are read as `p:polyline`'s; fewer than three, a point that isn't finite or a zero area draws nothing. `points` that isn't a table raises an error. |
| `p:gradientRect(x, y, w, h, stops, opts)` | A rectangle filled with a linear gradient. [`stops`](#canvas-gradients) is required. `opts` (optional): `direction = "vertical"` (default: top to bottom) or `"horizontal"` (left to right); `angle`, degrees, instead of `direction` (it wins over it: `0` left to right, `90` top to bottom, `45` top-left to bottom-right); `rounding = 0`, the corner radius in dp. Snapped to whole pixels like `p:rect`. |
| `p:radialGradient(cx, cy, r, stops)` | A disc filled with a radial gradient: stop 0 at the center, stop 1 at radius `r`. With a transparent last stop it is a glow (a sun's, a moon's); its edge is anti-aliased. |
| `p:arc(cx, cy, r, a0, a1, color, thickness)` | A stroked arc around `(cx, cy)` from angle `a0` to `a1` (see [angles](#canvas-angles)); `color = "primary"`, `thickness = 1`. `a1 < a0` runs counterclockwise; at most one full turn. |
| `p:bezier(x1, y1, cx1, cy1, cx2, cy2, x2, y2, color, thickness)` | A stroked cubic Bézier curve from `(x1, y1)` to `(x2, y2)` with control points `(cx1, cy1)` and `(cx2, cy2)`; `color = "primary"`, `thickness = 1`. |
| `p:quadBezier(x1, y1, cx, cy, x2, y2, color, thickness)` | A stroked quadratic Bézier curve with control point `(cx, cy)`; `color = "primary"`, `thickness = 1`. |
| `p:path()` | A new empty [path](#canvas-paths). |
| `p:save()`, `p:restore()` | Keep the [transform](#canvas-transforms) and go back to it; they nest. |
| `p:translate(x, y)`, `p:rotate(angle, cx, cy)`, `p:scale(sx, sy)` | Move, turn (degrees clockwise, around `(cx, cy)` when given) or scale what is drawn after them: see [transforms](#canvas-transforms). |
| `p:toLocal(x, y)`, `p:toCanvas(x, y)` | A canvas point (as `p.mouseX`, `p.mouseY`, a pointer event's `e.x`, `e.y`) in the transform's coordinates, and back. |

Calling the painter outside `onPaint` raises an error. The methods from `p:polygon` on check their arguments: a
coordinate, a radius or an angle that isn't a number, a `thickness` that is neither a number nor `nil`, stops or a
gradient table that are malformed raise an error at the line that called them, naming the method and the problem
(`main.lua:12: painter:arc: a1 must be a number, got nil`). Colors outside stops stay lenient, as above: a value
that isn't a color uses the default.

```lua
Canvas { height = 200, onPaint = function(_, p)
    p:rect(0, 0, p.width, p.height, "surfaceContainer", 12)
    p:polyline({ 0, p.height, p.width / 2, 20, p.width, p.height }, "primary", 3)
    if p.hovered then p:circle(p.mouseX, p.mouseY, 16, "primary/0.2") end
    p:text(16, 12, "Hello", "onSurface", "titleMedium")
end }
```

#### Canvas angles

Angles are in degrees: `0` points right (+x), and they grow clockwise on screen (y points down),
so `90` points down. This is the direction of `onGesture`'s `g.rotation`.

#### Canvas gradients

**Stops.** A gradient's colors are a list: `{ c1, c2, ... }` spreads them evenly
from position 0 to 1, `{ { 0, c1 }, { 0.6, c2 }, { 1, c3 } }` places each one, and both forms mix (a bare color sits
where it would sit evenly). Each color is a color spec or an `{r, g, b, a}` table. Positions must be finite numbers; a
position before the one ahead of it is moved up to it. Before the first stop the gradient has the first stop's color,
after the last the last stop's. Between two stops, colors are mixed premultiplied by their alpha (as CSS does), so a
stop that fades to transparent fades the color of its neighbor and never mixes in black: `{ "#ffd060", "#ffd06000" }`
and `{ "#ffd060", "#00000000" }` are the same glow. A list without a color, with more than 256 stops, or with an entry
that isn't a color raises an error.

**Gradient fills.** Wherever `p:polygon` and `path:fill` take a fill color, they also take a
gradient table (a table with a `linear` or a `radial` field; any other table is a color table):

| Fill | Meaning |
|---|---|
| `{ linear = stops, from = {x, y}, to = {x, y} }` | Stop 0 at `from`, stop 1 at `to` (dp from the canvas's top-left corner), constant across that direction. Unset: from the shape's top to its bottom (the middle of its bounds). |
| `{ radial = stops, center = {x, y}, radius = r }` | Stop 0 at `center`, stop 1 at distance `radius` (dp). Unset: the center of the shape's bounds, and half its larger side. |

A table with both `linear` and `radial`, or a `from`, `to` or `center` that isn't `{x, y}`, raises an error. A path's
gradient spans all of its subpaths' bounds.

How a gradient is drawn: the GPU mixes the colors of a triangle's vertices linearly and unpremultiplied, so the painter
gives the shape vertices where that would show. `p:radialGradient` draws rings at the stops and between them wherever
two rings' mix would differ from the gradient by more than 1/255 per channel, so a glow shows no bands beyond the
8 bits of the color. A gradient rectangle and a gradient fill are evaluated at each vertex of the shape's triangles.
A linear gradient cuts the triangles along the lines of its stops, so each piece is linear; a triangle whose colors are
still not linear enough across it (a radial gradient, a color that fades out while it changes) is split at the middle
of its longest side until the mix is within 1/255, at most 16 levels deep and 16384 triangles per shape, parts out of
view left out. The anti-aliased fringe keeps its fade. A two-stop linear gradient adds no vertices; a radial gradient
fill over a large shape adds the most (thousands of triangles for a canvas-sized one with several stops), so a disc
is cheaper drawn with `p:radialGradient`.

#### Canvas paths

`p:path()` returns a path, built with chained calls and then filled, stroked, or both:

| Path method | Meaning |
|---|---|
| `path:moveTo(x, y)` | Starts a subpath at `(x, y)`. |
| `path:lineTo(x, y)` | A line from the current point to `(x, y)`. |
| `path:quadTo(cx, cy, x, y)` | A quadratic Bézier curve to `(x, y)` with control point `(cx, cy)`. |
| `path:cubicTo(c1x, c1y, c2x, c2y, x, y)` | A cubic Bézier curve to `(x, y)` with control points `(c1x, c1y)` and `(c2x, c2y)`. |
| `path:arcTo(cx, cy, r, a0, a1)` | An arc around `(cx, cy)` at radius `r` from angle `a0` to `a1` ([degrees](#canvas-angles), at most one full turn), joined to the current point by a line from it to the arc's start. |
| `path:close()` | Closes the subpath: a stroke joins its end to its start. The next command continues from that start. |
| `path:fill(fill)` | Fills each subpath of three points or more (closed or not) with a color (`"primary"`) or a [gradient fill](#canvas-gradients), as `p:polygon` does. |
| `path:stroke(color, thickness)` | Strokes each subpath, a closed one around; `color = "primary"`, `thickness = 1`. |

The building methods return the path. As in an HTML canvas, a `lineTo`, `quadTo` or `cubicTo` before any `moveTo`
starts the subpath at its own first point (`lineTo`: the point; the curves: their first control point), and a path
that starts with `arcTo` starts at the arc's start. A path keeps its commands in dp and flattens its curves when it is
filled or stroked, in pixels, with as many points as keep the curve within 0.15 pixels: smooth at any size, DPI scale
or zoom a script applies, and cheap when small. So a path can be built once (outside `onPaint` too) and drawn on every
frame, under the [transform](#canvas-transforms) of the moment (one shape drawn moved, turned or scaled); only
`fill` and `stroke` must run in `onPaint`. A path holds at most 65536 commands.

Strokes (`p:arc`, `p:bezier`, `p:quadBezier`, `path:stroke`) are ImGui's anti-aliased polylines, centered on the curve,
with anti-aliased ends; they aren't pixel-snapped. Shapes out of the canvas's clip rect build no vertices.

Limitations: a polygon or a subpath must not cross itself (ImGui's ear-clipping triangulation fills a self-intersecting
one wrongly), and subpaths are filled one by one, so a path has no holes (no even-odd or nonzero rule) and overlapping
translucent subpaths blend twice. Sharp corners of thick strokes are beveled, as ImGui draws them; the ends are butt.

#### Canvas transforms

`p:translate(x, y)`, `p:rotate(angle, cx, cy)` and `p:scale(sx, sy)` change the coordinates of everything drawn
after them, as an HTML canvas's do: each applies inside the ones before it (`p:translate(100, 50); p:rotate(30)`
turns about `(100, 50)`), to every method's points, sizes, radii, stroke widths, gradients and text. `rotate` turns
clockwise by `angle` degrees ([angles](#canvas-angles)) about `(cx, cy)` when given (both or neither), else about the
current origin; `scale`'s `sy` defaults to `sx`, and a negative scale mirrors. `p:save()` keeps the transform and
`p:restore()` goes back to the last one kept; they nest (at most 1024 kept at once). Every `onPaint` starts with no
transform, and the transform doesn't outlive it.

```lua
local ray, cloud -- built once: one wedge of a sun's rays (pointing right from the sun's center), a cloud
Canvas { height = 200, animated = true, onPaint = function(_, p)
    ray = ray or p:path():moveTo(14, -2):lineTo(30, 0):lineTo(14, 2):close()
    cloud = cloud or p:path():arcTo(10, 0, 10, 90, 270):arcTo(26, -6, 14, 180, 360):arcTo(42, 0, 10, 270, 450):close()
    p:save()
    p:translate(80, 80)
    p:rotate(p.time * 10) -- the rays turn slowly
    for i = 0, 11 do
        p:save(); p:rotate(i * 30); ray:fill("#ffe08a"); p:restore()
    end
    p:restore()
    p:circle(80, 80, 11, "#ffd24a")
    -- A cloud path kept in its own units, drawn moved and scaled.
    p:save(); p:translate(150, 60); p:scale(1.6); cloud:fill("#ffffff"); p:restore()
end }
```

What follows the transform, and how:

- **Shapes** stay exact: points are mapped, curves and arcs are flattened at the size they show at (an arc under an
  uneven scale is an elliptical one), and a circle under an uneven scale is an ellipse. While the transform only moves
  and scales evenly (or keeps the axes, for a rect without rounding), `p:rect`, `p:circle` and `p:gradientRect` are
  drawn as without one (pixel-snapped); turned or stretched, they are anti-aliased polygons.
- **Stroke widths** scale by the transform's mean scale (the square root of its area factor); `p:line`'s by how much
  the transform stretches across the line (a horizontal line under `scale(2, 1)` stays as thin). An uneven scale
  doesn't make a stroke thicker on one side of a curve than the other, as an HTML canvas does.
- **Gradients** turn and stretch with their shape: a linear one's stop lines go through the same local points, and a
  radial one under an uneven scale or a skew is elliptical (`p:radialGradient` an elliptical glow).
- **Text and icons** are rasterized at the size they show at (ImGui bakes glyphs at any size), so `p:scale(3)` draws
  crisp text three times as large, at whole-pixel sizes, at most 512 pixels (past it, the glyphs are stretched);
  turned, mirrored or stretched text is drawn upright at that size and its glyphs' quads are turned (the bitmaps are
  sampled, not re-rasterized turned).
- **A scale of 0** draws nothing (no error); `p:toLocal` then returns nothing.
- `p.mouseX`, `p.mouseY` and pointer events stay in canvas coordinates: `local x, y = p:toLocal(p.mouseX, p.mouseY)`
  gives the mouse in the transform's, for a hit test of a shape drawn under it.

Misuse raises an error at the calling line: `p:restore()` without a `p:save()`, more than 1024 saved transforms, an
argument that isn't a finite number. A `p:save()` left without its `p:restore()` when `onPaint` ends is reported
(`Canvas.onPaint: 1 painter:save() without its restore()`); the next `onPaint` starts afresh anyway.

#### A Canvas scene

A sky with a sun's glow and a cloud:

```lua
local cloud -- built once, drawn on every frame
Canvas { height = 200, animated = true, onPaint = function(_, p)
    -- The sky: deep blue at the top, pale near the horizon, warm at the bottom.
    p:gradientRect(0, 0, p.width, p.height, { "#1b3a6b", { 0.6, "#4f86c6" }, { 1, "#f3c27a" } })
    -- The sun: a glow that fades out completely, then the disc.
    local sx, sy = 80, 90 + 4 * math.sin(p.time)
    p:radialGradient(sx, sy, 60, { "#fff3b0", { 0.3, "#ffe08080" }, "#ffd06000" })
    p:circle(sx, sy, 14, "#fff6d0")
    -- The cloud: three bumps along a flat bottom, white at the top, grey-blue below.
    cloud = cloud or p:path()
        :arcTo(156, 64, 10, 135, 270):arcTo(174, 58, 14, 200, 340):arcTo(192, 65, 10, 270, 405):close()
    cloud:fill({ linear = { "#ffffff", "#c9d6e8" } })
    cloud:stroke("#ffffff80", 1)
end }
```

---

## Media

### AudioPlayer

A sound file played as an element: its state is in props that bindings follow and set, so a seek bar is a `Slider`
bound to it. Part of the `audio` [feature](getting-started.md#optional-features): a program has it when its build names
`FEATURES audio`; elsewhere `AudioPlayer` raises "the audio feature isn't linked". For sounds fired and forgotten
(clicks, alerts) [`playSound`](lua-api.md#audio) is simpler.

Headless by default: it takes no space and draws nothing, and plays wherever it is in the tree. With
`controls = true` it draws a transport: a play / pause button, the time played, a position slider, the length, a mute
button and a volume slider. Where it is narrow the volume slider goes first (it needs about 400dp), then the times,
then the mute button. The volume slider's lowest end mutes and keeps `volume`, so the mute button has one to go back to.
The transport is made of the skin's own icon button and slider and the theme's text, so it looks like the rest of the
app under any skin, an app's own included; the feature has no look of its own. Its glyphs are drawn
(no skin lists those icons).

**`playbackRate` keeps the pitch**: the sound is stretched, not slowed down as a tape is, and a change is heard at once
without a gap. Speech is clear from `0.5` to `2`; beyond that, and in music with sharp beats, the stretching can be
heard. At `1` the sound is as recorded, sample for sample.

Like a [`Timer`](#timer) it ticks whether or not it is rendered (it keeps playing on a hidden page). While it plays, it
reads its position about 15 times a second and asks for frames at that rate. Paused, stopped or ended, it asks for
none. It stops when it leaves the tree: when its container drops it (a `Repeater` delegate whose row went away, a
`Loader` page it left), at the next frame, also when a variable still holds it. `playing` turns `false` and
`position` stays where it was, so `player:play()` goes on from there. Unlike a `Timer`, which a variable keeps firing
until it's collected. A reload stops it too. A player a script makes and never puts in the tree is never dropped: it
plays until it's stopped, or collected once nothing references it. To keep music going across pages, make the
player outside the pages (in the script's top level or a state) rather than in a `Loader` page.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `source` | string | `""` | A sound file (WAV, Ogg Vorbis, MP3, FLAC): a resource, full (`"app:/music/track.ogg"`) or relative to the folder of the script that created the player, or the full path of a file (`"C:/music/track.ogg"`), as [`Video`](#video)'s but for URLs, which it doesn't play. The positional value. A change stops the old sound and loads the new one. A resource is loaded once per Lua state and shared with `playSound`; a file is the player's own, in memory until its `source` changes. A missing file or one that isn't a sound is an `onError`, and the player has no sound; `play()` tries again. |
| `stream` | bool | unset | `true` decodes as it plays (long music), `false` all at load; unset: by its length (over 20 s streams), like `playSound`. |
| `volume` | number | `1` | **two-way** (the transport's slider sets it). Its gain: `0` silent, `1` as recorded. A negative value is taken as `0`. |
| `muted` | bool | `false` | **two-way** (the transport's button sets it). Silent, `volume` kept. |
| `playbackRate` | number | `1` | How fast it plays: `2` twice as fast, `0.5` half. Held to `0.25` to `4`. The pitch stays (below). `position` and `duration` stay the sound's own seconds. |
| `loop` | bool | `false` | Starts over at the end. A looping player never ends, so it never sends `onEnded`. |
| `autoplay` | bool | `false` | Plays as soon as its sound is loaded, and again after each `source` change. |
| `controls` | bool | `false` | Draws the transport. Natural width 320dp; `width` sets it. After an error its play button tries again, and its slider is disabled. |
| `playing` | bool | `false` | **two-way.** Set it to play or pause. Turns `false` at the end (with `onEnded`), when its file can't be loaded, and when there is no output device. Under a function binding, which the player can't write, an ended or failed player stays stopped until the function has returned `false` and then `true` again (a failed one also until its `source` changes). |
| `position` | number | `0` | **two-way.** Seconds played, read about 15 times a second while it plays. Setting it seeks, now or when it next plays; it is clamped to the sound and written back. Back to `0` at the end. |
| `duration` | number | `0` | *Read-only.* The sound's length in seconds; `0` without a sound. |
| `status` | string | `"empty"` | *Read-only.* `"empty"` (no source), `"loading"` (until the first frame after its `source` was set: it is loaded there, at once), `"ready"` or `"error"`. |

**Methods:** `play()` (`playing = true`; after a file that couldn't be loaded it tries again, and tells it again when
that fails), `pause()` (`playing = false`, the position kept), `stop()` (`playing = false` and `position = 0`, no
`onEnded`).
**Signals:** `onEnded(self)` when it played to the end (not after `stop()`, a pause or a `source` change);
`onError(self, message)` when the sound can't be played: a missing or damaged file, or one there is no decoder for.
Without an `onError` the message is reported as a script error. No output device is no error. `on<Prop>Changed(self,
value)` for `playing`, `position`, `duration`, `status`, `volume` and `muted`.
**Two-way:** `playing`, `position`, `volume`, `muted`.

```lua
local player = AudioPlayer { "music/theme.ogg", loop = true }
Column {
    player,
    Row {
        IconButton { icon = function() return player.playing and "pause" or "play_arrow" end,
                     onClicked = function() player.playing = not player.playing end },
        Slider { value = bind(player, "position"), max = bind(player, "duration"), width = "fill" },
    },
}
AudioPlayer { "podcast/episode.mp3", controls = true, width = "fill" }  -- the transport, from the skin's controls
```

### Video

A video as an element: a file, one of the app's resources or a URL, played by the system's own decoder and drawn like
an [`Image`](#image). Part of the `video` [feature](features.md#video), which brings `audio`: a program has it when its
build names `FEATURES video`; elsewhere `Video` raises "the video feature isn't linked". **It plays on Windows, on
Linux, on Android and in a browser**; on the other platforms its `status` is `"error"` and `onError` says that video
isn't supported there, as it says what to install on a Linux without FFmpeg. H.264 with AAC in an MP4 is the one
combination to count on; what else plays is the system's matter ([which files](features.md#video), and what a URL needs
on Android and on the web).

**A file of sound alone plays too** (an MP3, an Ogg): `videoWidth` and `videoHeight` stay `0`, no picture is drawn and
it takes no space but its `controls`. So one element plays whatever a user opens. A WAV, Ogg Vorbis, MP3 or FLAC file
that the system can't open is played by the `audio` feature's own decoders ([sound alone](features.md#video)). For the
app's own sounds [`AudioPlayer`](#audioplayer) is lighter: it has no thread, and shares what it loaded.

Its natural size is the video's pixels as dp (a recording that is stored turned is shown and measured upright, one whose
pixels aren't square as wide as it should be); with
only `width` or `height` set, the other follows the aspect ratio. Until the video is known it takes the size you set,
or none. `controls = true` puts [`AudioPlayer`](#audioplayer)'s transport below the picture, made of the skin's own
controls, with a button for full screen at its end and, where it has `subtitles`, one for them before it; a set `height`
counts it in. Where it is narrow the volume slider goes first (with `subtitles` it needs a button's width more), then the subtitles
button, then the times, then the mute button.

**`poster`** is an image in the picture's place **until the video first plays** (or its `position` is set) and has a
picture: while it loads, while it waits for its user, after an error that came before. `stop()` brings it back, a pause
and the end don't, and a new `source` starts with it. Without one a video that waits shows its own first picture as soon
as it is there. A file of sound alone keeps it, as its cover. It is filled and rounded as the picture, and gives the
size until the video's own is known: with a poster of the video's proportions, or a set size, nothing moves. One that
can't be loaded is a script error, told once.

**`subtitles`** names an `.srt` (SubRip) or `.vtt` (WebVTT) file, whose text is drawn at the bottom of the picture at its
times: white on a dark box, in the theme's font, as large as the picture allows (5.5% of its height, 12 to 48 dp), above
the controls in full screen. It follows `position` at every `playbackRate`, through seeks, loops and pauses, the same
everywhere, a browser included. Bold and underlined text is shown so; italics, colors and a cue's own place aren't.
`showSubtitles = false` hides it, and with `controls` the user does (a button, there once the file is read; struck
through while they are hidden). `subtitles = ""` lets it go, and for another language set another file (or bind it).
`subtitleText` is the text of the moment, to show it your own way (with `showSubtitles = false`). While the poster stands
in for the picture nothing is drawn on it. A file that is missing or no subtitles is a script error, told once; the video
plays on without.

**`capture()`** takes the picture on screen, upright, `videoWidth` x `videoHeight` pixels, without the subtitles, the
controls or the poster: a future of a [`Picture`](#a-picture-taken).

**`fullscreen = true`** shows the picture over the whole window, on black, and the window over the whole screen; `false`
puts both back (a window that was full screen before stays so). The transport's button sets it, Escape and Android's Back
leave. With `controls` the transport lies over the picture at the bottom while the pointer or a key moves and for 3
seconds after, and stays while the video is paused; the pointer hides with it. It ends when the window leaves full screen
another way (the system's keys, a browser's Escape, `window.fullscreen = false`) and when the `Video` isn't shown any
more (its page was left); one video at a time has it. The app's own keys are out of reach meanwhile, as under a dialog. A
browser lets a page go full screen only on its user's click or key, so there set it from one.

**A source that can't seek** (a live stream, on Linux, on Android and in a browser also a file on a server that doesn't
answer in ranges) plays on when `position` is set: `position` goes back to where the video is, and the log says so, once. The
slider of its `controls` is disabled as soon as that is known. The same
holds for `audioTrack` (not in a browser, which needs no seek for it). For a `loop` the source is opened again at each
end, which a slow server may make noticeable (`"buffering"`); when that fails it is an `onError`. One whose length isn't
known, a live stream, ends as if `loop` weren't set, with `onEnded` and a line in the log. At its end `play()` opens the
source again. A browser loops by itself, as well as it can.

**HLS** (an `.m3u8` address) plays **on Linux**, through FFmpeg: in one quality from start to end, whose sounds alone
`audioTracks` lists, and slow to open; and **in a current Chrome**, by the browser itself, which adapts the quality.
**Windows and Android refuse it** when it is opened (`onError`: not a video the system can read), and Firefox doesn't
play it. **DASH** (`.mpd`) plays on Linux only, and poorly. For every platform give a file, an MP4.

**A file may have several sounds**: languages, a commentary. `audioTracks` lists them once the video is known, and
`audioTrack` is the one that is heard: the file's default, until it is set to another's `index`. Set while the video
plays, the pictures go on and the other sound follows after what is already waiting of the first (0.3 s at most); from
a server the place may have to be loaded again first, which can hold the video for a moment, as a seek does. Which
languages to look for is the app's matter:

```lua
local movie = Video { "movie.mp4", controls = true }
local function languages()
    local names = {}
    for i, track in ipairs(movie.audioTracks) do
        names[i] = track.label ~= "" and track.label or track.language ~= "" and track.language or "Track " .. i
    end
    return names
end
Column {
    movie,
    Repeater {
        model = languages,
        delegate = function(name, i)
            return Button { name, onClicked = function() movie.audioTrack = i end }
        end,
    },
}
```

What a system tells of them differs. **The default** is the file's own choice on Linux and in a browser. On
Windows and Android it is that of an MP4 or MOV, and of other files the first (on Android also of an MP4 on a server, on
Windows of one there whose index is behind its pictures). **The `label`** comes on Windows, on Linux of a Matroska file or a WebM,
in a browser that has the list, and not on Android. **Browsers** have the list (`audioTracks` there too) in Safari, and
in Chrome and Firefox only behind a flag: without it `audioTracks` stays empty and setting `audioTrack` does nothing.

**`bufferedPosition`** is up to where a URL has loaded from `position` on, for a seek bar; for a file or a resource it is
the `duration`. It moves on while the video is paused, where the system goes on loading then. A browser says it exactly.
Windows and Android tell how many bytes have come, and the time is estimated from them. On Linux FFmpeg reads no
further ahead than the video needs, so there it is about half a second past the `position`, until the end is read. What
was loaded behind the place a video was sought from isn't told. The transport (`controls`) doesn't show it.

**`decoder`** is what is to decode the pictures, **`decoding`** what does. By itself (`"auto"`) a video is decoded by the
GPU where that can, else in software ([video](features.md#video)). `decoder = "software"` keeps the GPU out: the way out
for a user whose driver shows wrong pictures or crashes, so a setting to offer rather than one to make. There is no word
that insists on the GPU, as it comes first already.

```lua
Switch { "Decode videos in software",
         checked = function() return movie.decoder == "software" end,
         onCheckedChanged = function(_, on) movie.decoder = on and "software" or "auto" end }
```

Changed while a video is open, it opens the video again behind the scenes and goes on from where it is, playing or
paused, with the same speed and sound track: the last picture stays until the next one is there, the sound pauses that
long. A source that can't seek (a live stream) goes on as it is, and follows when it is opened again. **On Android**
software is Android's own decoder, and where it has none for a video, fails at it or gives no picture (many do for 10 bits
a color, which phones record), the device's plays it: `decoding` says so, and the log. A phone may be too slow to decode a
large video in software: the sound plays on and fewer pictures are shown. **In a browser** `decoder` changes nothing, as the browser chooses.

`decoding` is `"gpu"`, `"software"`, or `"unknown"` until the first picture is there. It follows when software takes over
from a GPU that fails while the video plays. On Android `"gpu"` is a decoder that the device's maker declares
hardware-accelerated. A browser doesn't tell, so there it stays `"unknown"`.

**The screen stays on** while a video plays where it is seen: not a paused one, nor one on a hidden page, in a minimized
window or of sound alone. In a browser that is the page's wake lock, which browsers give to secure pages (`https://`,
`localhost`).

The sound goes through the app's mixer, so `audio.volume` and the chosen output apply, and the picture follows the
sound. Without a sound track or an output device it plays by the app's clock. On a PC too slow for every picture the
sound goes on and pictures are left out. A video that plays asks for frames at its own rate, a paused one for none.

**In a browser** the browser plays the sound and leads. It refuses to start one with sound before the user has clicked or
typed in the page: `playing` turns `false` again, with `onPlayingChanged`; the `status` stays `"ready"` and `onError`
isn't called, as `play()` works later. The same happens when the user pauses it with a media key. So start it from a
button, or `autoplay` it `muted`.

**Hidden, it plays on.** Like `AudioPlayer` it plays wherever it is in the tree: on a page that isn't shown its sound
goes on and no picture is made ready, and shown again it has the picture of its time. To pause it there, bind `playing`
to what shows the page. An Android app that goes to the background is another matter: its videos hold still there and go
on when it is back. In a browser's hidden tab a video goes on, or holds still where the browser stops it (a phone's
does), and goes on when the page is seen again; its events (`onEnded`) come then. It pauses when its container drops it
(`playing` turns `false`, `position` stays), and stops for good when it is collected or the script reloads.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `source` | string | `""` | A resource (`"app:/intro.mp4"`, or relative to the folder of the script that created it), the full path of a file (`"C:/clips/a.mp4"`), an `http://` or `https://` URL, or on Android a `content://` address, as [`pickFile`](lua-api.md#file-dialogs-and-the-users-files) gives. The positional value. A change stops the old video and opens the new one at its start. A resource that is a file on disk is read from there; one embedded or in a `.pak` from memory. |
| `fillMode` | string | `"fit"` | `"fit"` (inside, centered), `"stretch"`, `"crop"` or `"tile"`, as [`Image`](#image)'s. |
| `rounding` | number | `0` | The picture's corner radius (dp); not for `"tile"`. |
| `poster` | string | `""` | An image shown until the video first plays (above): a resource or a file of the user's, as [`Image`](#image)'s `source`, and kept at about its shown size as there. |
| `subtitles` | string | `""` | An `.srt` or `.vtt` file (above), in UTF-8, or UTF-16 with its byte order mark, 8 MB at most: a resource, the full path of a file, or on Android a `content://` address, as `source`; not a URL. |
| `showSubtitles` | bool | `true` | **two-way** (the transport's button sets it). Draws them. |
| `fullscreen` | bool | `false` | **two-way.** Over the whole window, and the window over the whole screen (above). Under a function binding it stays left until the function has returned `false` and then `true` again. Nothing in a terminal. |
| `volume` | number | `1` | **two-way** (the transport's slider sets it). Its gain: `0` silent, `1` as recorded, more amplifies (not in a browser). A negative value is taken as `0`. |
| `muted` | bool | `false` | **two-way** (the transport's button sets it). Silent, `volume` kept. |
| `playbackRate` | number | `1` | How fast it plays, the sound's pitch kept, as [`AudioPlayer`](#audioplayer)'s: `2` twice as fast, `0.5` half. Held to `0.25` to `4`. `position` and `duration` stay the video's own seconds. |
| `audioTrack` | `"default"`, integer | `"default"` | **two-way.** The sound that is heard: an `index` of `audioTracks` (above). `"default"`, the file's own choice, becomes that one's `index` as soon as the video is known. A number that isn't there, or a sound the system can't decode, changes nothing: the one that plays is written back. Another `source` starts with its default, unless this is set with it. A function binding is only read. |
| `decoder` | string | `"auto"` | What is to decode the pictures (above): `"auto"`, the GPU where it can, else software, or `"software"` alone. Nothing in a browser. |
| `loop` | bool | `false` | Starts over at the end, the sound without a gap (a browser may leave a short one). A looping video never sends `onEnded`, but for a live stream, which can't start over (above). |
| `autoplay` | bool | `false` | Plays as soon as it is there, and again after each `source` change. |
| `controls` | bool | `false` | Draws the transport below the picture. After an error its play button tries again, and its slider is disabled, as it is for a source that can't seek (above): it only shows the position then. |
| `alt` | string | `""` | What a [terminal](terminal.md#what-doesnt-show) shows in place of the picture. |
| `playing` | bool | `false` | **two-way.** Set it to play or pause. Turns `false` at the end (with `onEnded`), with an error, and in a browser that doesn't let it play (above). Under a function binding an ended or failed video stays stopped until the function has returned `false` and then `true` again (a failed one also until its `source` changes). |
| `position` | number | `0` | **two-way.** Seconds, read about 15 times a second while it plays. Setting it seeks, held to the video, and shows the picture there, also while paused; set together with `source`, it is where the video starts. On a source that can't seek it goes back to where the video is (above). |
| `duration` | number | `0` | *Read-only.* Seconds; `0` until it is known, and for a live stream. |
| `videoWidth`, `videoHeight` | number | `0` | *Read-only.* The size to show the video at, in pixels, upright: the stored picture's, with one side stretched where its pixels aren't square, as in a browser. `0` until known, and for sound alone. |
| `subtitleText` | string | `""` | *Read-only.* The text of `subtitles` at `position`, its lines parted by `"\n"`, without markup; also while they aren't shown. |
| `audioTracks` | table | `{}` | *Read-only.* The sounds in the file, in its order, each `{ index, language, label, channels }`: `index` from 1; `language` a short tag (`"de"`, `"pt-BR"`), `""` when the file doesn't say; `label` its title, `""` without one; `channels` 1 for mono, 2 for stereo, 6 for 5.1, `0` when it isn't known (in a browser). Empty until the video is known, and without sound. |
| `bufferedPosition` | number | `0` | *Read-only.* Seconds: up to where it has loaded from `position` on (above); never less than `position`. The `duration` for a file or a resource, `0` until it is known. |
| `decoding` | string | `"unknown"` | *Read-only.* What decodes the pictures (above): `"gpu"`, `"software"`, or `"unknown"`: no picture yet, sound alone, a terminal, or a system that doesn't tell (a browser). |
| `status` | string | `"empty"` | *Read-only.* `"empty"` (no source), `"loading"`, `"ready"`, `"buffering"` (nothing has come for a moment: a slow connection, or a decoder that takes long for the first picture of a place, paused too) or `"error"`. |

**Methods:** `play()`, `pause()`, `stop()` (paused at the start, no `onEnded`), `capture()` (above). At its end a video keeps its last
picture and `position` is the `duration` (an `AudioPlayer` goes back to `0`); `play()` then starts it over. After an
error `play()` (or `playing = true`) opens the same `source` again, at the `position` where it stopped: a connection may
be back, a file there by now. Setting `source` to what it is already does nothing.
**Signals:** `onEnded(self)` when it played to the end; `onError(self, message)` when it can't be played, or not
further: a missing or damaged file, one there is no decoder for or whose pictures none can decode, a picture larger than
the graphics device takes, a lost connection. Without an `onError` the
message is reported as a script error. `on<Prop>Changed(self, value)` for `playing`, `position`, `duration`,
`videoWidth`, `videoHeight`, `status`, `volume`, `muted`, `showSubtitles`, `fullscreen`, `subtitleText`, `audioTrack`,
`audioTracks`, `bufferedPosition` and `decoding`.
**Two-way:** `playing`, `position`, `volume`, `muted`, `showSubtitles`, `fullscreen`, `audioTrack`.

```lua
Video { "intro.mp4", width = "fill", controls = true, poster = "intro.jpg" }

local clip = Video { source = "https://example.com/clip.mp4", autoplay = true, muted = true, rounding = 12,
                     onError = function(self, message) notes.text = message end }
Column {
    clip,
    CircularProgress { visible = function() return clip.status == "loading" or clip.status == "buffering" end },
    Slider { value = bind(clip, "position"), max = bind(clip, "duration"), width = "fill" },
    ProgressBar { value = function() return clip.duration > 0 and clip.bufferedPosition / clip.duration or 0 end,
                  width = "fill" }, -- how much has loaded
}

local film = Video { "film.mp4", subtitles = function() return "film." .. settings.language .. ".srt" end }
```

#### A picture taken

What the `capture()` of a [`Video`](#video) and of a [`Camera`](#camera) gives: a `Picture`, which stays as it is while
the video goes on or the camera goes off.

```lua
local still = state { picture = nil }
Column {
    clip,
    Button { text = "Keep this picture", onClicked = async(function()
        still.picture = await(clip:capture())
        await(still.picture:save(folder .. "/still.png"))
    end) },
    Image { source = function() return still.picture and still.picture.source or "" end, width = 160 },
}
```

| Member | Notes |
|---|---|
| `source` | Its name for an [`Image`](#image)'s `source`. Good while the `Picture` is kept and not released: hold it as long as the image shows. Saved, it has an address too: what `save` or [`saveToGallery`](lua-api.md#saving-to-the-gallery) gives. |
| `width`, `height` | Pixels. |
| `save(path) -> future` | Writes a PNG or a JPEG, by the name's end (`.png`, `.jpg`, `.jpeg`), to a full path, in place of what was there. The value is the path. In a browser it is a download under the path's last part. |
| `encode(format) -> future` | The bytes of a `"png"` or `"jpeg"` file, as a string: for a server, a database, or `writeFile` with a path of Android's `pickSaveFile` (a `content://` address, which `save` doesn't take). |
| `release()` | Lets go of its pixels at once, not when Lua's garbage collector gets to it. Below. |

- **Into the user's gallery** (Android's, the Pictures folder): [`saveToGallery(picture)`](lua-api.md#saving-to-the-gallery), a feature of its
  own.
- A `Video`'s `capture()` fails while there is no picture (still loading, sound alone, after an error before the first
  one, in a terminal), a `Camera`'s unless it is `"running"`, `save` when the file can't be written. The message says which.
- It is as it is shown: an HDR video in the screen's range, one whose pixels aren't square as wide as it should be, a
  turned one upright, a mirrored camera mirrored. The pixels themselves are turned.
- **A photo's file says when it was taken** (EXIF), whenever it is saved, and [nothing else](features.md#camera) of the
  camera, the app or the place. A `Video`'s picture has no such date, and none is made up.
- Turning, stretching and encoding happen on another thread; a 1920 x 1080 picture takes 8 MB of memory while it is kept.

**`release()` frees its memory**: 4 bytes a pixel, 48 MB for a photo of 12 megapixels. Without it the memory goes when the garbage collector
finds that nothing refers to the `Picture` any more, which may take until a few more were taken. An app that takes large photos
([`photoResolution = "full"`](#photos-in-the-cameras-own-size)) or many releases each when it is done with it:

```lua
local keepPhoto = async(function()
    local photo <close> = await(camera:capture()) -- released at the end of the function, also when saving fails
    last.path = await(photo:save(folder .. "/photo.jpg"))
end)
```

- **`<close>`** is Lua's own word for a local variable that is closed at the end of its block, however that ends; a `Picture` is released
  then. `photo:release()` does it at a place of your choice. Twice does nothing.
- **What is under way is finished**: a `save`, an `encode` or a [`saveToGallery`](lua-api.md#saving-to-the-gallery) called before has
  the pixels, and they go when it is done.
- **Afterwards** `width`, `height` and `source` say what they did; `save`, `encode` and `saveToGallery` give a future that fails
  with "the picture was released".
- **An `Image` that shows it goes on showing it**, from its own copy on the GPU, for as long as it is seen. One that hasn't loaded it yet, or has to load
  it again (it was out of sight for half a minute, the graphics device was lost), can't: that is its `onError`, "not found", and
  a line in the log says why. To show a photo for longer, show the saved file.

### Camera

A camera's live picture as an element, drawn like a [`Video`](#video)'s. Part of the `camera`
[feature](features.md#camera), which brings `video` and `audio`: a program has it when its build names `FEATURES
camera`; elsewhere `Camera` raises "the camera feature isn't linked". **It works on Windows, Linux, Android and in a
browser**. Its `record()` is a feature of its own, [`recording`](features.md#recording).

```lua
local camera = Camera { "front", width = "fill", height = "fill", fillMode = "crop", rounding = 16 }

local messages = {
    denied = "The camera isn't allowed",
    missing = "No camera is connected",
    busy = "Another app uses the camera",
}

Column {
    camera,
    Text { visible = function() return messages[camera.status] ~= nil end,
           text = function() return messages[camera.status] or "" end },
    Button { "Allow it in the settings", visible = function() return camera.status == "denied" end,
             onClicked = function() openAppSettings("camera") end },
}
```

**The camera is on only while it is seen.** A `Camera` that is `active` turns its camera on when it is shown, and off (its
light too) as soon as it isn't: `visible = false` on it or on what it is in, another page, scrolled out of
sight, out of the tree, a minimized window, an app in the background, `active = false`. Shown again it turns it on again
by itself, which takes a camera a second or so. The last picture isn't kept meanwhile. In a terminal the camera
stays off, and the element is its `alt`.

**The permission is asked for by the element**, when it is first shown: the app declares `camera` in its
[`PERMISSIONS`](lua-api.md#permissions) and needs no code. While the system's dialog is up `status` is `"asking"`. After
a refusal it is `"denied"` and the user isn't asked again, until the app sets `active` from `false` to `true` (a "turn the
camera on" button) or calls `requestPermission("camera")`. An app that wants to explain first starts with `active = false`.
A permission granted later, in the system's settings too, is followed at once.

**In a browser** the browser asks, each time a camera is opened until its user allowed it for good, and that is `"asking"`
too. `permission("camera")` says nothing of it (always `"granted"`), and `requestPermission` and `openAppSettings` do
nothing there: after a refusal set `active` from `false` to `true`, and where the user blocked the camera for the page only the browser's own settings
for the page allow it again, which is followed at once. The page must come from `https` or `localhost`, else `status` is
`"error"`. Before a camera is allowed the browser tells only that there is one: [`cameras()`](lua-api.md#cameras) has it
as "Camera 1" with the id `"default"`, and afterwards all of them with their names and ids. A page nobody sees (another
tab is in front) turns the camera off, as a minimized window does.

**What goes wrong goes away by itself where it can.** `status` says what it is, `onError` is called once as it becomes
one of the last four:

| `status` | |
|---|---|
| `"off"` | Not `active`, or not seen. |
| `"asking"` | The user is being asked for the permission. |
| `"starting"` | Turned on, no picture yet; or the cameras are still being looked for. |
| `"running"` | There is a picture. The screen stays on, as for a `Video` that plays. |
| `"denied"` | The user or the system's settings don't allow it. |
| `"missing"` | There is no such camera, or it was unplugged. One that is plugged in is taken at once. |
| `"busy"` | Another app has it. Tried again every 2 seconds. Android may take a camera from an app for another one: it comes back once that one lets go of it. |
| `"error"` | Anything else: `onError`'s message. Tried again when the cameras change, when it is shown again, or when a prop that says what to open is set. |

Without a picture the element is an empty box in the scheme's `surfaceContainerHighest`, at its size: put a message
over it in a `Stack` or below it, from `status`.

**Which camera.** `"default"` is the system's first, `"front"` and `"back"` the first that looks at the user or away from
them. A desktop's webcam doesn't tell where it looks: both words take the first such one when no camera is known
to look there, so `Camera { "front" }` is right on a phone and on a PC. For a choice of the user's take the `id`s of
[`cameras()`](lua-api.md#cameras):

```lua
ComboBox {
    options = function()
        local options = { { "Default", value = "default" } }
        for _, c in ipairs(cameras()) do options[#options + 1] = { c.name, value = c.id } end
        return options
    end,
    value = function() return camera.device end,
    onValueChanged = function(_, id) camera.device = id end,
}
```

**The size and the rate** are what the camera has: `resolution` and `frameRate` ask for one, the nearest is taken (the size
first, then the rate), and `videoWidth`, `videoHeight` and `videoFrameRate` say which. By itself (`"auto"`) it is about
1280 x 720 at 30 a second, smaller where the camera can't give that smoothly. A camera's `formats` in `cameras()` are all it
has; a browser tells none, and may cut or scale a picture to the size asked for. A change turns the camera off and on again, a second without a picture. In the dark many cameras give fewer
pictures than they say.

**Several `Camera`s show one camera at once**, the same picture, each with its own size, `fillMode`, `mirrored` and `zoom`. The one
that has shown it longest decides on `resolution`, `frameRate`, `photoResolution` and `exposure`. The light is on while one of them wants it, and the last
`focusAt` counts.

**Mirrored**, as people know themselves, unless the camera is known to look away from the user.

**Zoom, light, focus and brightness.** What the camera that is on can do is in read-only props, for controls that show or hide
themselves:

```lua
local camera = Camera { "back", width = "fill", height = "fill" }
local pinched = false

Column {
    Box { width = "fill", height = "fill",
        camera,
        Canvas { width = "fill", height = "fill", -- over the picture, for the fingers
            onPointerPressed = function(_, e) if e.id == 1 then pinched = false end end,
            onGesture = function(_, g) pinched = true; camera.zoom = camera.zoom * g.scale end,
            onClicked = function(_, x, y) if not pinched then camera:focusAt(x, y) end end },
    },
    Slider { min = function() return camera.minZoom end, max = function() return camera.maxZoom end,
             value = function() return camera.zoom end, format = "%.1f x",
             onValueChanged = function(_, zoom) camera.zoom = zoom end },
    Switch { "Light", visible = function() return camera.hasTorch end,
             onCheckedChanged = function(_, on) camera.torch = on end },
    Slider { visible = function() return camera.maxExposure > camera.minExposure end,
             min = function() return camera.minExposure end, max = function() return camera.maxExposure end,
             value = function() return camera.exposure end, format = "%+.1f EV",
             onValueChanged = function(_, exposure) camera.exposure = exposure end },
}
```

- **`zoom`** is how many times larger things are than without it, from `minZoom` to `maxZoom`, and every camera has one: a phone's
  zooms by itself, with its lenses where it has several behind one camera; for the others the middle of the picture is shown
  larger, up to 4 times, with no more detail than it had. **Photos and recordings show what the preview shows**, at the
  same size in pixels, and a recording goes on through a change. `minZoom` is below 1 where a phone goes to its wide lens for it.
- **A value the camera hasn't got** becomes the nearest it has, and `onZoomChanged` tells. So `camera.zoom * g.scale` needs no
  limits of its own. While the camera is off any value is kept until it runs. Another `device` keeps the zoom too, as far as it goes there.
- **`torch = true`** has the camera's light on while the camera is, and where there is none (`hasTorch`) it does nothing. A photo's
  flash is [`capture`'s](#camera) `flash`.
- **`focusAt(x, y)`** has the camera focus on what is at that place of the element, in dp from its top left corner, as `onClicked`
  gives them, its own or that of a `Canvas` over it; zoomed, mirrored or cut off by `fillMode`, it is what is seen there. The camera also
  sets its brightness by the light at that place (a face against a bright window). One that can do only one of the two does that one:
  `canFocus` says whether it focuses, `canMeter` whether it measures the light, which most front cameras do though they
  can't focus. After 5 seconds the camera does both by itself again, as it does without it. It returns `false`
  when there is nothing to do: the camera can neither or isn't running, or the place is beside the picture.
- **`exposure`** is how much brighter than the camera would choose, in EV (what cameras call exposure compensation): `0` is as it chooses, `1`
  twice as bright, `-1` half as bright. The camera goes on following the light, and `focusAt` works with it. It goes from
  `minExposure` to `maxExposure`, both `0` for a camera without it, and is limited and kept as `zoom` is, told by `onExposureChanged`. A
  camera has steps, often thirds of an EV, and takes the nearest; `exposure` stays what was set. It takes a few pictures to get there, and as it is the
  camera's own, **photos and recordings have it too**.
- **What works where**: zoom everywhere; the light, the focus and the brightness on Android, and in a browser that gives them to a page (Chrome on
  Android does, for cameras that have them). On Windows and Linux `hasTorch`, `canFocus` and `canMeter` are `false` and there is no
  `exposure`: a webcam does it all by itself. A browser doesn't say whether a camera measures the light at a place: `canMeter` is `true` there
  for one that focuses on a place, and for a phone's.
- After another `device` was set, and while the camera is off, these props still say what the last one could, so that a slider
  doesn't jump.

**`capture()` takes a photo**: a future of a [`Picture`](#a-picture-taken), to save, to encode or to show in an `Image`.

```lua
local last = state { photo = nil }
Column {
    camera,
    Button { "Take a photo", enabled = function() return camera.status == "running" end, onClicked = async(function()
        -- As the camera saw it: mirrored, as the user sees themselves, a text in the photo would read backwards.
        last.photo = await(camera:capture { mirrored = false })
        await(last.photo:save(folder .. "/photo.jpg"))
    end) },
    Image { source = function() return last.photo and last.photo.source or "" end, height = 120 },
}
```

- **It is as shown**, so mirrored if the preview is, at that moment, by `mirrored = "auto"` too. `capture { mirrored =
  false }` gives what the camera saw, in which text reads right, and `{ mirrored = true }` always the mirrored one.
- **It is the whole picture**, zoomed as the preview is, upright however a phone is held (a phone held upright gives a portrait photo), whatever
  `fillMode`, `rounding` and the element's size leave of it on screen.
- **`flash = "on"`** lights the photo with the camera's light: it goes on, the camera gets used to it, the photo is taken, and it
  goes off again, about a second in all, in which the preview is lit too; a photo of the camera's own has its real flash. `"auto"` does so where the camera says that it is too
  dark, which only Android's do; `"off"` is the way without it. A camera without a light takes the photo at once.
- **It is as large as the stream**, `videoWidth` x `videoHeight`: about 1280 x 720 by itself, however many
  megapixels the camera has for its own app. It is there at once, being the picture shown. A larger `resolution`, `{ width = 1920, height =
  1080 }` or the last of the camera's `formats`, makes both larger: the preview then takes more memory and
  power, and may come at fewer pictures a second.
- **[`photoResolution = "full"`](#photos-in-the-cameras-own-size)** has an Android camera take a photo of its own instead, of up to 25 megapixels and with its
  real flash. It is what a camera app wants; it comes later, takes much more memory, and the camera has to stay on until it came.
- **It fails unless `status` is `"running"`**, with a message that says why: the camera is off, the user is being asked,
  there is none, another app has it, no picture has come yet. As the camera is on only while the element is seen, an app that
  wants a photo shows a `Camera`, as small as it likes, and takes the photo once it runs:
  `onStatusChanged = function(self, status) if status == "running" then ... end end`. The first pictures of many
  webcams are dark, so waiting a second longer is worth it. The `Picture` stays when the camera goes off.

**`record(path, options?)` records a video**, until `stopRecording()`: a future of what became of it. It is part of the
`recording` [feature](features.md#recording), which brings `camera`: a program has it when its build names `FEATURES
recording`. Elsewhere `record()` and `stopRecording()` raise "the recording feature isn't linked", and `recording` and
`recordedTime` are `nil`. **On Windows, Linux (with the system's FFmpeg: [what it needs](features.md#recording)), Android and in a
browser**, where a few things are [different](#recording-in-a-browser).

```lua
local camera = Camera { width = "fill", height = "fill" }
local last = state { text = "" }

local function clock(seconds) return ("%d:%02d"):format(seconds // 60, math.floor(seconds % 60)) end

local record = async(function()
    local ok, result = pcall(function()
        return await(camera:record(folder .. "/clip.mp4", { microphone = "default" }))
    end)
    if not ok then
        last.text = tostring(result) -- there is no file
    elseif result.ended == "stopped" then
        last.text = "Saved " .. result.path
    else
        last.text = "Saved up to where it ended: " .. result.message
    end
end)

Column {
    camera,
    Button { text = function() return camera.recording and "Stop " .. clock(camera.recordedTime) or "Record" end,
             enabled = function() return camera.status == "running" end,
             onClicked = function() if camera.recording then camera:stopRecording() else record() end end },
    Text { text = function() return last.text end },
}
```

- **The file** is an MP4 with H.264 video and AAC sound, made by the system's encoders, on the GPU where it has one. `path`
  is a full path that ends in `.mp4`, in a folder that is there. While it records, and until the file is whole, it is
  `<path>.partial`; then it takes the name, in place of a file that had it. So there is a file that plays or none, but for
  the partial one of a program that crashed.
- **On Android** `path` is a file in the app's own folder, `ui.storage.folder() .. "/clip.mp4"`. It takes no `content://`
  address (what `pickSaveFile` gives there), as a [`Picture`](#a-picture-taken)'s `save` doesn't.
- **For the user's gallery** hand the result on: [`saveToGallery(result, { move = true })`](lua-api.md#saving-to-the-gallery), a feature
  of its own.
- **The future's value** is a `RecordedVideo`: `path`, `format` (`"mp4"`), `duration` (seconds), `size` (bytes), `width` and
  `height` (upright), `ended` and `message`. It comes a moment after `stopRecording()`, when the file is finished.
- **Meanwhile** `recording` is `true`, from the call on, and `recordedTime` counts the seconds that are in it. The preview goes on,
  and `capture()` takes photos.
- **Sound** is recorded when `microphone` names one, in the words of a [`Microphone`](#microphone)'s `device`:
  `"default"` or an `id` of [`microphones()`](lua-api.md#microphones). It needs `FEATURES recording microphone` and
  `microphone` in the app's `PERMISSIONS`; without the `microphone` feature the call fails and says so. The microphone is on for the
  recording alone, and the user is asked for it then: the recording begins once they answered, and fails if they refuse
  (call it again without `microphone` for one without sound).
- **`quality`** is `"low"`, `"medium"` (as it is) or `"high"`: about 2, 4 or 8 million bits a second at 1280 x 720 and 30 pictures a
  second (15, 30 or 60 MB a minute), in proportion for other sizes and rates. A number is the picture's bits a second.
- **`mirrored`** is `capture()`'s: left out, as the picture is shown when the recording starts; `false`, as the camera saw it, in
  which text reads right.
- **The size and the rate** are the stream's (`resolution`, `frameRate`). A phone's recording stays upright as the phone was held
  when it began. When the encoder can't keep up, pictures are left out, never sound, and the preview isn't held up.

**A recording doesn't keep the camera on**: the camera is on only while it is seen, whatever it does. When it goes off the
recording ends with it, with a file that plays, and `ended` says why. So does one that can't go on by itself: an app that
is told `"failed"` still has what was recorded until then.

| `ended` | |
|---|---|
| `"stopped"` | `stopRecording()`. |
| `"off"` | The camera went off: the element wasn't seen any more or not `active`, the window was minimized, the app went to the background or ended. |
| `"changed"` | Another `device`, or another size or rate, was set, or the camera changed its pictures' size. |
| `"lost"` | The camera or the microphone failed or was unplugged. |
| `"failed"` | The recording itself couldn't go on; `message` says why: the encoder failed (what it still held is missing, up to about a second), the disk is full, or the file is as large as it can get (4 GB on Android). |

A GPU's encoder that fails in the first second is replaced by the one in software, and the recording goes on: its file
begins there, and `recordedTime` counts from 0 again. Later it can't be, as an MP4 is one encoder's. A disk counts as full
while there is still room for the file's end, about 20 MB.

The future fails only when there is no file: the camera isn't `"running"`, it is recording already, the microphone that was
asked for is missing, refused or silent, the folder isn't there, the disk is full already, it was stopped before its first
picture, or what was recorded can't be made a file that plays (the message says so, and nothing is left on the disk).
`recording:cancel()` on the future ends it and leaves no file.

**The app's own C++ can look at the pictures**, for what imlui doesn't do itself, such as reading a QR code with a library the app
brings: `frameListener = scanner.listener` hands them to a listener the app registered, a few a second, on a thread of its own, on every platform
([Reading a camera's pictures in your own C++](extending.md#reading-a-cameras-pictures-in-your-own-c)). Lua never sees pixels. A listener doesn't
turn the camera on, and one listener takes one `Camera`'s pictures at a time.

Its natural size is the picture's pixels as dp, upright; until the first one the `resolution` asked for, or 640 x 480.
Afterwards it keeps its size, off or on. With only `width` or `height` set the other follows the aspect ratio.

| Prop | Type | Default | Description |
|---|---|---|---|
| `device` | string | `"default"` | The positional value: `"default"`, `"front"`, `"back"` or the `id` of one of `cameras()`. |
| `active` | bool | `true` | Whether it may turn the camera on. |
| `resolution` | `"auto"` or `{ width, height }` | `"auto"` | The size to ask for, in pixels: `{ width = 1920, height = 1080 }`. |
| `frameRate` | `"auto"` or number | `"auto"` | The pictures a second to ask for. |
| `photoResolution` | `"stream"`, `"full"` | `"stream"` | How large `capture()`'s photos are: as the picture shown, or [the camera's own](#photos-in-the-cameras-own-size) where it takes some (Android). |
| `mirrored` | `"auto"` or bool | `"auto"` | Left and right swapped. `"auto"`: unless the camera is known to look away from the user. Anything else is reported, as a wrong name is. |
| `fillMode` | `"fit"`, `"stretch"`, `"crop"`, `"tile"` | `"fit"` | As [`Image`](#image)'s. |
| `zoom` | number | `1` | How many times larger things are, from `minZoom` to `maxZoom`. |
| `torch` | bool | `false` | The camera's light is on while the camera is. |
| `exposure` | number | `0` | How much brighter than the camera would choose, in EV, from `minExposure` to `maxExposure`. |
| `frameListener` | a listener or `nil` | `nil` | The app's own C++ that gets the camera's pictures ([how](extending.md#reading-a-cameras-pictures-in-your-own-c)). |
| `rounding` | number | `0` | The picture's corner radius (dp); not with `"tile"`. |
| `alt` | string | `""` | What a terminal shows in its place. |
| `status` | string, read-only | `"off"` | Above. |
| `currentDevice` | string, read-only | `""` | The `id` of the camera that is on. |
| `videoWidth`, `videoHeight` | integer, read-only | `0` | The picture's pixels, upright; `0` without one. |
| `videoFrameRate` | number, read-only | `0` | The pictures a second the camera says it gives; `0` when it doesn't say. |
| `minZoom`, `maxZoom` | number, read-only | `1` | What `zoom` can be with this camera; both `1` until one ran. |
| `hasTorch` | bool, read-only | `false` | It has a light, for `torch` and a photo's `flash`. |
| `canFocus` | bool, read-only | `false` | `focusAt()` focuses. |
| `canMeter` | bool, read-only | `false` | `focusAt()` sets the brightness by the light at that place. |
| `minExposure`, `maxExposure` | number, read-only | `0` | What `exposure` can be with this camera, in EV; both `0`: it has none, or none ran yet. |
| `recording` | bool, read-only | `false` | A `record()` goes on. With the `recording` feature. |
| `recordedTime` | number, read-only | `0` | The seconds recorded so far; `0` when it doesn't record. With the `recording` feature. |

**Methods:** `capture(options?)` (above): `mirrored`, `true` or `false`; left out, as the picture is shown; `flash`, `"off"` (as it is),
`"on"` or `"auto"`. `focusAt(x, y)` (above) returns whether it does anything. `record(path, options?)` (above): `microphone`, `quality`, `mirrored`. `stopRecording()` ends it; without one it does nothing. Both with the `recording` feature.

| Signal | Description |
|---|---|
| `onError(self, message)` | `status` became `"denied"`, `"missing"`, `"busy"` or `"error"`. Without a handler an `"error"` is a script error, as the script's or the system's fault; the others, which every app meets, are a line in the log. |
| `onZoomChanged(self, zoom)` | `zoom` was beyond what the camera can, and is the nearest now. |
| `onExposureChanged(self, exposure)` | The same of `exposure`. |

#### Photos in the camera's own size

A phone's camera has a sensor of 12 megapixels and more, of which the preview shows one or two. With `photoResolution = "full"`
`capture()` has an Android camera take a photo of its own, beside the preview, with what the phone does to make one better. That is what a camera app
wants. It isn't the default as it costs, all of it below: memory, a delay, a photo that can fail after it was asked for, and a second output of the camera also while no photo is
taken. The default, `"stream"`, has none of that: the picture shown, at once.

```lua
local camera = Camera { "back", photoResolution = "full", width = "fill", height = "fill" }
-- ...
local photo = await(camera:capture { flash = "auto" }) -- 4000 x 2250 of a 4000 x 3000 sensor
```

- **It shows what the preview shows**: the stream's proportions (a sensor of 4:3 with a stream of 16:9 gives its middle, without the top and the bottom), zoomed, turned
  and mirrored as `capture()`'s other photos. For all of the sensor ask for a stream of its proportions, `resolution = { width =
  1440, height = 1080 }`.
- **It comes later**: the camera takes it after it was asked to, then it is decoded: 0.4 to 0.8 seconds on
  Android's emulators (once 2.4 for the first one) for 2 megapixels; a phone's many more pixels take their own time. It is of that moment, not of the
  one shown when `capture()` was called. The preview goes on.
- **`flash`** is the camera's real one, short and brighter than its light: `"on"` measures with it first, which makes it about
  a second longer (1.5 seconds in all there); `"auto"` fires it where the camera says that it is too dark. With `torch` on the photo has that light instead.
- **Its file says what any photo's does**, [when it was taken](features.md#camera), and nothing else: the phone's own notes (its maker and model, a place) aren't passed on.
- **It takes memory**: a `Picture` is 4 bytes a pixel, 48 MB for 12 megapixels, and twice that while it is made. A photo is at most
  25 megapixels, 100 MB; a sensor with more has smaller ones too. [Release](#a-picture-taken) a `Picture` that was saved (`photo:release()`, or `local photo <close>`), and show the file
  [as small as it is seen](#image).
- **While it records** too: the recording goes on, and the flash is in it.
- **Set it before**: a change turns such a camera off and on again, a second without a picture, and ends a recording (`"changed"`).
- **The camera is opened for it** from the start, also while no photo is taken: it may keep a second, large picture ready, and a slow phone may give
  fewer pictures a second. An app that only shows, records or [reads](extending.md#reading-a-cameras-pictures-in-your-own-c) them leaves it at `"stream"`, which opens
  the camera for its pictures alone.
- **Android alone.** A camera without a photo larger than the stream, or one that can't have both at once (the log says so), gives the picture shown, as
  everywhere else: on Windows, on Linux and in a browser the prop changes nothing. The `Picture`'s `width` and `height` say what it became.
- **It fails** as any other, and also when the camera gives no photo within 10 seconds or goes off meanwhile: keep the element shown until the future is done.

#### Recording in a browser

The same Lua as [above](#camera) records there, by the browser's own `MediaRecorder`:

- **The file is a download**, once the recording has ended, under the last part of `path` (its folder means nothing there); the browser may
  ask its user about it, or number the name. `path` in the result is the download's name.
- **It is an MP4 with H.264 and AAC where the browser writes one**, as Chrome does. Elsewhere it is a WebM (VP9 or VP8, and Opus): then
  `format` is `"webm"` and the name ends in `.webm`, though the `path` asked for ends in `.mp4`. A WebM doesn't say in the file how long it
  is, so some players show no length and seek badly; `duration` is right.
- **It is in the browser's memory until it ends**, so a page that is closed, reloaded or crashes loses it. That makes it for minutes, not
  hours: 30 MB a minute at `"medium"` and 1280 x 720 (30 pictures a second), 1.8 GB an hour. Chrome holds up to 2 GB of such data in memory on a computer and puts
  more on the disk, up to a tenth of it; a phone gets a hundredth of its memory and 6% of its disk. Without room the future fails with "the browser
  has no room for it". For long ones take `quality = "low"` or a smaller `resolution`.
- **Mirrored** (as a webcam's or a front camera's preview is by itself) each picture is drawn once more before the browser encodes it, on the
  page's thread: an app that is busy for long may lose pictures of the recording. So it is for a camera that doesn't zoom by itself, as a computer's,
  zoomed or not, since a recording can't change over to it later. `mirrored = false` with a camera that does records its stream itself, without that.
- **When the browser's encoder fails**, `ended` is `"failed"` and what it had recorded is downloaded; the future fails when that is nothing.
- **Another tab in front, or a minimized window**, ends it with `"off"`, and the download comes at once; the future settles when the page is
  seen again. A phone that is turned changes the picture's size, which ends it with `"changed"`.
- **The browser asks for the microphone** at the first `record()` with one; the camera stays on meanwhile.

### Microphone

A microphone that is on, and how loud it is: a non-visual element, to put anywhere in the tree, whose `level` a meter
binds to. Part of the `microphone` [feature](features.md#microphone) (`FEATURES microphone`); elsewhere `Microphone` raises
"the microphone feature isn't linked". It works on Windows, Linux, Android and in a browser. It records nothing and plays nothing:
a [`Camera`](#camera)'s `record()` does, and turns the microphone on by itself.

```lua
local microphone = Microphone { active = false }

Column {
    microphone,
    Switch { "Microphone", checked = bind(microphone, "active") },
    ProgressBar { value = function() return microphone.level end },
    Text { visible = function() return microphone.status == "denied" end, "The microphone isn't allowed" },
}
```

**It is on only while an `active` one renders**, as a [`Camera`](#camera): a page that is hidden, a minimized window and an
app in the background turn it off (`status` `"off"`), and it comes back by itself. Being scrolled away doesn't, as it has no place. Several share one
microphone, which is on once. While it is on the app draws 30 frames a second, for the meter.

**The permission is asked for by the element**, when it is first on: the app declares `microphone` in its
[`PERMISSIONS`](getting-started.md#permissions). It asks once; after a refusal `status` is `"denied"` until the user
allows it in the settings, or the app sets `active` from `false` to `true` or calls `requestPermission("microphone")`. An
app that wants to explain first starts with `active = false`.

**In a browser** the browser asks, and that is `"asking"` too; `permission("microphone")` says nothing of it there
(always `"granted"`). Only a page from `https` or `localhost` has a microphone, any other gets an `"error"`. Before one is
allowed there is one "Microphone 1" with the id `"default"`. A browser may wait with the sound for the user's first
click or key in the page: `"starting"` till then (Chrome doesn't).

**Which microphone.** `"default"` is the system's default one at the moment it is turned on, and that one is kept until
it is unplugged, also when the user makes another the default. For a choice of the user's take the `id`s of
[`microphones()`](lua-api.md#microphones):

```lua
ComboBox {
    options = function()
        local options = { { "The system's", value = "default" } }
        for _, m in ipairs(microphones()) do options[#options + 1] = { m.name, value = m.id } end
        return options
    end,
    value = function() return microphone.device end,
    onValueChanged = function(_, id) microphone.device = id end,
}
```

| `status` | |
|---|---|
| `"off"` | Not `active`, or not rendered. |
| `"asking"` | The user is being asked for the permission. |
| `"denied"` | It isn't granted, or the system's privacy settings shut it off: `openAppSettings("microphone")`. |
| `"missing"` | There is no such microphone, or it was unplugged. One that is plugged in is taken at once. |
| `"starting"` | Turned on, no sound yet (a Bluetooth headset takes seconds); or the microphones are still being looked for. |
| `"running"` | |
| `"busy"` | Another app has it for itself, which only Windows and Linux without a sound server know. Tried again every 2 seconds. |
| `"error"` | Anything else: `onError`'s message. Tried again when the microphones change or it is turned on again. |

| Prop | Type | Default | Description |
|---|---|---|---|
| `device` | string | `"default"` | The positional value: `"default"` or the `id` of one of `microphones()`. |
| `active` | bool | `true` | Whether it may turn the microphone on. |
| `status` | string, read-only | `"off"` | Above. |
| `currentDevice` | string, read-only | `""` | The `id` of the microphone that is on. |
| `level` | number, read-only | `0` | How loud it is, for a meter, `0` to `1` on a scale of decibels, as ears hear: `0` is 60 dB below the loudest it can record, or less, `1` the loudest, where it is cut off; half the loudest is `0.9`. It rises at once and falls slowly. |

| Signal | Description |
|---|---|
| `onError(self, message)` | `status` became `"denied"`, `"missing"`, `"busy"` or `"error"`. Without a handler an `"error"` is a script error; the others are a line in the log. |

## Non-visual

`ApplicationWindow`, `Window`, `Dialog`, `Snackbar`, `ImGuiDemo`, `ModalNavigationDrawer` and `BottomSheet` are
non-visual too; they're described with their families above.

### Timer

A timer element. It **ticks even when it isn't rendered**: a `Timer` on a page that isn't shown, inside a
`visible = false` parent or in a `Loader` that shows something else still fires. It's a ticking element
(`Element::setTicking`): its `tick()` runs at the start of every frame, rendered or not, with its props synced
first, so it also sees `running` turn true through a binding. It ticks from the moment the element is created
until it's collected (or the script reloads). Use `running = false` to stop it. A `Timer` that a container drops (a
`Repeater` / `ListView` delegate rebuilt or removed because the model changed, a `Loader` or `Responsive` item
replaced) stops on the next frame when nothing else references it: the next frame collects garbage first
(only when a ticking element was in what was dropped). One
still referenced (a page kept in a table, an `id`) keeps ticking. See
[ticking elements](extending.md#ticking-elements). The engine wakes up for the next
trigger, so it keeps its rate without input. Each period starts where the last one ended, not at the frame that
fired it, so it doesn't drift; a frame that comes more than a period late fires once and skips the missed ones.

| Prop | Type | Default | Notes |
|---|---|---|---|
| `interval` | number | `1000` | Period in ms, > 0. Another value (0, negative, NaN, infinite) is reported as a script error, and the timer doesn't fire until it gets a valid one. |
| `running` | bool | `true` | **two-way.** Starting it (again) restarts the period. A one-shot writes `false` back when it fires. Props sync once per frame, so `running = false` then `true` before the next frame is no change: use `restart()`. Under a function binding (`running = function() ... end`), which the timer can't write, a one-shot stays stopped until the function has returned `false` and then `true` again. |
| `repeat` | bool | `true` | `false` fires once. `repeat` is a Lua keyword: write `["repeat"] = false` (and `t["repeat"]`). |
| `triggeredOnStart` | bool | `false` | Also fires when it starts running. |

**Methods:** `timer:restart()` starts the period over now (and fires `triggeredOnStart`), running or not; a
stopped timer gets `running = true`.
**Signals:** `onTriggered(self)`; `onRunningChanged(self, false)` when a one-shot stops itself.
**Two-way:** `running`.

```lua
local fb = state { seconds = 0 }
Timer { interval = 1000, onTriggered = function() fb.seconds = fb.seconds + 1 end }
Timer { interval = 3000, ["repeat"] = false, running = bind(s, "toast"), onTriggered = hideToast }
```

For timers without an element, see [`setInterval` / `setTimeout`](lua-api.md#timers-and-frames).

### Shortcut

A keyboard shortcut: `onActivated` runs when its key chord is pressed. Unlike a `Timer`, it is **active only while
it renders**: a `Shortcut` in a closed `Dialog`, on a page a `Loader` or `If` doesn't show, under a `visible = false`
parent or in a row culled out of view doesn't fire. Put it where it applies: in the dialog, the page or the panel
whose key it is; an app-wide key goes at the top of the tree with `scope = "app"`. It is the only way to bind a key:
imlui binds no app keys of its own (apart from the dev reload hotkeys and [Back](lua-api.md#onbackfn---stop)), an app
picks its own. (It replaced the `shortcut(keys, fn)` function, which was removed.)

| Prop | Type | Default | Notes |
|---|---|---|---|
| `keys` | string \| string[] | `""` | The positional value: `Shortcut { "F5" }` or `Shortcut { { "UpArrow", "K" } }`, as `keys = "F5"` or `keys = { "UpArrow", "K" }` (given both ways, `keys` wins). A key chord (`"Ctrl+S"`, `"F5"`, `"Shift+Slash"`, `"Ctrl+Shift+P"`: see **Keys** below), or a list of them, any of which fires it; the first is the one hints show. A chord it can't read is reported as a script error naming it (`Shortcut.keys: 'Ctrl+Nope': unknown key 'Nope'`), and left out; a value that is neither a string nor a list is reported too. |
| `repeats` | bool | `false` | `true`: fires again and again while its key is held, at the pace of a text field's arrows (a seek, a volume). `false`: once per press. |
| `scope` | `"layer"` \| `"app"` | `"layer"` | `"layer"`: fires while the layer it renders in is on top (see below). `"app"`: whatever layer is on top, as long as it renders (an app-wide key: full screen, zoom). |
| `hint` | string | — | A short text for a hint line (a [`KeyHints`](#keyhints)). `nil`, `false` or `""`: not listed in hints; it still works. A function binding is read every frame. |
| `priority` | number | `0` | For hint lines: higher ones are shown first and kept longest when there is no room. |
| `keyLabel` | string | `""` | How hints show the key, instead of the chord as written (`"⌘S"`, `"Enter"`). |
| `description` | string | `""` | A longer text, for help screens. |

`enabled = false` (the [common prop](#common-props), its own or a container's) makes it inactive: it doesn't fire,
leaves its key to another `Shortcut` on the same chord, and isn't listed by `ui.shortcuts()`. A `Shortcut` without
`onActivated` is **hint-only**: it describes a key that imlui or a control handles itself
(`Shortcut { "Escape", hint = "close" }` in a `Dialog`, which closes on Escape anyway) and never takes the key.

**The hint of a key that a text field takes** goes while the field is typed in, as the `Shortcut` doesn't fire then: Enter,
Escape, the arrows and what types a character aren't in `ui.shortcuts()` and [`KeyHints`](#keyhints) meanwhile, F5 and
Ctrl+S stay. What the key does *in* the field (its `onAccepted`, its `onCanceled`) is another thing to say, so say it with a
hint-only `Shortcut`, which is always listed, shown while the field is typed in:

```lua
TextField { text = bind(s, "message"), focused = bind(s, "typing"), onAccepted = send },
Shortcut { "Enter", hint = "open", onActivated = open },                               -- while nothing is typed
Shortcut { "Enter", hint = "send", visible = function() return s.typing end },         -- hint-only: the field sends
```

**Signals:** `onActivated(self)`.

**Keys.** A chord is modifiers `Ctrl` (or `Control`), `Shift`, `Alt` and `Super` (or `Cmd`, `Win`), and one key by its
ImGui name (`A`, `F11`, `Escape`, `Enter`, `Space`, `Delete`, `Equal`, `Slash`, `LeftArrow`, ...), joined by `+`, in
any case and spacing. In a terminal a character typed with Shift is named as on a US keyboard (`"Shift+Slash"` is `?`,
see [Keys and the mouse](terminal.md#keys-and-the-mouse)); [`keyLabel()`](lua-api.md#keylabelkeys---string-keypartskeys---list)
shows a chord as the user presses it.

- **The mouse wheel**: `"Ctrl+WheelUp"` and `"Ctrl+WheelDown"` (other modifiers may join Ctrl) fire once per notch; a
  touchpad's fractions of a notch add up. The wheel needs Ctrl, as without it it scrolls: `"WheelUp"` is an error. A
  zoomable [`ScrollView`](#scrollview) or `ListView` under the mouse takes the wheel first, and the `Shortcut` doesn't
  fire then.
- **`"AppBack"`** is Android's Back or a keyboard's Browser Back key: a `Shortcut` on it that fires takes the
  press before imlui's own handling of Back (a `Dialog` or a menu doesn't close, the app's `onBack` handlers don't
  run, Android doesn't minimize). Prefer [`onBack`](lua-api.md#onbackfn---stop), which runs only when nothing in the UI
  took the press.

**Layers.** The content of each OS window is a layer. Each open modal surface is a layer over it: a `Dialog`, a
`BottomSheet`, a `ModalNavigationDrawer`, imlui's own dialogs (the file picker); nested ones stack. An open menu,
`ComboBox` list or flyout is a layer on top too, so the window's keys are quiet while it is open, and the `Shortcut`s
rendered inside the menu belong to it. A `Shortcut` belongs to the layer it renders in. Only the top layer's
`Shortcut`s fire, plus those with `scope = "app"` from any layer that rendered; only the OS window with the keyboard
focus counts (a `Window` dragged out of the app window is a window of its own). One exception: an open menu, list or
flyout closes on **Escape** first, so an app-scope `Shortcut` on Escape (with any modifiers) is quiet while one is open
and fires on the next Escape, once nothing such is open (an open `Dialog` doesn't quiet it: it fires there as any
app-scope key).

**A key goes to what was on screen when it was pressed.** A press is matched at the start of the next frame, where
`onFrame` callbacks run, before the tree renders, against the `Shortcut`s that rendered on the frame before and its top
layer. So the action runs before the frame renders, as an `onFrame` callback would: a search field it shows and
focuses takes what is typed from the frame after. The Escape that closes a menu doesn't also fire the window's Escape
(the menu was on top). And a `Dialog` a script opened (`s.open = true`) that hasn't shown yet doesn't take keys yet:
a key pressed before its first frame goes to the `Shortcut`s behind it, as they were what the user saw. An action that
must not run then checks in its `onActivated` (`if s.open then return end`): `enabled` is read as the `Shortcut`
renders, so it takes effect from the frame after too.

**Who wins a press.** One press runs one `Shortcut`. Of the enabled ones with `onActivated` on its chord, a top-layer
one beats an app-scope one; among those, the one inside the container that holds the keyboard focus wins (the one
nearer the focused control: inside more of its containers), then the first in tree order. While a text field is
typed in, a key that types a character (a letter, a digit, punctuation, Space or the keypad's, alone or with Shift)
types instead of firing; the others still fire (PageDown, F5, Ctrl+S), unless the field uses them itself (its Home,
End and arrows), and Escape ends the typing first: the field's [`onCanceled`](#textfield--textarea) tells, and the `Shortcut` fires for the next one. A
chord's modifiers must match exactly (`"Ctrl+S"` doesn't fire for Ctrl+Shift+S).

**A focused control and a `Shortcut` on the same key.** A control whose focus ring shows (reached with Tab, an arrow
key or `focus()`) keeps the keys it uses itself; every other key is the `Shortcut`s'. After a mouse click the control
has the focus without a ring, and a `Shortcut` comes first; without one, a clicked `Slider`, `Chip` or
`Calendar` still uses its own keys, while Space and Enter press nothing until the ring shows (a `Calendar`'s day aside).
The keys a control uses:

| Control | Keys |
|---|---|
| Every control that can be clicked | Space, Enter: they press it |
| [`Slider`](#slider) | Left, Right, Home, End, PageUp, PageDown; not Space and Enter |
| A dismissible [`Chip`](#chip) | also Delete, Backspace |
| The days of a [`Calendar`](#calendar) | also the arrows, Home, End, PageUp, PageDown |
| A row of a [`Table`](#table) with `selection = "multiple"` | also Ctrl+A, and Space and Enter with Ctrl and Shift |
| What has a [`contextMenu`](#contextmenu) | also the Menu key, Shift+F10 |
| A selectable [`Text`](#text) with a part selected | Ctrl+C, Ctrl+A, and with Shift the arrows, Home and End, ring or not |
| A text field being typed in | what types a character, and its editing keys (Ctrl+A, Ctrl+C, the arrows, ...), ring or not |

So Space plays and pauses wherever the mouse clicked last, and still presses the button Tab went to. The arrows that only
move the focus from one control to the next (or one row of a `Table`) are no control's own: a `Shortcut` on them comes
first. A disabled control keeps none.

**A held key** fires a `Shortcut` once, on the frame it goes down, or with `repeats` again and again until it is let go,
the modifiers change or another `Shortcut` wins the key. In a [terminal](terminal.md#keys-and-the-mouse) a held key
can't be told from one pressed again and again, so there every `Shortcut` repeats.

[`ui.shortcuts()`](lua-api.md#shortcutselement---list) lists the active ones (for a hint bar or a help screen), without
the keys a focused control keeps at the moment; when that list changes (a dialog opened, a hint changed) one more frame is rendered, so what shows it is current. An error
in `onActivated` is reported like any handler's.

```lua
Column {
    Shortcut { "Ctrl+S", hint = "Save", onActivated = save },
    Shortcut { keys = { "F11", "Alt+Enter" }, scope = "app", hint = "Full screen",
               onActivated = function() window.fullscreen = not window.fullscreen end },
    Shortcut { "Ctrl+F", hint = "Find", enabled = function() return s.hasDocument end, onActivated = openFind },
    Dialog { title = "Rename", open = bind(s, "renaming"),
        Shortcut { "Ctrl+Enter", hint = "Rename", onActivated = rename }, -- only while the dialog is up
        Shortcut { "Escape", hint = "Cancel" },                           -- hint-only: the Dialog closes itself
        TextField { text = bind(s, "name") },
    },
}
```

---

## At a glance

### Two-way props

| Element | Two-way props |
|---|---|
| `Window`, `Dialog`, `ImGuiDemo`, `ModalNavigationDrawer`, `BottomSheet` | `open` |
| `TabBar` | `currentIndex` |
| `RadioGroup`, `SegmentedButton`, `ComboBox` | `value` |
| `Section`, `TreeNode` | `expanded` |
| `Checkbox`, `Switch`, `RadioButton`, `Chip` (checkable filter), `IconButton` (toggle), `MenuItem` (checkable) | `checked` |
| `Slider`, `SpinBox` | `value` |
| `TextField`, `TextArea` | `text` |
| `ColorPicker` | `color` |
| `DatePicker`, `Calendar` | `date` |
| `TimePicker` | `time` |
| `Table` | `currentRow`, `selectedRows`, `sortColumn`, `sortDescending` |
| `Timer` | `running` |
| `AudioPlayer`, `Video` | `playing`, `position`; `Video` also `volume`, `muted`, `fullscreen`, `audioTrack` |
| `ScrollView`, `ListView` | `zoom`, `contentX`, `contentY`, `refreshing` |
| `Snackbar` (internal) | `shownAt` |

Each also emits `on<Prop>Changed(self, value)` when written back ([above](#values-that-come-back-from-c)). An
overlay's close emits `onOpenChanged(self, false)` also under a function binding, which it can't write.

### Signals

| Element | Signals |
|---|---|
| `Snackbar` | `onAction(self)` |
| `ScrollView`, `ListView` | `onRefresh(self)` |
| `TopAppBar` | `onNavigationClicked(self)` |
| `Text` | `onLinkClicked(self, link)` |
| `NavigationItem`, `Button`, `IconButton`, `RadioButton`, `ListItem`, `MenuItem`, `Menu` (`split`) | `onClicked(self)`; `ListItem` also `onTrailingClicked(self)` |
| any other visual element (`Card`, `Column`, `Text`, ...) | `onClicked(self, x, y)`, `onHoveredChanged(self, hovered)`, `onPressedChanged(self, pressed)` ([common props](#common-props)) |
| `Timer` | `onTriggered(self)` |
| `Shortcut` | `onActivated(self)` |
| `Chip` | `onClicked(self)`, `onDismissed(self)` |
| `Slider` | `onReleased(self, value)` |
| `TextField`, `TextArea` | `onTextChanged(self, text)`, `onCanceled(self)`, `onTrailingClicked(self)`; `TextField` only: `onAccepted(self, text)`, `onArrowPressed(self, direction)` (`arrowKeys`) |
| `ColorPicker` | `onColorChanged(self, hex)` |
| `DatePicker` | `onDateChanged(self, date)`, `onRejected(self, text)` |
| `Calendar` | `onDateChanged(self, date)` |
| `TimePicker` | `onTimeChanged(self, time)`, `onRejected(self, text)` |
| `Table` | `onRowClicked(self, row)` |
| `Canvas` | `onPaint(self, p)`, `onClicked(self, x, y)`, `onPointerPressed(self, e)`, `onPointerMoved(self, e)`, `onPointerReleased(self, e)`, `onPointerHovered(self, e)`, `onPointerLeft(self, e)`, `onGesture(self, g)` |
| `Image` | `onError(self, message)`, `onStatusChanged(self, status)` |
| `DockSpace` | `onLayoutChanged(self, layout)` |
| `AudioPlayer`, `Video` | `onEnded(self)`, `onError(self, message)` |
| `Camera` | `onError(self, message)`, `onZoomChanged(self, zoom)` |
| `Microphone` | `onError(self, message)` |

### Non-visual elements

`ApplicationWindow`, `Window`, `Dialog`, `BottomSheet`, `Snackbar`, `ImGuiDemo`, `ModalNavigationDrawer`, `MenuBar`,
`Timer`, `Shortcut`, `Microphone`.

## Custom elements

Every element above is a C++ class derived from `imlui::Element`, with a static `declare(TypeBuilder<T>&)` that
lists its properties, signals, default property and so on. Register your own the same way and use it like a
built-in (registering under a built-in's name replaces it):

```cpp
engine.registerType<Gauge>("Gauge");
```

```lua
Gauge { id = "cpu", value = bind(s, "cpu"), label = "CPU", onPeak = function(self, v) ... end }
Button { "Reset", onClicked = function() cpu:reset() end }
```

`ui.types()` lists the registered names. See [Registering C++ types](extending.md) for the whole API, and the
element modules in `src/imlui/ui/elements/` for real examples.
