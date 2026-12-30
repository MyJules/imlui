# Registering C++ types

imlui UIs are written in Lua, but the interesting work of an app usually happens in C++. This page shows how to
expose C++ to Lua the way Qt exposes C++ to QML (`qmlRegisterType`, `Q_PROPERTY`, `Q_SIGNAL`, `Q_INVOKABLE`
and singletons):

- an **element type** is a C++ class that scripts instantiate like a built-in: `Gauge { value = ... }`
- a **singleton** is one C++ object that scripts see as a global: `backend.load`, `backend:tick()`

Both declare their properties, signals and methods once, in a static `declare()` function, and get conversion,
bindings, two-way write-back, signal dispatch and lifetime handling for free.

```cpp
import imlui;
import imlui.embedded.my_app; // main.lua and friends: imlui_add_resources(my_app resources/resources.lua NAME my_app)

class Gauge final : public imlui::Element {
public:
    static void declare(imlui::TypeBuilder<Gauge>& type) {
        type.property("value", &Gauge::value, &Gauge::setValue)
            .property("label", &Gauge::label, &Gauge::setLabel)
            .signal("onPeak")
            .method("reset", &Gauge::reset);
    }

    void render(imlui::Frame& frame) override; // draw with skin() controls, draw:: helpers or frame.drawList()

    double value() const { return m_value; }
    void setValue(double v) {
        if (m_value < 0.9 && v >= 0.9) emit("onPeak", v);
        m_value = v;
    }
    const std::string& label() const { return m_label; }
    void setLabel(std::string l) { m_label = std::move(l); }
    void reset() {
        m_value = 0;
        notify("value"); // tell Lua: writes the value back, emits onValueChanged, requests a frame
    }

private:
    double m_value = 0;
    std::string m_label;
};

int main(int argc, char** argv) {
    imlui::Engine engine{imlui::defaultConfig(argc, argv, imlui::embedded::my_app::packages())};
    engine.registerType<Gauge>("Gauge");

    Backend backend;                              // derives imlui::ScriptObject, has a declare()
    engine.registerSingleton("backend", backend); // the Lua global `backend`
    return engine.run();
}
```

```lua
local s = state { cpu = 0.4 }

Gauge { id = "cpu", value = bind(s, "cpu"), label = "CPU",
        onPeak = function(self, v) snackbar(("%s peaked at %.0f%%"):format(self.label, v * 100)) end,
        onValueChanged = function(self, v) print("now", v) end },
Button { text = "Reset", onClicked = function() cpu:reset() end },
Text { text = function() return ("load %.0f%%"):format(backend.load * 100) end },

backend.onLoadChanged = function(v) print("load", v) end
```

[Getting started](getting-started.md#using-imlui-in-your-app) has the skeleton of an app around it.

## Contents

- [Element types](#element-types): `Element`, `render(Frame&)`, the lifecycle hooks, custom layouts (layout boxes, the
  layout cache)
- [Declaring members](#declaring-members): `TypeBuilder<T>`: properties, raw properties, signals, methods, docs (`doc`),
  `nonVisual`, `defaultProperty`, the size policy (`fillsWidth`), [intrinsic sizes](#intrinsic-sizes), aliases,
  subclasses (`extends`)
- [Property sync](#property-sync): how Lua values reach the setters every frame
- [Telling Lua about changes](#telling-lua-about-changes): `notify` and `emit`
- [Singletons](#singletons)
- [Value conversion](#value-conversion): `LuaConvert<T>`, enums and structs, your own types, Lua callbacks
  (`LuaFunction`)
- [List models](#list-models): `ListModel`, `VectorModel<T>`: C++ rows for a `Repeater` or `ListView`, row-level
  notifications, keys, a row cap, threads (`appender`, `onApplied`), filling one for a script
- [Lifetime](#lifetime) and [hot reload](#hot-reload)
- [Resources and the host config](#resources-and-the-host-config): mounts, the entry script
- [Editor support: Lua definitions](#editor-support-lua-definitions): LuaLS `---@meta` files of the DSL and the
  registered types, `--lua-defs <dir>`, hover docs, the `luaType` hook
- [Testing elements](#testing-elements): the headless frame harness
- [Skins](#skins): the look of the controls: subclass `Skin`, override what you draw, `registerSkin` (with a
  `Design` for the seed, tokens, type ramp, fonts, icons and ImGui style),
  `theme { design = ... }`; [adding a design](#adding-a-design), walked through with the test skin `"flat"`
- [Adding a feature](#adding-a-feature): an optional part a program links only when it names it in `FEATURES`;
  [feature looks](#feature-looks): its controls' look per skin, and [BASE skins](#base-skins)
- [Threading and frame requests](#threading-and-frame-requests): `runAsync` (and its `Task`), [futures](#futures)
  (`Future<T>`, `Promise<T>`, `runAsyncThen`, guarantees, combinators: `delay`, `withTimeout`, `race`, `all`;
  progress, Lua futures as arguments), `Live<T>`, the background pool;
  [ticking elements](#ticking-elements)
- [Reading a camera's pictures in your own C++](#reading-a-cameras-pictures-in-your-own-c): `FrameListener`; a QR decoder
- [The built-ins as examples](#the-built-ins-as-examples)
- [Reference](#reference): modules and classes

## Element types

An element type derives from `imlui::Element` (module `imlui.types.element`), is default-constructible, and
registers with `Engine::registerType<T>(name)`, usually before `engine.run()`. A registration takes effect at
once, in a running Lua state too: elements created from then on get the type (registering a name again replaces
it, and elements that already have an instance keep it). The name must start with a capital letter, like every
element constructor. An element name of an optional feature the program links (`Plot` with `FEATURES charts`) is the
feature's: `registerType` throws `std::invalid_argument` naming it (one type per name). A singleton may take a linked
feature's name, or a built-in's: scripts' bare name is then the app's, `ui.<name>` stays imlui's, and a dev build logs
it once ([Names](lua-api.md#names)). A name of a feature the program doesn't link is the app's to take, singleton or
type: the build's check of the app's scripts asks the program for those names, so it doesn't take a use of one for
the feature's ([An app's name and a feature's](features.md#an-apps-name-and-a-features)).

```cpp
class Element : public ScriptObject {
public:
    virtual void render(Frame& frame) = 0; // every rendered frame the element is visible
    virtual std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth); // size before rendering
    virtual bool contentFillsWidth(const Frame& frame); // fills because of what it holds (a container)
    virtual void componentComplete();      // once: right after the first property sync (before the first render)
    virtual void destroyed();              // right before the instance is destroyed (no Lua access any more)
    virtual void tick(double now);         // every frame while ticking, rendered or not (see Ticking elements)
    virtual void dropped();                // while ticking: its container dropped it (see Ticking elements)

protected:
    void setTicking(bool on);              // turns tick() on or off
};
```

Every built-in element is written this way, so the built-ins are the reference examples: see
[the built-ins as examples](#the-built-ins-as-examples).

`render()` draws the element at the ImGui cursor. Everything the built-in elements can do is available through the
`Frame` (module `imlui.types.frame`):

| `Frame` member | What |
|---|---|
| `renderChildren()` | Renders the children top to bottom. Inline containers (`Repeater`, `If`, ...) are spliced in. |
| `renderStack()` | Renders the children with the `spacing`/`align` props, like `Column`. |
| `renderChildren(node)`, `renderStack(node)` | The same for another element's children, e.g. the current tab's content: `frame.renderStack(child.node())`. |
| `forEachChild(f)` | Custom layouts: `f(Frame::Child& child)` is called for every **visible** child (inline containers spliced in). Place the cursor, then `child.render()`. See [Child handles](#child-handles). |
| `withElementProp(key, f)`, `renderElementProp(key)` | A prop whose value is an element (`menuBar = MenuBar { ... }`, `header = ...`): `f(Frame::Child&)` is called when it's set and visible; `renderElementProp` just renders it at the cursor. |
| `attachMenu(clicked)` | The `menu` prop (a `Menu` element) as a popup anchored to the last item: opened when `clicked`, rendered while open. Call it right after the widget that opens it. |
| `size(key)` | A size prop in pixels, read like the built-ins read `width`/`height` (`> 0` fixed, `-1` for `"fill"`, 0 when unset). An unset `width` of a type declared [`fillsWidth()`](#nonvisual-defaultpropertyname-and-fillswidth) reads as `-1` (fill): the size policy lives in the type, not in the widget. Pass it to the `md::` widgets, which resolve it (0 is their natural size). |
| `available()` | The space available at the cursor (`ImVec2`, pixels): the width to the right edge of the layout box the parent gave (a fixed `Column`, a `Row` share, a `Grid` cell, else the window's content region), and the height left in the window. Use it instead of `ImGui::GetContentRegionAvail()`, which only knows the window. |
| `resolvedWidth(natural = 0)`, `resolvedHeight(natural = 0)` | `width` / `height` (`size()`) resolved to pixels against `available()` with the one size rule every element follows (`resolveSize`, module `imlui.runtime.item_size`): fixed, fill, `natural` when unset; a type that fills by default fills. Use it when the element sizes itself (`ImGui::Dummy`, a draw-list box). |
| `labelId(text, id)`, `alignFactor(align)` | `"text###id"` for labels whose text changes (the skins show all of `text`, a `##` in it too: `widgets::visibleLabel` ends it at the last `###`; pass a label ImGui draws itself through `widgets::imguiLabel`); an `Align` (`Align::Start`/`Center`/`End`, module `imlui.types.props`) as 0/0.5/1. |
| `dp(v)` | dp to pixels at the current scale (monitor content scale times the user zoom). |
| `drawList()` | The current window's `ImDrawList*`. Use the [md shape helpers](development.md#adding-an-element) (`strokeArc`, `fillRoundRect`, `textTop`, ...) for Material-quality shapes; they build nothing outside the clip rect, and `draw::rectVisible(dl, a, b)` lets your own drawing skip an off-screen element the same way. |
| `requestFrame()`, `requestFrameAfter(s)` | Frames are [rendered on demand](architecture.md#on-demand-rendering): anything that changes on its own asks for the next one. |
| `theme()`, `scheme()` | The current theme and Material color scheme. The md surface stack (`widgets::pushSurface`/`popSurface`/`surfaceColor`, `imlui.widgets`) works as in the widgets. |
| `images()` | The `ImageCache` (module `imlui.image.image_cache`) that `Image` draws from: `images()->get("app:/x.png")` gives a decoded image (`ready()`, `width()`, `texture()` for `drawList()->AddImage`), or its `error()`. A user's file is named by its [address](lua-api.md#a-file-of-the-users-as-a-source): give the size it is drawn at too, `get(path, shownSize(size, fillMode))`, or it is kept whole (`width()` and `height()` are the file's own either way), and `check = true` the first time, to have a changed file read again. The reference is valid until the end of the frame: an image not drawn for two frames may be evicted (the cache's byte budget) and is decoded again on the next `get`. Null when the host set none. |
| `setWindowTitle(title)` | The native window title (what `ApplicationWindow`'s `title` sets). |
| `node()` | The element table as a `luaui::Node`: an escape hatch to raw Lua (`node().pushRaw("__children")`, a painter callback, a table of rows). |
| `renderer()` | The renderer as the type layer sees it, a `RenderHost` (`imlui.types.render_host`), for the rare layout the members above don't cover (`Box` walks every child, hidden ones too, with `renderer().forEachChild`). Its culling and the stack layout's `StackFlow` are the whole `Renderer`'s: `Renderer::of(frame.renderer())` (`imlui.ui.renderer`). Prefer the members. |

### Child handles

`Frame::Child` is a lightweight handle, valid inside the callback that gives it:

| `Frame::Child` member | What |
|---|---|
| `render()` | Renders the child at the cursor through the renderer, with the same per-element wrapper as everywhere (see below). False if it's hidden or unknown. Afterwards a visual child is the last ImGui item (`ImGui::GetItemRectSize()`), and its size is in the layout cache for the next frame. |
| `render(right)` | The same inside a layout box ending at screen x `right`: the child's available width (fills, `align`, text wrapping, raw ImGui item widths) is `right - cursor x`. How a layout gives a child less than its own width (a `Row` share, a column of a custom grid). |
| `renderUnseen()` | Renders the child measured but not drawn (clipped away) and asks for another frame: for a child you can't place yet because `expectedSize()` is unknown (its first frame), so it doesn't flash in the wrong place. |
| `fillsWidth()` | Whether the child fills the available width: `width = "fill"`, or no `width` on a type that fills by default (`fillsWidth()` / `fillsWidthWhen()` in its `declare`) or on an element that fills by its content (`Element::contentFillsWidth`: a `Column` holding a fill, a `Row` with fills or a `justify`). Read it before rendering to share space, like `Row`. Syncs the child's properties; computed once a frame. |
| `isVisual()` | False for non-visual types (`Timer`, `Dialog`, ...). Layouts render those where they are and don't place, count or space them. |
| `node()`, `type()` | The child's element table and its type name (`"Spacer"`). |
| `id()` | A stable ImGui ID for the child in the parent's ID scope: the key of its size in the layout cache, and for your own per-child state in `ImGui::GetStateStorage()`. |
| `intrinsicSize(maxWidth)` | The child's [intrinsic size](#intrinsic-sizes) with `maxWidth` available, when it can tell before rendering (the built-in leaves, stacks of children that can, your own); `nullopt` otherwise. Pass the width the child will render in (a fill's size depends on it). Syncs its properties; computed once a frame per `maxWidth`. |
| `expectedSize(maxWidth)` | What a layout should place the child by: its intrinsic size, else its size on the last frame (the layout cache), else `nullopt` (its first frame). |
| `expectedWidth(maxWidth, fallback)`, `expectedHeight(maxWidth, fallback)` | `expectedSize()`'s width / height, or `fallback`, **and** a note to the layout cache that you place the child by it: if the child then renders at another size (by more than half a pixel), another frame is requested, so the layout settles even when nothing else asks for frames. Use these for placement. |
| `lastWidth(fallback)`, `lastHeight(fallback)` | The same from the layout cache only: the child's size when it was last rendered, or `fallback`. |
| `as<T>()` | The C++ instance of a typed child as a `T*`, with its declared properties **synced first**, so the parent reads this frame's values (`child.as<Tab>()->title()`). `nullptr` when the child isn't a typed element or not a `T`. `syncProperties()` does the sync and returns the `ScriptObject*`. |

```cpp
// A simplified Row: each child gets an equal column of the available width, vertically centered in the tallest.
void Columns::render(imlui::Frame& frame) {
    const ImVec2 start = ImGui::GetCursorScreenPos();
    int n = 0;
    frame.forEachChild([&](imlui::Frame::Child& child) { n += child.isVisual() ? 1 : 0; });
    const float colW = n > 0 ? frame.available().x / static_cast<float>(n) : 0.0f;
    // Pass 1: the sizes the children are expected to take in their column (intrinsic, else last frame's).
    float tallest = 0.0f;
    bool unknown = false;
    frame.forEachChild([&](imlui::Frame::Child& child) {
        if (!child.isVisual()) return;
        unknown = unknown || !child.expectedSize(colW);
        tallest = std::max(tallest, child.expectedHeight(colW));
    });
    // Pass 2: place and render.
    float x = start.x, bottom = start.y;
    frame.forEachChild([&](imlui::Frame::Child& child) {
        if (!child.isVisual()) { child.render(); return; }   // a Timer, a Dialog, ...
        const float h = child.expectedHeight(colW);          // the cache checks it against what renders
        ImGui::SetCursorScreenPos({x, start.y + std::max(0.0f, (tallest - h) * 0.5f)});
        if (unknown) {
            const imlui::layout::BoxScope box{imlui::layout::boxTo(x + colW)};
            child.renderUnseen();                            // a first frame: measure, show it on the next
        } else {
            child.render(x + colW);                          // fills in the child stop at its column
        }
        bottom = std::max(bottom, ImGui::GetItemRectMax().y);
        x += colW;
    });
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy({std::max(1.0f, x - start.x), std::max(1.0f, bottom - start.y)}); // the layout's own extent
}
```

How a container lays out its children, in short: **constraints go down** (give each child a layout box:
`child.render(right)`, or a `layout::BoxScope` around several), **sizes come up** (place children by
`expectedWidth`/`expectedHeight`, which are this frame's intrinsic sizes or last frame's measured ones), and the
layout cache **converges** (a size you placed by that turns out stale requests another frame). Ask a child with the
width it will render in: a fill's size depends on it (a `Row` asks its fills with their share). If your container's
own size follows from its children's, give it an [intrinsic size](#composed-sizes) too, so containers around it place
it on its first frame. Read sizes in the ID
scope the children render in (inside your `BeginChild`, if you open one). Never keep your own copies of children's
sizes in `ImGui::GetStateStorage()` or members: the cache drops the sizes of elements that went away, and the
copies would miss the convergence. For a size of your own that you place by before you know it (a shadow drawn
under content of last frame's height, a total), use the cache directly (module `imlui.runtime.layout_cache`):
`layout::lastSize(id)`, `layout::assumeWidth/assumeHeight(id, used)` before, `layout::recordSize(id, size)` after.

Layout boxes (module `imlui.runtime.layout_box`, namespace `imlui::layout`) are what `available()` reads. To give all
your children a narrower width, push one around them: `const layout::BoxScope box{layout::boxTo(right)};` (for one
child, `child.render(right)` does it). An element that opens its own region (`ImGui::BeginChild`, a popup) can push
`layout::BoxScope{layout::regionBox(), layout::Mirror::None}` after it; without one, its children measure that window's
content region anyway. A region that **takes its content's size** (an `ImGuiWindowFlags_AlwaysAutoResize` window, a
popup) must push `layout::BoxScope{layout::shrinkToFitBox(minWidth, maxWidth)}` instead: there a fill is `minWidth`,
never the window's current width (which would keep the window from ever shrinking), and text wraps at `maxWidth`. An
item that spans the window but needs its own width (a menu row) takes `layout::claimWidth(natural)`: the fill width,
which grows to the widest claim from the next frame on. For begin/end APIs, `layout::pushBox(box)` and
`layout::popBox()` do the same as a `BoxScope`; pop before `ImGui::End()`/`EndPopup()`. A box also sets ImGui's item
width and text wrap position, so **raw ImGui widgets follow it**: `ImGui::Combo` takes the box's width and
`ImGui::TextWrapped` wraps at its edge, inside a fixed `Column` too. (Plain `ImGui::Text` wraps there as well while a
box is pushed; `text::text` without `wrap` stays on one line.)

For a child that is still a handler-function element, read its props through `child.node()`
(`child.node().string("title")`).

Each visual element is wrapped in an ImGui group and an ImGui ID scope (made from its instance's
`ScriptObject::objectId()`, unique and never reused), so plain ImGui IDs such as `"##gauge"` are unique per element,
ImGui state kept under them (`ImGui::GetStateStorage()`, an open tree, a scroll position) belongs to this element
only, and the element counts as one item in a `Row`. A container that renders a child's children itself, rather than
the child, pushes the child's scope around them with `child.pushId()` / `ImGui::PopID()`.

The common props keep working on typed elements without being declared, exactly as on handler-function elements:
the renderer skips the element when `visible` is false, wraps it in `BeginDisabled` when `enabled` is false, in an
ImGui group when it's visual, and in `PushID`, and shows `tooltip` after it. `id` registers the element for lookup
by name, and sizes are read with `frame.size("width")` / `frame.size("height")` (or resolved to pixels with
`frame.resolvedWidth(natural)` / `frame.resolvedHeight(natural)`), the type's fill policy applied. Any other prop you
read from the table yourself (`frame.size("size")`, an element prop) is declared with
[`rawProperty`](#raw-properties), for the editor.

## Declaring members

`static void declare(imlui::TypeBuilder<T>& type)` (module `imlui.types.type_builder`) lists what Lua sees. The
calls chain. A name can be used only once across properties, methods and signals (a clash throws at registration).

### Properties

```cpp
type.property("value", &Gauge::value, &Gauge::setValue)       // read/write
    .property("max", &Gauge::max, &Gauge::setMax, 1.0)        // read/write, nil resets it to 1.0
    .property("peak", &Gauge::peak);                          // read-only
```

- The **getter** is anything `std::invoke` can call with a `const T&`, usually `V (T::*)() const`. Its return type
  (without `const`/`&`) is the property type `V`, which needs a [`LuaConvert<V>`](#value-conversion).
- The **setter** is anything `std::invoke` can call with `(T&, V)`, usually `void (T::*)(V)` or
  `void (T::*)(const V&)`.
- Both are kept as data, so they must be trivially copyable and at most 32 bytes: a member function pointer (a
  base class's, or one picked with `overload` / `constOverload`) or a lambda without captures. A capturing lambda
  doesn't compile ("a property's getter or setter is a member function pointer or a lambda without captures").
  The property's conversions, comparisons and error handling are compiled once per value type and shared by every
  element; only two small functions that call the getter and setter are compiled per element type.
- Read-only properties are readable from Lua on singletons and through `notify` write-back, but never synced from
  the element table.
- **Defaults.** When a property's Lua value is `nil` (never set, set back to `nil`, or a binding that returns
  `nil`), the property is reset to its default. The default is the getter's value **right after construction**
  (so C++ member initializers are the defaults; captured once per type, from its first instance, and shared by all:
  a constructor that gives each instance a different value resets them all to the first one's), or the value given
  as the fourth argument,
  `property(name, getter, setter, defaultValue)`. An `std::optional<T>` property takes no default: `nil` is
  `std::nullopt`. A value type that can't be copied keeps its current value on `nil`.

### Raw properties

Some props are better read straight from the element table while rendering than synced into the instance: a size
(`frame.size("size")`), an element (`frame.withElementProp("header", ...)`, `frame.attachMenu`), a big table read
lazily (only a `Table`'s rows in view), a value the Lua constructor reads. Declare them for the
[Lua definitions](#editor-support-lua-definitions) with `rawProperty`, so the editor completes, checks and documents
them like the others:

```cpp
type.rawProperty<double>("size")                                // type from LuaConvert<double>: number
    .doc("The diameter (dp); unset: 48dp.")
    .rawProperty("header", "Element|false")                     // a LuaLS type expression
    .doc("An element fixed at the top.")
    .rawProperty("menu", "Element|false", imlui::RawRead::ValueOnly) // read with node().pushRaw: never a binding
    .doc("A `Menu` opened on click.");
```

- A raw property is **declaration only**: no getter, no setter, never synced, reset or written back, no change
  signal, nothing in `TypeInfo::properties()` (it's in `rawProperties()`). The element keeps reading it however it
  did, and runtime behavior doesn't change.
- **Declare every prop your element reads from its table** (but the [common props](elements.md#common-props)): a dev
  build checks a constructor's table against the type's members and reports any other key as a prop the type doesn't
  take (`Gauge has no prop 'knob'`, [in the log](lua-api.md#elementname---constructor)). A prop you read but didn't
  declare works the same, but scripts that give it get that warning.
- Its type is `luaTypeOf<V>` (`rawProperty<V>(name)`, any `LuaConvert` type) or the LuaLS expression you give
  (`rawProperty(name, luaType)`), for values no C++ type describes. Type an element prop `Element` (a component's
  result is an `Element`, so `Menu` would flag `menu = FileMenu {}`), and add `|false` when `false` turns it off.
- `RawRead` (module `imlui.types.type_info`) says what a script may give it: `RawRead::Bindable` (the default) when
  the element reads it through `luaui::Node` (`push`, `number`, `string`, `boolean`, `Frame::size`,
  `withElementProp`), which resolves bindings: a value, a binding function or a `bind()`, like a property;
  `RawRead::ValueOnly` when it takes the field itself (`pushRaw`, `attachMenu`, the Lua constructor).
- It takes a [`doc`](#docs-doctext), shares the one namespace of member names, and is inherited by
  [`extends<Base>()`](#subclasses-extendsbase) (`docMember` replaces its doc).
- The stacking containers' `spacing`, `align` and `cull` (read by `Frame::renderStack`) are declared with
  `stackProps(type)` / `rawCullProp(type)` (module `imlui.ui.elements.stack_props`): call them in your own
  stacking element's `declare` too. `stackProps` declares raw `spacing` and `cull` and the property `align` (an
  `Align`), so the element derives from `StackAlign` too (`class Panel final : public Element, public StackAlign`):
  the sync then reports a name that isn't an `Align` once, when the script writes it.

### Signals

```cpp
type.signal("onPeak");
```

Declares a signal name for documentation and validation (it reserves the name). Emit it from C++ with
`emit("onPeak", args...)`. `type.signal<double>("onPeak", {"value"})` also gives its argument types (after `self`) and
names, for the [Lua definitions](#editor-support-lua-definitions) (only there: `emit` isn't checked against them). Handlers are ordinary `on*` fields of the element table. Every property also has a
change signal `on<Name>Changed`, emitted by `notify(name)`, without declaring it.

A signal has one handler slot (`onPeak = fn`) and any number of **listeners**, which scripts add with
[`connect(obj, "onPeak", fn)`](lua-api.md#connecttarget-signal-fn---disconnect). `emit` and `notify` call the slot
first, then the listeners in connect order, with the same arguments. `connect` takes only the declared signals and
the `on<Name>Changed` signals of declared properties (a typo raises `Gauge has no signal 'onPaek'`): an undeclared
name you `emit` still reaches the slot, but can't be connected, and a dev build warns about its handler in a
constructor's table (`Gauge has no prop 'onPaek'`), as about any prop the type doesn't take. This holds for every
type, the built-ins too (`Button`'s `onClicked`, `Slider`'s `onValueChanged`): all of them emit through
`ScriptObject`. Listeners live in the Lua state: there is no C++ `connect` (yet); C++ that wants to observe an object
calls into it directly.

### Methods

```cpp
type.method("reset", &Gauge::reset)
    .method("setRange", &Gauge::setRange); // void setRange(double min, double max)
```

Methods are member function pointers, `const` and `noexcept` ones included. A third argument names the parameters for
the [Lua definitions](#editor-support-lua-definitions): `.method("setRange", &Gauge::setRange, {"min", "max"})`. Lua calls them with `:` on the element
(through its id or `self`) or on the singleton:

```lua
cpu:reset()
cpu:setRange(0, 200)
local text = backend:describe("cpu")   -- results are converted back
```

Arguments are checked with `LuaConvert<A>::check`. A wrong argument raises a normal Lua error,
`bad argument #1 to 'Gauge:setRange' (number expected, got string)`. A C++ exception thrown by the method becomes
a Lua error too. One thrown by a property getter or setter is reported as a script error (`Gauge.value: ...`)
instead: a setter that threw leaves the property unchanged, a getter that threw reads as `nil`. Before a method runs on an element, the element's properties are [synced](#property-sync), so it
sees the current Lua values even if the element never rendered.

A method whose result arrives later returns an [`imlui::Future<T>`](#futures): the script gets a future it can
`await`.

**Several results.** A method returning `imlui::Results<Ts...>` (module `imlui.types.results`, a `std::tuple<Ts...>`
named `values`) returns one Lua value per type, each converted by its `LuaConvert` (an empty `std::optional` is
`nil`), and the Lua definitions list one result type each (`fun(self: DockSpace, layout: ...): boolean, string?`).
The usual shape is `ok, why`, a failure the caller handles rather than a script error:

```cpp
imlui::Results<bool, std::optional<std::string>> Store::load(std::string text) {
    if (!valid(text)) return {{false, "not a saved store"}};
    return {{true, std::nullopt}};
}
```

**Overloads.** `&T::fn` of an overloaded member doesn't name one function. Pick one by its parameter types with
`imlui::overload<Args...>` (non-`const` members) or `imlui::constOverload<Args...>` (`const` members), from module
`imlui.types.overload`. The class and the return type are deduced; no `static_cast` to the full member pointer
type is needed. They work for getters and setters too:

```cpp
type.method("grow", imlui::overload<double>(&Shape::grow))              // double grow(double)
    .method("growBoth", imlui::overload<double, double>(&Shape::grow))  // double grow(double, double)
    .method("area", imlui::constOverload<>(&Shape::area))               // double area() const
    .property("size", imlui::constOverload<>(&Shape::size), imlui::overload<double>(&Shape::setSize));
```

### Docs: `doc(text)`

`doc(text)` documents what the call right before it declared, for the [Lua definitions](#editor-support-lua-definitions)
(the editor shows it on hover and in completion): a property, raw property, signal or method, or the type itself as the **first**
call in `declare()`:

```cpp
static void declare(imlui::TypeBuilder<Gauge>& type) {
    type.doc("A gauge with a needle.")
        .property("value", &Gauge::value, &Gauge::setValue)
        .doc("The needle's position, 0..`max`.")
        .property("max", &Gauge::max, &Gauge::setMax, 1.0)
        .doc("The end of the scale.")
        .signal<double>("onPeak", {"value"})
        .doc("Called when the needle reaches `max`.")
        .method("setRange", &Gauge::setRange, {"min", "max"})
        .doc("Sets both ends of the scale.\n\n`min` must be below `max`.");
}
```

- The text is Markdown; `\n` starts a line, `\n\n` a paragraph. `""` (or no `doc`) leaves it undocumented.
- Misuse throws `std::invalid_argument` at registration: a second `doc` for the same thing, or a `doc` after a call
  that declares no member (`extends`, `defaultProperty`, `nonVisual`, `fillsWidth`, ...: put the `doc` right after the
  member).
- The `on<Name>Changed` signal of a property is documented for you ("Called when `name` changes, with the new value.").
  The common props (`id`, `visible`, `width`, ...) are documented once, in `ElementProps` and `Element`.
- A [subclass](#subclasses-extendsbase) keeps its base's member docs; `docMember(name, text)` replaces one of them
  (`type.extends<TextField>().docMember("text", "...")`, throws for an unknown name). The base's type doc isn't the
  subclass's: document the subclass with `doc()` before `extends()`.

Every built-in documents its type and members (`tests/element_docs_test.cpp` checks it, see
[Adding an element](development.md#adding-an-element)).

### `animatable(false)`

A writable float, double or color (`Color`, `std::optional<Color>`) property animates under the element's
`transition`: the sync eases what it writes into the instance (see [Transitions](elements.md#transitions)).
`.animatable(false)` right after the property (before or after its `doc()`) opts one out where an in-between value
means nothing or does harm: an index, a step, a count, an interval, a range's ends (`Slider`'s `min`, `max` and
`stepSize`, `Timer`'s `interval`). `transition = { default = ... }` then skips it, and an entry that names it is
reported. It throws `std::invalid_argument` after a member that isn't a property, and `.animatable(true)` on one that
isn't a writable float, double or color.

```cpp
type.property("stepSize", &Slider::stepSize, &Slider::setStepSize)
    .animatable(false)
    .doc("The step; ...");
```

### `nonVisual()`, `defaultProperty(name)` and `fillsWidth()`

- `type.nonVisual()` makes the element take no layout space or spacing, like `Timer` or `Dialog`.
- `type.defaultProperty("value")` lets a positional first value set the property, `Gauge { 0.5 }`, like `text`
  for `Button { "OK" }`. A table in that position is a child, not a value.
- `type.fillsWidth()` is the type's **size policy**: an unset `width` fills the available width (like
  `width = "fill"`), as for `Card`, `TextField` or `Slider`. It is the one place the default lives: the element's
  `frame.size("width")` reads `-1` and `frame.resolvedWidth()` fills, so `render()` passes them on and the skins'
  controls need no default of their own (to them, 0 is their natural width). A `Row` reads it **before** rendering
  the child and gives it a share of the free width instead of letting it run to the row's edge.
  `type.fillsWidthWhen(pred)` decides it per element from the synced instance, `pred(const T&)`: `Text` declares
  `.fillsWidthWhen(&Text::wrap)`, `KeyHints` fills while it is horizontal. A `width` prop always wins
  (`Frame::Child::fillsWidth()`).

### Intrinsic sizes

`intrinsicSize(frame, maxWidth)` returns the size `render()` will take where `maxWidth` is the width available at
its cursor, when the element can tell before rendering (`frame` is the element's own, its properties synced).
Layouts that place children by their sizes (`Row`, the stack `align`, `TopAppBar` actions, `NavigationRail`, and
containers composing their own size) use it instead of the size of the last frame, so the element is in place on its
first frame and on the frame it changes, with no extra frame and no unseen first frame. The default returns
`std::nullopt` (unknown: layouts use the layout cache, one frame behind). **Implement it whenever your size is
predictable** from your props, the font and the theme; every built-in leaf does.

It must be **exactly** the size of what `render()` then draws (its group), or the layout cache keeps requesting frames
to settle. Don't compute the size twice: **share a size helper with your render**, the way the skins' controls do
(Material's `md::button` draws at `md::buttonSize`, `md::checkbox` at `md::checkboxSize`, `md::textField` at
`md::textFieldSize`, `text::text` at `text::textSize`), so the two can't drift. Mind ImGui's whole pixels: ImGui starts
each new line (after an item) on a whole pixel, and sizes a child window in whole pixels.

- **Fills report too.** A fill's size is the width it takes of `maxWidth` (resolve the `width` prop against it with
  `frame.widthIn(maxWidth, natural)`, not `frame.resolvedWidth()`, whose layout box doesn't exist yet), and the
  parent asks with the width it gives it: a `Row` asks its fills with their share. Wrapping text reports the size it
  wraps to in `maxWidth`.
- **A size that depends on `maxWidth` means you fill.** Declare it (`type.fillsWidth()`, `fillsWidthWhen(pred)`, or
  `contentFillsWidth()`), so a `Row` gives you a share and asks with it; otherwise the row asks with its whole width
  and renders you in less, and the size never matches.
- **A height that fills** (`height = "fill"`) is known only where the element renders: return `std::nullopt`.
- It is computed **once a frame** per `maxWidth` (the registry memoizes it, and drops the answer when Lua that may
  change tables ran), so a container may ask, and so may the container around it.

```cpp
std::optional<ImVec2> Badge::intrinsicSize(const imlui::Frame& frame, float) {
    return badgeSize(frame); // render() draws ImGui::Dummy(badgeSize(frame)) and paints into it
}
```

### Composed sizes

A container whose size follows from its children's composes its intrinsic size from theirs, like the built-in
stacks: `Column` (its stack, padding and `width`), `Row` (the same plan its render uses: widths side by side, fills
sharing the rest, the tallest height, and the padding around them), `Box` (its tallest child with its margins, and
its padding), `Card` (its stack plus padding; a fixed `height`), `Section` (header and,
expanded, the stack), `TopAppBar` and `NavigationBar` (their fixed heights). `frame.stackSize(maxWidth)` composes a
`renderStack()` (the children's intrinsic sizes, `spacing`, `align` and ImGui's whole-pixel lines). As soon as one
visual child has no intrinsic size (a custom element without one, a `ScrollView`), return `std::nullopt`: the
container then falls back to the layout cache like any other element, and settles a frame later. Ask the children
with the width they will render in (your content width: less your padding).

A container whose **width** follows the available width because of what it holds (a `Column` holding a fill, a `Row`
with fills or a `justify`) says so with `contentFillsWidth(frame)` (asked only while its `width` is unset), so a `Row`
gives it a share, like a fill, instead of rendering it in whatever the children after it leave.

```cpp
std::optional<ImVec2> Panel::intrinsicSize(const imlui::Frame& frame, float maxWidth) {
    const float pad = frame.dp(12);
    const std::optional<ImVec2> stack = frame.stackSize(maxWidth - 2 * pad); // render(): Indent + renderStack()
    if (!stack) return std::nullopt;
    return ImVec2{stack->x + 2 * pad, stack->y + 2 * pad};
}

bool Panel::contentFillsWidth(const imlui::Frame& frame) {
    bool fills = false;
    frame.forEachChild([&](imlui::Frame::Child& c) { fills = fills || (c.isVisual() && c.fillsWidth()); });
    return fills;
}
```

### Aliases

One class can be registered under several names. Each name is its own type to Lua (`ui.types()` lists both); an
instance belongs to the name it was created for.

```cpp
types.registerType<Gauge>("Gauge");
types.registerType<Gauge>("Meter");
```

### Subclasses: `extends<Base>()`

A subclass declares its own members and pulls in its base's with `extends<Base>()`, which runs
`Base::declare` on the subclass's type:

```cpp
class TextField : public imlui::Element {
public:
    static void declare(imlui::TypeBuilder<TextField>& type); // text, label, ... onTextChanged
    void render(imlui::Frame& frame) override;                // reads m_multiline
protected:
    bool m_multiline = false;
};

class TextArea final : public TextField {
public:
    static void declare(imlui::TypeBuilder<TextArea>& type) {
        type.extends<TextField>();     // every TextField property, signal and method
        // .property("rows", ...)      // plus TextArea's own
    }
    TextArea() { m_multiline = true; }
};
```

A subclass must have its own `declare(TypeBuilder<Sub>&)`: one inherited unchanged from the base takes
`TypeBuilder<Base>&`, and `registerType<Sub>` rejects it at compile time instead of silently registering a type
without members. The inherited members keep their [docs](#docs-doctext); `docMember(name, text)` replaces one.
A subclass that shouldn't have some of the base's members (a `TextArea` has no `onAccepted`: its Enter types a new
line) passes a function of the base's that declares only the others: `type.extends<TextField>(&TextField::declareShared)`,
where `TextField::declare` calls `declareShared` and adds its single-line members.

## Property sync

Before every `render()`, the renderer **syncs** the declared writable properties from the element table into the
instance:

1. Each property is read through `luaui::Node`, so all three [property forms](lua-api.md#property-values) work:
   a plain value, a function binding (re-evaluated every frame), or a two-way `bind()`.
2. A `nil` value resets the property to its [default](#properties) (the getter's value after construction, or the
   declared `defaultValue`). An `std::optional<T>` property receives `std::nullopt`.
3. The value is converted with `LuaConvert<V>`. If the conversion isn't possible, the error goes to the error
   overlay (`Gauge.value: number expected, got string`) and the setter isn't called.
4. The **setter runs only if the value differs** from what the getter returns (`operator==`; types without one are
   always set). Setters can therefore do real work or emit signals without running every frame.

Bindings that read singletons (`function() return backend.load end`) are re-evaluated on every rendered frame,
like any binding.

**Static properties are converted once.** A property whose raw value in the element table is a plain value (a
string, number, boolean, or nil) converts to the same thing until that field is written, so a sync converts it only
when something changed: the element table's declared fields (a fingerprint of their raw values: an assignment from
Lua, a `notify` write-back, a raw write), its metatable, or the theme (a color role). Otherwise only the **dynamic**
properties are read again: functions, `bind()`s and any other table (it may have changed in place), userdata, and,
on an element table with a metatable of its own, the fields its `__index` answers. A full sync also follows one that
an error cut short. The setter rule is unchanged, so this only saves work: a static property's setter wasn't called
on those frames anyway. A `LuaConvert<V>::get` must therefore depend only on the Lua value (and the theme), not on
other state that changes between frames.

**Lazy sync.** An element that isn't rendered (on a hidden page, `visible = false`, a model item that isn't shown)
is synced when something needs it:

- before a **method called from Lua** runs on it (`cpu:reset()`), so an element that never rendered still sees
  its Lua values on its first method call. A method that reads none of the element's properties can skip that
  sync: declare it `.method("append", &Plot::append).unsynced()` (it still syncs an element never synced yet, so
  `componentComplete()` comes first). A handler that calls such a method thousands of times in a loop then doesn't
  sync the element each time;
- when a **parent or another element** asks for it: `Frame::Child::as<T>()` and `TypeRegistry::sync(node)`.

**Once a frame.** While a frame renders, an element is synced **once**: a layout that asks a child whether it fills,
for its intrinsic size or for `as<T>()`, and then renders it, syncs it on the first of these, and the others reuse
that sync (a `Row` child's function-bound prop runs once a frame, not three times).

- Lua code that may have changed element tables in between (a signal handler, a `notify` write-back) makes the next
  of them sync again, so a change a handler made earlier in the frame is rendered in the same frame. Property reads
  (bindings, bind sources) don't count.
- A method called from such a read (a binding that calls `other:formatted()`) reuses the frame's sync the same way.
  Called from anything else (a handler, a script), it syncs, because Lua code there may have changed what the
  bindings read without the count seeing it.
- `TypeRegistry::sync(node)` and `tick()` always sync.
- **C++ that writes a Lua table** writes through `luaui::Node::set`, or calls `luaui::noteChange()` after a raw
  `lua::setfield`. A write to the element's declared fields that bypasses both is still synced (the skip checks a
  fingerprint of them), and a debug build reports it as a script error. A binding only reads.

How the count and the fingerprint work: [Layout](architecture.md#layout), "One sync a frame".

`componentComplete()` runs once, right after the first sync, wherever that happens (first render, first method
call, or a parent's `as<T>()`). An exception thrown by `componentComplete()`, `tick()` or `destroyed()` is
reported as a script error (`Gauge.componentComplete(): ...`) and the element carries on (or is destroyed anyway,
for `destroyed()`). A Lua error during the sync itself is reported too, and the next sync runs normally. A binding
that calls a method of its own element
(`text = function(self) return self:describe() end`) doesn't sync it again from inside its sync. Lua never reads an
element's property through the instance (it reads the element table), so that needs no sync.

Because the sync compares with the getter, the element table is the source of truth: a C++ change that isn't
`notify`'d is overwritten by the Lua value at the next sync that converts the property, which for a plain value is
only after its field (or the theme) changes, for a binding or `bind()` at the next sync. Always `notify` after
changing a property in C++: it writes the value to the table, so Lua sees it and every sync after it agrees.

## Telling Lua about changes

Both functions live on `imlui::ScriptObject` (module `imlui.types.script_object`), the base of elements and
singletons: anything a Lua script can see, with properties, methods and signals.

### `notify(name)`

Call it after the C++ side changed property `name`. It

1. reads the value through the getter,
2. on an element, **writes it back** to the element table with `Node::set` semantics: a `bind(t, k)` writes
   `t[k]`, a `bind(get, set)` calls `set`, a function binding is left alone (it owns the value and wins at the
   next sync, like a widget edit on a bound prop), a plain value is replaced,
3. emits `on<Name>Changed` with the new value (`onValueChanged(self, v)` on elements, `onValueChanged(v)` on
   singletons),
4. requests a frame (it works outside a frame too).

```cpp
void Gauge::reset() {
    setValue(m_min);
    notify("value"); // a gauge with value = bind(s, "cpu") now sets s.cpu
}
```

### `emit(signal, args...)`

Calls the `signal` handler with the arguments converted by `LuaConvert`. Element handlers are called as
`handler(self, args...)`, singleton handlers as `handler(args...)`. A string literal argument is fine. A
handler error goes to the error overlay and doesn't propagate. Then the [listeners](#signals) run, in connect
order; each one's error is reported and the others still run. `emit` returns `true` when the handler or a listener
ran without an error (`false` with neither, or without a Lua link), and requests a frame, since handlers usually
change state. An object nobody connected to pays one flag check for listeners: the slot is all it reads.

```cpp
emit("onPeak", m_value);
emit("onRowMoved", from, to, std::string{"drag"});
```

`emit` is a variadic template, so it lives in the module interface.

## Singletons

A singleton is any object deriving `imlui::ScriptObject` with a `declare()`. Register it by `std::shared_ptr`,
and the engine keeps it alive as long as the engine exists, so it outlives `run()` and every Lua state:

```cpp
auto backend = std::make_shared<SystemInfo>();
engine.registerSingleton("backend", backend); // owned (shared) by the engine from now on
```

or by reference, when something else owns it. Then the object **must outlive `engine.run()`**, because every Lua
state the engine creates points at it until it closes:

```cpp
SystemInfo backend;                           // declared before the Engine, so it dies after it
engine.registerSingleton("backend", backend);
```

If it dies earlier anyway, or a second `registerSingleton` under the same name replaces it (which destroys an
engine-owned object), the global that running scripts still hold doesn't reach the dead object: any use of it raises
the Lua error `singleton 'backend' was destroyed`. A replaced object that lives on is cut off the same way: its
`notify()` and `emit()` no longer reach the running state, the old global's property reads, writes and method calls
raise `singleton 'backend' was replaced`, and `connect` to it fails. Scripts see the new object after the next
reload.

An object takes one name: registering it under a second one throws `std::invalid_argument` (its signals reach one
global only). A list model may have several, since its global is a value.

Scripts see a global userdata:

| Lua | C++ |
|---|---|
| `backend.load` | the `load` getter. An unknown name raises `backend has no property or method 'x'` (an `on*` name reads its handler, or `nil`). |
| `backend.paused = true` | the `paused` setter (when the value changed). A read-only property raises `backend.time is read-only`, an unknown name `... has no property 'x'`. `backend.paused = nil` resets the property to its default (its value at registration, or the declared `defaultValue`). |
| `backend:tick()` | the `tick` method |
| `backend.onTick = function(n) ... end` | stores a handler for `emit("onTick", n)`. Any `on*` name accepts a function or `nil`. |
| `backend.onLoadChanged = function(v) ... end` | called by `notify("load")` |
| `connect(backend, "onTick", function(n) ... end)` | adds a listener, after the handler; any number of them (returns a disconnect function) |

Singleton handlers get no `self` (the singleton is a global anyway). `notify` on a singleton doesn't write
anything back (Lua always reads it through the getter), but it does call the `on<Name>Changed` handler and
request a frame, so bindings that read it show the new value.

To bind a widget two-way to a singleton property, use `bind(backend, "paused")` (or `bind(getter, setter)`), and
`watch(backend, "paused", fn)` calls `fn(new, old, key)` on each change (a listener of `onPausedChanged`):

```lua
Switch { text = "Paused", checked = bind(backend, "paused") }
```

**Work a singleton started outlives the script that started it.** A singleton doesn't die on a
[hot reload](#hot-reload), so neither do its [handles](#lower-level-handles-and-posts): a sampler it started with
`runAsync`, the `Live<T>` writers it handed out, a `runAsync(work) -> Future` job keep running after the script that
asked for them is gone. Their results still arrive (`done` runs, `Live` values apply and reach the new script's
bindings), but nothing in the new script asked for them, and a script that starts the work again on load starts a
second copy. Override **`scriptReloading()`** to stop it:

```cpp
void Lab::scriptReloading() { stopTelemetry(); } // the new script starts it again if it wants it
```

`TypeRegistry::install()` calls it on the main thread for every singleton an earlier state had (not on the first
load), before the new state links the singleton and before the new script runs. The singleton is still linked to
the old script's state then (if it is still open), so a `notify`/`emit` in the hook reaches the old script, one
last time. An exception is reported and the reload goes on. The default does nothing; elements never get it (they
die with their state).

Whether the new script loads can't be known before it runs, and running the hook after it loaded would stop what
the new script just started. So a reload whose script **fails** has already stopped the work: the old UI keeps
running without it (behind the error overlay) until the next successful reload starts it again. The hook isn't
called on the way back to the old state. Also useful:

- **Starting again replaces the old run.** Keep the run's `std::stop_source` (and a run counter) in the singleton;
  `start` stops the previous run before it starts a new one, and a `done` from an older run is ignored. Then
  calling `backend:startSampling()` twice gets one sampler, not two.
- A future the old script awaited is settled on the C++ side only (a no-op for Lua). Its job runs to the end unless
  it is cancelled first: cancel long jobs with `fut:cancel()` when the script moves on, or in `scriptReloading()`.

## Value conversion

`imlui::LuaConvert<T>` (module `imlui.types.lua_convert`) converts property values, method arguments and
results, and signal arguments. Built in:

| C++ | Lua | Notes |
|---|---|---|
| `bool` | any | Lua truthiness: only `nil` and `false` are false. |
| integral types | number | Numeric strings convert. Floats truncate toward zero; out-of-range values clamp. An unsigned value above Lua's largest integer (2^63 - 1, so only a 64-bit one) pushes as a float, the nearest `double`, rather than wrapping to a negative integer; it reads back to the nearest value, clamped. |
| `float`, `double` | number | Numeric strings convert. A `float` reads NaN as 0 and clamps finite values beyond its range; infinities stay. |
| `imlui::Sample` | number | A float of data where NaN means "no value" (Plot's `values`: a gap): it keeps NaN, which a `float` reads as 0 so that sizes, positions and colors never see one, and two NaN samples are equal (a list with a gap doesn't read as changed every frame). |
| `std::string` | string | Numbers convert (`7` reads as `"7"`). |
| `std::string_view`, `const char*` | string | Push only (results, signal arguments, read-only properties). |
| `imlui::Color` | color spec | Reads a role name, `"role/alpha"`, hex or `{r, g, b, a}`, like every color prop. Pushes `"#RRGGBB[AA]"`. |
| `std::optional<T>` | `nil` or `T` | A method argument that is left out reads as `nil` too, so trailing optional parameters may be omitted. |
| `std::vector<T>` | sequence | Every key must be an integer 1..n (`{ x = 1 }` and `{ 1, x = 2 }` fail instead of losing `x`; `{}` is an empty vector) and every element convert. n is the largest key, whatever `#t` says, so a table with holes reads the same however it was built: each hole is a `nil` element, a `std::nullopt` in a `std::vector<std::optional<T>>` and an error for a `T` that `nil` doesn't convert to (`[2]: integer expected, got nil`). A table with more holes than elements + 16 fails (`got table with too many holes`). Pushing leaves a `std::nullopt` out (a hole), so trailing ones don't come back: `{1, nullopt}` reads back as `{1}`. |
| `std::map<std::string, T>`, `std::unordered_map<std::string, T>` | table with string keys | Every key must be a string (a number key fails, so `{ "a" }` is no map) and every value convert. |
| `std::pair<A, B>`, `std::tuple<Ts...>` | sequence `{a, b, ...}` | Element *i* converts as the *i*-th type. A longer sequence, or any other key, fails; a missing trailing element is `nil` (a `std::optional` element takes it). |
| `std::variant<Ts...>` | any alternative | Pushes the active alternative. Reads the **first** alternative whose check passes, so list the specific ones first: `bool` takes every value, `std::string` takes numbers, an integer takes numeric strings. A vector and a map tell sequences from string-keyed tables in either order; `{}` is both an empty sequence and an empty map, so the one listed first takes it. |
| `std::monostate` | `nil` | The empty alternative of a variant. |
| an enum with [`EnumNames<E>`](#enums-and-structs) | one of its names | Pushes the name (the first one listed for the value). Reads the names only (case-sensitive): an integer or an unknown name fails. A value without a name pushes its underlying integer, which doesn't read back. |
| a struct with [`LuaFields<T>`](#enums-and-structs) | table | One key per field. A missing field keeps its default (see below). |
| [`imlui::LuaFunction`](#lua-functions-luafunction) | function | A callback the script hands to C++. |

They compose: a `std::vector` of structs whose fields are maps of variants converts, and so does a method taking a
`std::optional<LuaFunction>`. Tables are read raw (no `__index`, `__len` or `__pairs`), so a check never runs Lua
code. Each type has a `name` for error messages, built at compile time from its parts: `bad argument #1 to
'Plot:setSeries' ({[string] = {x, y}...} expected, got string)`, `Plot.quality: 'low'|'high' expected, got number`.

**Errors name the field.** When a composite value doesn't convert, the message points at the part that failed, with a
path into the value (`.field`, `[index]`, `.key` or `["some key"]` for a map), and an enum shows the string it got:

```text
bad argument #1 to 'lab:crunch' (CrunchOptions.method: 'trial'|'wheel' expected, got string "fast")
Plot.series.points[3].x: number expected, got string
bad argument #1 to 'Plot:setTags' ({[string] = number} expected, got table with key 1)
LuaFunction: bad result (y: number expected, got string)
```

A property's path starts at `Type.property`; a method argument's or a callback result's at the struct's name when it
has a [`name`](#enums-and-structs) that is a plain identifier, else at the path itself (`[2].x: ...`). A variant
reports the one alternative the value had the shape of (a table that is a sequence, for the vector), else
`integer|{x, y} expected, got string`.

### Enums and structs

Both are opt-in: specialize a trait in namespace `imlui` (in your module, next to the type). Macros can't be
exported from a module, so the traits are plain templates.

```cpp
enum class Quality { Low, High };
struct Vec2 { double x = 0, y = 0; bool operator==(const Vec2&) const = default; };
struct Series {
    std::string label = "series";
    std::vector<Vec2> points;
    std::optional<double> max;       // a missing field reads as std::nullopt
    Quality quality = Quality::High; // a missing field keeps this default
    bool operator==(const Series&) const = default;
};

template <> struct imlui::EnumNames<Quality> {
    static constexpr std::pair<Quality, std::string_view> values[] = {{Quality::Low, "low"}, {Quality::High, "high"}};
};
template <> struct imlui::LuaFields<Vec2> {
    static constexpr std::tuple fields{imlui::field("x", &Vec2::x), imlui::field("y", &Vec2::y)};
};
template <> struct imlui::LuaFields<Series> {
    static constexpr std::string_view name = "Series"; // optional: errors say "Series", not "{label, points, ...}"
    static constexpr std::tuple fields{imlui::field("label", &Series::label), imlui::field("points", &Series::points),
                                       imlui::field("max", &Series::max), imlui::field("quality", &Series::quality)};
};

type.property("series", &Plot::series, &Plot::setSeries); // const Series& series() const; void setSeries(Series)
```

```lua
Plot { series = { label = "cpu", points = { { x = 0, y = 1 }, { x = 1, y = 3 } }, quality = "low" } }
```

- `EnumNames<E>::values` lists `{value, "name"}` pairs, one name per value (a value named twice doesn't compile). An
  optional `name` makes the enum an `---@alias` in the [Lua definitions](#editor-support-lua-definitions) and leads its errors (`Quality
  ('low'|'high') expected, got string "medium"`; without one, `'low'|'high' expected, ...`); an optional `doc` is its
  hover text there.
- The built-in elements use the same traits: their enums' names are in `imlui.ui.enum_names` (`imlui::ButtonVariant`
  is `ButtonVariant`, ...), so a property of yours can take one of them too (`type.property("variant", ...)` with a
  `ButtonVariant` getter and setter).
- `LuaFields<T>::fields` is a tuple of `imlui::field("key", &T::member)` (an `imlui::LuaField<T, M>`). An optional
  `name` replaces the default error name (`{x, y}`) and makes the struct a `---@class` in the Lua definitions. `T`
  must be default-constructible.
- **Docs for the editor.** `imlui::field(...).doc("text")` documents a field (constexpr: it returns the field with
  the doc), and `static constexpr std::string_view doc` in `LuaFields<T>` the struct (in `EnumNames<E>` the enum).
  They're the hover text of the `---@class` / `---@field` / `---@alias` (formatted like [`doc(text)`](#docs-doctext)):

  ```cpp
  template <> struct imlui::LuaFields<QueryReport> {
      static constexpr std::string_view name = "QueryReport";
      static constexpr std::string_view doc = "What a query found.";
      static constexpr std::tuple fields{
          imlui::field("matched", &QueryReport::matched).doc("Rows that passed the filter."),
          imlui::field("queryMs", &QueryReport::queryMs).doc("How long the query took (ms).")};
  };
  ```

- **Required or optional fields** (in the Lua definitions only; reading always works as below). The generator
  sees every place a named struct is used: one that only goes to Lua (a method's result, a signal argument, a
  property's value but not a writable property, a model's rows, a value singleton, and the structs inside those)
  gets required fields, `---@field matched integer`, so reading them needs no nil check. One that comes from Lua
  anywhere (a method parameter, a writable property, a raw prop) keeps optional fields, `---@field matched? integer`,
  so a script may leave fields out where it builds one; that includes a struct used both ways (LuaLS has no
  "partial" form of a class to tell the two apart). A `std::optional` field is optional either way. `static
  constexpr bool outputOnly = true;` in `LuaFields<T>` makes the fields required wherever the struct is used (and
  counts the structs inside as output too): for one that reaches Lua some way the generator can't see, or one whose
  input use always has every field. A struct a script can also hand in, even indirectly (a `Future<T>` argument
  takes a Lua future the script resolves with a table it built), keeps optional fields for that reason: don't mark
  it `outputOnly`, or the definitions would promise fields a script-built value may leave out.
- **Missing fields.** Reading starts from `T{}`. A missing (`nil`) field keeps its default member value, like an
  element property that is `nil`; a missing `std::optional` field reads as `std::nullopt`. A field that is present
  but doesn't convert fails the check, which rejects the whole value like any other mismatch. Keys that aren't
  fields are ignored. Pushing writes every field; a `std::nullopt` field stays absent.
- Give structs an `operator==`, so the property sync can skip unchanged values.

### Your own types

Specialize `LuaConvert` itself for anything else (in your module, in namespace `imlui`):

```cpp
struct Vec2 { double x = 0, y = 0; bool operator==(const Vec2&) const = default; };

template <>
struct imlui::LuaConvert<Vec2> {
    static constexpr std::string_view name = "{x, y}";            // used in error messages
    static void push(lua::State* s, const Vec2& v) {
        lua::createtable(s, 0, 2);
        lua::pushnumber(s, v.x);
        lua::setfield(s, -2, "x");
        lua::pushnumber(s, v.y);
        lua::setfield(s, -2, "y");
    }
    static bool check(lua::State* s, int idx) { return lua::istable(s, idx); }
    static Vec2 get(lua::State* s, int idx) {
        Vec2 v;
        lua::getfield(s, idx, "x");
        v.x = lua::tonumber(s, -1);
        lua::getfield(s, idx < 0 ? idx - 1 : idx, "y");
        v.y = lua::tonumber(s, -1);
        lua::pop(s, 2);
        return v;
    }
};
```

`push` pushes exactly one value. `check` must not raise errors or leave anything on the stack, and `get` is only
called after `check` returned true. Leave out `check`/`get` for a push-only type. Give the type an `operator==`
so the sync can skip unchanged values. A `check` that recurses into nested tables should count the levels
(`const imlui::LuaNesting nesting; if (!nesting.ok()) return false;`, as the built-in ones do: past
`LuaNesting::maxDepth`, 200 levels, it fails), or a table that contains
itself overflows the C++ stack.

Optionally, compare in place with `static bool equals(lua::State*, int idx, const T& v)`: true only when `check`
would pass and `get` return a value equal to `v` (false when unsure), read without building the value. The property
sync asks it first, so a property whose Lua value didn't change (a table re-read every frame) isn't converted, and
allocated, again only to compare equal. Strings, numbers, `bool`, `std::optional`, `std::vector`, the maps, `std::variant`
and `LuaFunction` have one; `imlui::luaEquals<T>(s, idx, v)` uses it, or `luaTryGet` and `==` for a type without one
(a struct's fields, inside a vector of structs).

Optionally, check and read in one pass with `static std::optional<T> tryGet(lua::State*, int idx)`: the value `get`
would return, or `std::nullopt` exactly when `check` would fail (count the levels like `check`). A property whose
value changed and a method argument are read with `imlui::luaTryGet<T>(s, idx)`, which uses it, or `check` then `get`
without it; a table type that walks its elements twice (and each nested table at every level below) gains from it.
`std::optional`, `std::vector`, the maps, `std::variant` and structs have one, reading their elements with
`luaTryGet`.

Optionally, say *why* a value doesn't convert with `static std::string mismatch(lua::State*, int idx)`. It is only
called after `check` returned false, and like `check` must not raise or leave anything on the stack. Return
`"<what> expected, got <what>"`, or for a part inside the value that part's path first: `".x: number expected, got
string"` (`imlui::luaMismatch<M>(s, idx)` gives a member type's text to build on). Without it, errors say
`{x, y} expected, got table` (`luaMismatch<T>` falls back to `name`), also inside a vector or struct of your type.

For the editor's [Lua definitions](#editor-support-lua-definitions), add `static std::string luaType()`, the LuaLS type
of its values (`"{ x: number, y: number }"`); without it the type is `any` unless `name` is a Lua type name.

### Lua functions: `LuaFunction`

`imlui::LuaFunction` (module `imlui.types.lua_function`) is a C++ handle to a Lua function. A property, method
argument or result, struct field or signal argument of that type takes a function from the script.

```cpp
type.method("forEach", &Backend::forEach)                       // int forEach(const imlui::LuaFunction& fn)
    .property("filter", &Backend::filter, &Backend::setFilter); // std::optional<imlui::LuaFunction>

int Backend::forEach(const imlui::LuaFunction& fn) {
    int n = 0;
    for (const Item& item : m_items) {
        ++n;
        if (fn.call<std::optional<bool>>(item) == false) break; // only an explicit `return false` stops
    }
    return n;
}
```

`call<bool>` would read Lua truthiness, so a callback that returns nothing (`nil`) would read as `false` and stop after
the first item; `call<std::optional<bool>>` reads `nil` as `std::nullopt` (and an error as an empty outer optional),
which keep going.

```lua
backend:forEach(function(item) print(item.name); return item.name ~= "stop" end)
backend.filter = function(item) return item.size > 10 end
Chart { formatter = function(v) return ("%.1f"):format(v) end } -- a LuaFunction property: not a binding
```

| Member | What |
|---|---|
| `call(args...)` | Calls the function with `args` converted by `LuaConvert`. Returns whether it ran without an error (`false` when expired). |
| `call<R>(args...)` | The same, returning the first result as `std::optional<R>`: `std::nullopt` when expired, after an error, or when the result doesn't convert (reported: `LuaFunction: bad result (integer expected, got string)`). `R = bool` is Lua truthiness (`nil` is `false`); use `std::optional<bool>` to tell `nil` from `false`. |
| `expired()`, `explicit operator bool` | Whether the handle is empty or its Lua state is closing or closed. |
| `push(state)` | Pushes the function, or `nil` when expired or when `state` is another Lua state. `LuaConvert` uses it. |
| `operator==` | The same Lua function in the same state (copies, or two handles taken from one function). |

- **Errors.** A Lua error in the function (with its traceback) and a C++ exception while converting the arguments
  go to the error overlay, like a handler's, and never propagate to the caller. A call doesn't request a frame (it
  may run during a render, as a comparator, say): call `imlui::requestFrame()` when the callback changed what is
  shown and nothing else asks for a frame.
- **Properties.** On an element, a function is normally a [binding](lua-api.md#property-values), called every
  frame. A property whose type takes functions (`LuaFunction`, or an `optional`/`variant` holding one) gets the
  function itself as its value instead, and syncs it like a plain value: the setter runs again only when the field
  is set to another function.
- **Lifetime.** The handle never keeps its Lua state alive and never dangles. Each state carries a liveness token
  (a userdata in its registry, whose finalizer runs when [hot reload](#hot-reload) or shutdown closes the state,
  before Lua frees anything), and every handle holds its state's token. Once the state is closing or closed, the
  handle is expired: calling it does nothing and returns `false`/`std::nullopt`, pushing it pushes `nil`
  (`backend.filter` reads `nil` after a reload until the new script sets it again), and destroying it doesn't
  touch the state. While the state lives, the last copy's destructor releases the function's registry reference.
  An element holding a handle is destroyed with its state; whichever finalizer runs first, both orders are safe.
- **Who keeps the function.** A handle an **element** takes (its property's value, a method argument, anything
  converted while the registry syncs it or runs its method: a `LuaFunction::Owner` scope) is kept with the element's
  table, not in the registry. So a function that refers to its element (`h = Chart { formatter = function(v) return
  h.unit .. v end }`) doesn't keep it alive: through the registry, element table -> instance -> function -> element
  table would be a cycle Lua can't see, and the element would never be collected. When the element is collected, its
  functions move to the registry before `destroyed()`, so `destroyed()` can still call them, and a copy the element
  gave away keeps working until its last copy dies. A **singleton**'s handles (and any taken outside an element's
  sync or method: a posted function, a test) are kept in the registry, as before; whatever such a function refers to
  lives as long as the handle. Lua code a handle's `call` runs isn't the calling element's: a function it hands
  another element's method belongs to that element.
- **Threads.** Main thread only, like everything that touches Lua: take, copy, call and destroy handles there (the
  copies share one reference without a lock, and the last one releases it on the state). A worker hands its result
  back with `handle.post`, whose function calls the handle the object keeps:

  ```cpp
  std::thread{[h = handle(), this, input] {    // no LuaFunction copy on the worker
      Result r = compute(input);
      h.post([this, r] { m_onDone.call(r); }); // main thread, only while `this` lives
  }}.detach();
  ```

## List models

Data that lives in C++ (log lines, query results, a file list) would otherwise be copied into a Lua list for a
`Repeater` or `ListView`, and every change would mean a new list that the prelude compares item by item. A **list
model** keeps the rows in C++, like a Qt item model: Lua reads them lazily, and changes are row-level notifications.
`imlui::ListModel` (module `imlui.types.list_model`) is the abstract base, `imlui::VectorModel<T>` (module
`imlui.types.vector_model`) the ready-made one over a `std::vector<T>`, which is what most apps use. Both are in
`import imlui;`.

```cpp
struct LogLine {
    std::int64_t id = 0;
    std::string level, text;
    bool operator==(const LogLine&) const = default; // replace() and set() skip unchanged rows with it
};
template <> struct imlui::LuaFields<LogLine> {
    static constexpr std::string_view name = "LogLine";
    static constexpr std::tuple fields{imlui::field("id", &LogLine::id), imlui::field("level", &LogLine::level),
                                       imlui::field("text", &LogLine::text)};
};

class Backend final : public imlui::ScriptObject {
public:
    static void declare(imlui::TypeBuilder<Backend>& type) {
        type.property("logs", &Backend::logs).doc("The log, newest last.")
            .method("load", &Backend::load, {"path"}).doc("Reads a log file into `logs`.")
            .method("clear", &Backend::clear).doc("Empties `logs`.");
    }
    const imlui::VectorModel<LogLine>& logs() const { return m_logs; }

    void load(std::string path) {
        runAsync([path] { return readLogFile(path); },                          // a worker thread
                 [this](std::vector<LogLine> rows) { m_logs.replace(std::move(rows)); }); // the main thread
    }
    void clear() { m_logs.clear(); }

private:
    imlui::VectorModel<LogLine> m_logs{[](const LogLine& l) { return l.id; }}; // keyed by id
};

engine.registerSingleton("backend", backend);
```

```lua
ListView { height = 400, model = backend.logs,
    delegate = function(line) return ListItem { line.text, supportingText = line.level } end }
Text { text = function() return #backend.logs .. " lines" end }
Button { text = "Reload", onClicked = function() backend:load("app.log") end }
```

**`ListModel`.** Derive from it and implement:

| Member | What |
|---|---|
| `std::size_t count() const` | The number of rows. |
| `void pushItem(lua::State*, std::size_t row) const` | Pushes exactly one value, row `row`'s item (0-based), usually `LuaConvert<Row>::push(state, rows[row])`. Called only for a row Lua reads and hasn't cached; it must not call into Lua scripts. An exception becomes a Lua error where the row is read. |
| `bool hasKeys() const`, `std::optional<Key> key(std::size_t row) const` | *Optional.* A stable identity per row, `Key = std::variant<std::int64_t, std::string>`. With keys, delegates follow their rows (below). |
| `void setFromLua(lua::State*, std::size_t row, int idx)` | *Optional.* `model:set(i, v)` from Lua: replace row `row` (0-based) with the value at `idx` and notify. Throw for a value that doesn't convert (it becomes the Lua error). The default throws "the model is read-only". |

and call a notification on the main thread **after** each change (when `count()` already gives the new count):

| Notification | After |
|---|---|
| `rowsInserted(first, n)` | rows `[first, first + n)` were inserted |
| `rowsRemoved(first, n)` | the `n` rows at `[first, first + n)` were removed |
| `rowsChanged(first, n)` | rows `[first, first + n)` have new contents |
| `rowsMoved(first, n, destination)` | the `n` rows at `first` moved, unchanged, to start at `destination` (an index after the move) |
| `rowsRemapped(previous)` | every row was replaced: new row `r` is old row `previous[r]` unchanged, or new (`std::nullopt`): a sort, a refreshed query |
| `reset()` | anything changed |

Each one bumps `revision()` and requests a frame; bindings that read the model (`#backend.logs`) run again on it.
A subclass that forgot one is caught at the next read (the counts don't match): every row then counts as new. Each is
also a Lua signal scripts `connect` to (`onRowsInserted(first, count)`, ..., 1-based: see
[Lua API](lua-api.md#c-list-models)), called right after the change while a script listens, and an entry of the
model's **change log**: `changesSince(revision)` returns the notifications since a revision read earlier (a span of
`ListModel::Change`: kind, first, count, destination, and a sort's mapping), or `std::nullopt` once more than
`ListModel::maxLoggedChanges` (64) came since. The log starts with the first call; a `ListView` uses it to keep its
measured heights with their rows. A notification that doesn't match the rows (a forgotten one, wrong indices) is
logged as one `Reset` in its place, still one revision, and `reset()` as one `Reset`; a forgotten one caught at a read
is a `Reset` of its own.

**`VectorModel<T>`** (`T` with a `LuaConvert`, typically a `LuaFields` struct) keeps the rows in a vector and calls the
notifications itself:

| Member | What |
|---|---|
| `VectorModel<T>{}`, `VectorModel<T>{keyOf}` | Without keys, or with `keyOf(const T&)` returning an integer or a string |
| `size()`, `empty()`, `at(row)`, `operator[]`, `rows()` | Reading (0-based) |
| `append(v)`, `appendRows(vector)`, `insert(row, v)`, `insertRows(row, vector)` | `rowsInserted` |
| `erase(row, n = 1)`, `clear()` | `rowsRemoved` |
| `set(row, v)` | `rowsChanged`, only when the row holds something else (`T` with `operator==`) |
| `update(row, fn)` | `fn(T&)` edits the row in place, then `rowsChanged` |
| `move(from, n, to)` | `rowsMoved` |
| `sort(less = {})` | A stable sort, `rowsRemapped`: every row keeps its identity |
| `replace(vector)` | `rowsRemapped`: a new row equal to an old one keeps that row's identity, matched by key when the model has keys (else at the same index) |
| `setMaxRows(n)`, `maxRows()` | A cap (0, the default: none). See below |
| `setScriptWritable(bool)`, `scriptWritable()` | Lets scripts write rows: `model:set(i, v)` is `set(i - 1, v)` with `v` converted by `LuaConvert<T>` (off by default: read-only to scripts) |
| `appender()`, `appender(onApplied)` | A thread-safe `Appender` (below) |

An index past the end throws `std::out_of_range`. Like a `std::vector`, inserting near the front moves the rows after
it (and so does the model's per-row bookkeeping, 8 bytes a row).

**A cap.** `setMaxRows(n)` keeps the model at `n` rows at most, for a tail or a log: the edits that add rows erase the
**oldest** (first) rows in the same call, so no frame or binding ever sees more than `n`. `append` and `appendRows`
(and so the appenders) erase first, as one `rowsRemoved(0, k)`, then insert (`rowsInserted`), so `count()` stays
within the cap even between the two notifications; a batch that is alone over the cap keeps only its last `n` rows.
`insert`/`insertRows` trim the front after inserting, `replace` keeps the last `n` rows of the new list, and lowering
the cap erases right away. The Lua listeners of such a two-notification edit (`connect(model, "onRowsRemoved", fn)`)
run after both, once the edit is done: a listener that adds rows can't push the model past its cap, and one that
destroys the model doesn't leave the edit running on it. The rows that stay keep their identity: with keys, their delegates are kept and only the
new rows are built; without keys, every index whose row changed is rebuilt (all of them, in a full view).

**What Lua sees.** A model is a value anywhere a `LuaConvert` is: a property (a getter returning
`const VectorModel<T>&`), a method result (`VectorModel<T>&` or `ListModel*`, which don't keep it alive, or
`std::shared_ptr<M>`, which Lua then keeps alive while it holds the value: a method that builds a model for a query),
a signal argument, or a singleton global of its own (`engine.registerSingleton("logs", logs)` makes `logs` the model
itself). Each model has one Lua value per state, a userdata: `model[i]` (1-based, nil out of range),
`#model`, `ipairs(model)`, and the methods `count()`, `key(i)`, `hasKeys()`, `revision()` and `set(i, v)` (a write,
for a model that takes one) (see [Lua API](lua-api.md#c-list-models)). The Lua definitions type it as `ListModel<T>`,
from `VectorModel<T>::Item` (`model[i]` is a `T`, `#model` an integer).

**How the containers use it.** Rows are converted only when read: `#model` converts nothing, and a `ListView` reads
only the rows it builds. Each row has an identity that stays with it while it only moves (an insertion or removal
above it, `rowsMoved`, `rowsRemapped`); `rowsChanged` and `reset()` give it a new one. Converted items are cached
per state by that identity (weakly: while something, such as a delegate, holds the item), so an unchanged row reads as
the same Lua table wherever it moved, and a changed one as a new table. The prelude's `Repeater` and `ListView`:

- skip all their work for a model whose `revision()` didn't change: an idle frame reads no row and no key;
- rebuild a delegate when its row changed (its item is another table), whether it is kept by index or by key;
- use the model's keys when it has them and the container has no `key` function: an insertion at the top builds one
  delegate, a sort or a removal none. A Lua `key` still overrides them;
- without keys, keep delegates per index, as for a Lua list: after an insertion at the top, every index whose row
  moved rebuilds its delegate (in a `ListView`, the ones built). Give the model keys when rows move.

A kept delegate keeps the `index` it was built with, as with any `key` (see
[Repeater](lua-api.md#repeater--model-delegate-)).

**Threads.** A model, its notifications and its Lua value are **main-thread only**. Fill one from a worker the usual
ways: `runAsync(work, done)` with the rows as the result (`done` calls `replace` or `appendRows`, as above),
[`runAsyncThen`](#filling-a-model-and-reporting-to-lua) when a script awaits the fill, or `handle().post` batches.
`VectorModel::appender()` returns a thread-safe, copyable `Appender` (`append(row)`, `appendRows(vector)`): its rows
reach the model on the main thread in one `appendRows` (honoring the cap) per main-loop iteration, however many
arrive, like a [`Live<T>`](#live-properties); once the model is destroyed they're dropped. Every `appender()` of a model
shares one batch.

**`appender(onApplied)`** returns an appender with a batch of its own (shared by its copies) whose every apply calls
`onApplied(std::size_t appended, std::size_t erased)` on the main thread right after the append, in the same step:
`appended` rows arrived, `erased` went to the cap (old rows, and a batch's own first rows when it alone is over the cap),
so the model grew by `appended - erased`. Count applies, keep stats, `notify()` there: no frame comes between the
append and the callback. It runs only while the model lives, so not after an append whose listeners destroyed it (it
may use the model's owner, which outlives it); an exception it throws is reported. It is destroyed with the appender's
last copy, on any thread, so it must not capture Lua references.

```cpp
// A capped live tail with stats: the cap and the counting happen in the same step as each append.
void Backend::startTail(std::string path) {
    m_tail.setMaxRows(1000);
    auto out = m_tail.appender([this](std::size_t appended, std::size_t erased) {
        m_applies += 1;
        m_erased += static_cast<std::int64_t>(erased);
        notify("tailStats");
    });
    m_tailTask = runAsync([path, out](std::stop_token stop) {
        for (LogLine line : followFile(path, stop)) out.append(std::move(line)); // any rate
    }, [] {});
}
```

#### Filling a model and reporting to Lua

A script that awaits a fill wants a small report (how many rows, how long it took), not the rows: `runAsync(work)`
would resolve its future with the whole vector, converted into Lua. **`runAsyncThen(work, then)`** (see
[Futures](#futures)) runs `work` on the pool, hands its result to `then` on the main thread, and resolves the future
with what `then` returns, so the rows go into the model in C++ and only the report crosses into Lua:

```cpp
struct FillReport { int rows = 0; double ms = 0.0; }; // a LuaFields struct

imlui::Future<FillReport> Backend::fill(std::string path) {
    m_fill.cancel(); // a fill still running: its `then` never runs, its future is cancelled
    m_fill = runAsyncThen(
        [path](std::stop_token stop, imlui::Progress progress) { // a worker: copies only
            return readLogFile(path, stop, progress);             // a std::vector<LogLine>, any size
        },
        [this, start = Clock::now()](std::vector<LogLine> rows) { // the main thread, while `this` lives
            m_logs.replace(std::move(rows));
            return FillReport{static_cast<int>(m_logs.size()), msSince(start)};
        });
    notify("filling");                   // `filling` is m_fill.pending(): true now
    notifyWhenSettled(m_fill, "filling"); // false once it settles, whichever way
    return m_fill;
}
```

```lua
local report = await(backend:fill("app.log")) -- a FillReport; f.progress meanwhile
```

The work's token stops when the future is cancelled (`fut:cancel()`) or `this` dies, and `then` then never runs;
`Progress` reports and errors behave as with `runAsync(work)`; what `then` throws fails the future. The future
settles right after `then` returns; inside `then` it is still pending, so a property defined by it is notified
from [`notifyWhenSettled`](#a-pending-property-backed-by-a-member-future), not from `then`.

**Lifetime.** Nothing in C++ points into a Lua state, and the Lua value doesn't keep a model alive (unless it was
pushed from a `std::shared_ptr`): it tracks the model's life through its [handle](#lower-level-handles-and-posts).
So a model owned by a singleton survives [hot reloads](#hot-reload) (each new state gets a fresh value and cache),
a model owned by an element dies with it, and a value whose model died reads as an empty model (`#m == 0`,
`m:revision() == -1`): a `ListView` on it shows nothing. A model is a `ScriptObject` (it has `handle()` and
`runAsync`), but its members aren't declared: put the API that changes it on its owner.

## Lifetime

**Element instances** belong to Lua:

- The DSL constructor (`Gauge { ... }`) creates the C++ instance **immediately**, through the default
  constructor, and stores it in the element table as `__native`, a full userdata with a `__gc` metamethod (hidden
  from `getmetatable`). The instance is constructed **in place inside that userdata** (after the registry's own
  bookkeeping, at the type's alignment, whatever it is), so an element costs one allocation, from the Lua state's
  memory pool for most types, and its bytes count toward Lua's heap (`collectgarbage("count")`), which paces the
  collector. So the type's own `operator new`, if it has one, isn't used, and nothing but the registry may destroy
  an instance. The userdata lives exactly as long as the table: a script that drops or overwrites
  `__native` gets the same instance back at the next query, never a second one. A box copied from another
  element (`a.__native = b.__native`) doesn't count either: each table keeps its own instance (and id). The
  element table gets the metatable all elements of the type share (`require("imlui.types").meta(name)`), whose
  `__index` finds the type's methods, which is how `cpu:reset()` works, and the read-only
  [`parent`](lua-api.md#selfparent). Property reads from C++ (`Node`) skip a shared metatable: they read the table
  itself.
  Element tables otherwise stay what they always were: plain tables with `__type` and array children.
- Nothing else holds the instance: its link back to the table is weak. When Lua collects the element table, the
  userdata goes with it: `destroyed()` runs, then the destructor, and Lua frees the memory. Elements that the UI keeps (the tree
  returned by the script, captured locals, tables) live as long as the Lua state. Ids don't count: they are
  [weak](lua-api.md#element-ids). Nor do [connections](lua-api.md#connecttarget-signal-fn---disconnect): a
  listener connected to an element never keeps it alive, even one that refers to it.
- Properties are synced at the first render, the first method call or a parent's `as<T>()`, whichever comes
  first, not in the constructor, so the constructor sees no Lua values. Defaults for `nil` are captured right
  after the constructor. `componentComplete()` runs once after the first sync.
- A table built without the constructor (`{ __type = "Gauge" }`) gets its instance at its first render.

**Singletons** registered by `std::shared_ptr` are shared with the registry, which releases them when the engine
is destroyed (after its last Lua state closed). Singletons registered by reference belong to you: the registry
keeps a non-owning pointer, and every Lua state the engine creates gets a global userdata pointing at the object.
That object must outlive `engine.run()`. Declaring it before the `Engine` in `main` is enough.

A Lua function an element holds in C++ ([`LuaFunction`](#lua-functions-luafunction): a property, a method's argument,
the link of a future its method returned) is kept with the element table, not in the Lua registry, so a function that
refers to the element doesn't keep it alive either.

Don't keep `Element*` pointers to instances in other C++ objects: Lua decides when they die. Keep shared state
in a singleton (or a [list model](#list-models) the singleton owns) and let elements read it through bindings. Background work that
reports back to an element goes through its `runAsync` or a `Live<T>` (see
[background work owned by an element](#background-work-owned-by-an-element)). Code that reacts to a future settling
uses the object's [`whenSettled`](#a-pending-property-backed-by-a-member-future), which never calls into an object
that died.

## Testing elements

The tests build a headless ImGui frame harness, `imlui::test::HeadlessFrame` (test-only module
`imlui.test.headless_frame` in `tests/support/headless_frame.cppm`). It owns an ImGui context without a window, backend
or GPU, a `Renderer` and a `TypeRegistry`, and a Lua state set up like the engine's (the real `imlui.native`, the
painter library, `src/resources/imlui.lua`). Register types, run Lua in the UI script environment, render frames and
look at the instances:

```cpp
#include <gtest/gtest.h>
import imlui.test.headless_frame;

TEST(GaugeTest, RendersAndSyncs) {
    imlui::test::HeadlessFrame h{{.builtins = true}};   // also Column, Dialog, ... like the engine
    h.registerType<Gauge>("Gauge");
    ASSERT_EQ(h.run(R"(
        s = state { v = 0.25 }
        root = Column { Gauge { id = "gauge", value = bind(s, "v") } })"), "");  // "" = no Lua error
    h.renderFrames("root", 2);                             // NewFrame .. Render, with ui.__tick
    EXPECT_DOUBLE_EQ(h.instance<Gauge>("gauge")->value(), 0.25);
    ASSERT_EQ(h.run("ui.native.injectKey('Escape', true)"), ""); // seen by the next frame
}
```

`render()`, `componentComplete()` and children rendering through `Frame` run exactly as in the app. The harness
loads the linked skins' text fonts and icon fonts, so the controls measure as in the app. `h.click(root, x, y)`
injects a left click (move, press, release, a frame each). Errors that scripts report land in `luaui::errors()`.
`tests/support/` also has two small test elements to register under any name: `test::LastItemProbe` (renders its
children and remembers the last one's rect, to know where to click) and `test::RenderCounter`. See
`tests/element_test.cpp`, `tests/frame_test.cpp` and the `tests/elements_*_test.cpp` files, and
[Development](development.md#testing) for more. The harness has its own `Resources` (`imlui:/` and
`imlui:/fonts/`); mount `app:/` with `h.resources().mount(...)` before the first `run()` to test scripts that
`require` components or call `ui.resource` (see `tests/resources_test.cpp`).

## Hot reload

On reload the engine creates a new Lua state and calls `TypeRegistry::install(state)` before the DSL loads. The
types, methods tables and singleton globals are set up again, so registered types keep working after every
reload. When the old state closes, every element instance in it is destroyed (`destroyed()` first), and the
singletons are re-linked to the new state. Lua code may still run while a state closes (a script's `__gc`, a function
`destroyed()` calls), but Lua finalizes nothing made then, so what needs a finalizer can't be made any more: building an
element, connecting to a list model, or getting a new future or model from C++ raises `the Lua state is closing: ...`,
and a `LuaFunction` taken from a state that had none is expired from the start. `LuaFunction` handles taken from the old
state expire (calls become no-ops; see [Lua functions](#lua-functions-luafunction)). Singleton handlers (`backend.onTick
= ...`) and listeners (`connect(backend, ...)`) belong to a state, so the reloaded script sets them again. If the new
script fails to load, the engine keeps the old state and points the singletons back at it, with that state's handlers
and listeners. Singletons themselves live on, and so does the background work they started: `install()` first calls each
singleton's `scriptReloading()`, which stops it (see [work a singleton started](#singletons)).

## Resources and the host config

The engine loads every file through `EngineConfig::resources` (see [Architecture](architecture.md#resources)).
`defaultConfig(argc, argv, packages)` takes the host's embedded files as `ResourcePackage`s
(`imlui::embedded::<name>::packages()`, generated by `imlui_add_resources` from a resource manifest, one per group)
and stacks, from the bottom: the embedded
files (the library's `imlui:/` and `imlui:/fonts/`, then the host's packages), every `*.pak` next to the executable,
the override folders next to it named after a prefix (`app/` at `app:/`, `imlui/` at `imlui:/`), and in dev builds
each package's source folder (hot reload; `IMLUI_DEV_PATHS`; dev builds don't embed by default,
`IMLUI_EMBED_RESOURCES`, so there the folders are the only copy). The entry is `app:/main.lua`; a script argument
replaces everything at `app:/` with its own folder. The host names no file paths. A host can mount more, before
`run()`, on the config or through `Engine::resources()`, and change `entry`. A later mount overrides files of an
earlier one at the same names:

```cpp
imlui::EngineConfig config = imlui::defaultConfig(argc, argv, imlui::embedded::my_app::packages());
config.resources.mount("app:/", std::make_shared<imlui::DirectoryMount>("overrides")); // loose files win
config.resources.mount("plugin:/", std::make_shared<imlui::DirectoryMount>("plugins/charts"));
imlui::Engine engine{std::move(config)};
```

`config.window.visible = false` starts the app with its window hidden: the script and the frame loop run, and the host
shows the window when it wants to (an app that starts with the computer and waits for a key).

`config.window.vsync = false` presents frames without waiting for the display. The engine then keeps an animating app at
the monitor's refresh rate; `config.capFrameRate = false` takes that limit off too, for a benchmark that renders as fast
as it can:

```cpp
config.window.vsync = false;
config.capFrameRate = false; // no effect with vsync on
```

With the OpenGL renderer nothing else limits the rate. SDL_GPU's swapchain may: Direct3D 12 ran uncapped in most
benchmark runs and stayed at the refresh rate in a few.

To carry files inside the executable, list them in a resource manifest (a Lua file, see
[Architecture](architecture.md#resource-manifests)) and embed them with `imlui_add_resources`
(`cmake/ImluiResources.cmake`). Each call generates a module `imlui.embedded.<name>` whose `packages()` (one per
group of the manifest) go to `defaultConfig` (with each group's dev source folder on top) and whose
`mount(Resources&)` mounts the embedded files alone:

```lua
-- plugins/charts/resources.lua
return { prefix = "plugin", mount = "charts", include = { "**/*.lua", "data/*.json" } }
```

```cmake
imlui_add_resources(my_host plugins/charts/resources.lua) # module imlui.embedded.charts, after the folder
```

```cpp
import imlui.embedded.charts;
// plugin:/charts/...: embedded; a plugin/ folder next to the executable and, in dev builds, plugins/charts override it
imlui::EngineConfig config =
    imlui::defaultConfig(argc, argv, {imlui::embedded::my_app::packages(), imlui::embedded::charts::packages()});
```

Scripts then use `require` and `ui.resource.read("plugin:/data.json")`. A new kind of file source implements
`imlui::Mount` (`read`, `exists`, `list`, `modified`, `origin`). Its `read` returns an `imlui::ResourceData`: the bytes
plus an optional shared owner. The bytes must stay valid while that handle (or a copy) and the mount live: the font
atlas points into them without copying and keeps the handle as long as it does. Memory the mount owns for its whole
lifetime needs no owner (`ResourceData{bytes}`); bytes that can be replaced (a changed file) go with a
`shared_ptr` to their buffer (`ResourceData{bytes, buffer}`), so they're freed once nothing holds them.

## Editor support: Lua definitions

An app can write [LuaLS](https://luals.github.io/) (lua-language-server, "sumneko") `---@meta` definitions of
everything its scripts see: the DSL and every element type and singleton it registered from C++, built-in or its own.
An editor with the language server then completes props, signals and methods, shows their types and flags mistakes
(a prop of the wrong type, a misspelled method, a signal name `connect` doesn't know).

**Generating.** Run the app with `--lua-defs <dir>` (or `--lua-defs=<dir>`), or with the environment variable
`IMLUI_LUA_DEFS=<dir>`:

```sh
build/clang-debug/bin/my_app --lua-defs build/lua-definitions
```

`defaultConfig()` takes the option out of the arguments (so it's never taken for a script) and sets
`EngineConfig::luaDefinitions`; `Engine::run()` then writes the files and returns 0 (1 when that failed) without
opening a window, after `main()` registered its types. So it works from CI and from a build step, and the host
writes no paths. A relative `<dir>` is relative to the current folder; it is created when missing. A file whose
content didn't change isn't written again. The C++ side, for tests and hosts of their own:
`engine.writeLuaDefinitions(dir)`, or from module `imlui.types.lua_definitions`, `luaTypeDefinitions(registry)` (the
text of `types.lua`), `luaSkinTokenDefinitions(schemas)` (the text of `skin_tokens.lua`),
`luaUnlinkedFeatureDefinitions(registry)` (the text of `unlinked_features.lua`) and
`writeLuaDefinitions(registry, dir, prelude)`.

The [optional features](features.md) show there too: a linked feature's names come with its own file
(`feature_<name>.lua`) and say which `FEATURES` line they need, and `unlinked_features.lua` lists the features the
program doesn't link, with what each gives, and declares their names deprecated (struck through in completion, a
warning where a script uses one), each with a hover that names the feature and the line to add. A name the app
registers itself (a singleton `audio` of its own) is the app's, not declared there.

As a build step, with `cmake/ImluiLuaDefinitions.cmake` (included with imlui, like `ImluiResources.cmake`):

```cmake
imlui_add_lua_definitions(my_app)       # target my_app_lua_definitions -> <current binary dir>/lua-definitions/
imlui_add_lua_definitions(my_app ALL OUTPUT ${PROJECT_SOURCE_DIR}/.lua-definitions) # with every build, elsewhere
imlui_add_lua_definitions(my_app ALL LUARC ${PROJECT_SOURCE_DIR})   # and the editor's .luarc.json: it just works
```

It runs the built app on the build machine, so not when cross-compiling.

**`LUARC <dir>`** also writes `<dir>/.luarc.json` at configure time, so the editor needs no setup: `ALL LUARC
${PROJECT_SOURCE_DIR}` and an editor opened on the project folder completes and checks the scripts after the first
build. The file sets Lua 5.5 (lua-language-server 3.16 or later), the definitions folder as `workspace.library`, its
`plugin.lua` as `runtime.plugin` (**Element ids** below), and `workspace.ignoreDir`: the build tree and a copy of imlui when they're inside `<dir>` (a
submodule: its own `imlui.lua` and tests would define the DSL a second time), plus `IGNORE <dir>...` (relative to
`<dir>`). With `LUARC`, `OUTPUT` defaults to `<dir>/.lua-definitions/`: every build tree (preset) writes that one
folder, so the library path doesn't depend on which preset was configured or built last, and any build provides the
definitions. Git-ignore both (`.luarc.json`, `.lua-definitions/`): they're generated, and the file names the build tree
it ignores. Its first line (a `//` comment, which the language server accepts) marks it as generated: it's rewritten at
every configure while that line is there. Delete the line to keep your own edits; a `.luarc.json` without it is never
touched, and configuring warns with the path to add.

**The files.** Four Lua files: three of definitions (stubs and `---@` comments), deterministic (types sorted by name,
members in declaration order, so they can be committed and diffed), and the editor plugin.

| File | What |
|---|---|
| `imlui.lua` | The DSL (`---@meta imlui`, so `require "imlui"` is typed too): `state`, `watch`, `bind`, `component`, the theme, timers, `async`/`await`/`sleep`/`all`/`future`, `snackbar`, `log`, `ui.resource`, the misc functions, `native`, all also as `ui.*`; the classes `Element<Self>` (the common props; `Element` alone is any element), `ElementProps<Self>` (what every constructor takes: the common props and the children; `Self`, the element's class, is the `self` of their bindings and handlers), `Binding`, `Future<T>`, `ListModel<T>`, the aliases `Color`, `SizeClass`, `Scheme`, and the Lua-side props of `Repeater`, `ListView`, `If`, `Loader`, `Responsive`. Hand-written, shipped with the library's files as `imlui:/definitions/imlui.lua` (`src/resources/definitions/imlui.lua`) and copied as it is. |
| `types.lua` | Generated from the `TypeRegistry`. Per element type `Gauge`: `GaugeProps: ElementProps<Gauge>` (each writable property as its value, a binding function or a `bind`; the `on*` handlers), `Gauge: Element<Gauge>` (the element table: properties, handlers, methods; `<Gauge>` types the `self` of the common props' bindings and handlers, so `onHoveredChanged = function(self) self.value = 0 end` gets `self: Gauge`), the constructor `Gauge(props)` and `ui.Gauge`, and the alias `GaugeSignal` (its signal names). Per singleton `backend`: a class `backend` and the global (a singleton that is a [list model](#list-models): the global, typed `ListModel<T>`). The named structs and enums the members use. `connect`, with an overload per signal (`fn` typed like the handler) and the alias `ImluiSignal` of every signal name. |
| `skin_tokens.lua` | Generated from the linked skins' token schemas (`tokenSchemas()`, see [Tokens](theming.md#tokens)): more `ThemeTokens` fields, one per token a skin declares, typed by its kind (`Color` for a color) and documented with its skin, range or choices and doc, so a theme's and a design's `tokens` complete `neutralStroke1` or `hoverOpacity` too. The language server merges them with the shared tokens' class in `imlui.lua`. |
| `plugin.lua` | A LuaLS plugin that declares the app-level element ids of the scripts (**Element ids** below). Hand-written, shipped as `imlui:/definitions/plugin.lua` (`src/resources/definitions/plugin.lua`) and copied as it is. Not loaded at run time. |

```lua
-- types.lua (excerpt)
---A gauge with a needle.
---@class GaugeProps: ElementProps<Gauge>
---The needle's position, 0..`max`.
---@field value? number|(fun(self: Gauge): number?)|Binding
---Called when the needle reaches `max`.
---@field onPeak? (fun(self: Gauge, value: number))
---Called when `value` changes, with the new value.
---@field onValueChanged? (fun(self: Gauge, value: number))

---A gauge with a needle.
---@class Gauge: Element<Gauge>
---The needle's position, 0..`max`.
---@field value number
---Called when the needle reaches `max`.
---@field onPeak? (fun(self: Gauge, value: number))
---Called when `value` changes, with the new value.
---@field onValueChanged? (fun(self: Gauge, value: number))
---Sets both ends of the scale.
---
---`min` must be below `max`.
---@field setRange (fun(self: Gauge, min: number, max: number))

---A gauge with a needle.
---@param props? GaugeProps|number
---@return Gauge
function Gauge(props) end
ui.Gauge = Gauge
```

**Using them.** In VS Code, install the **Lua** extension (by sumneko, `sumneko.lua`). With `LUARC` (above) that's
all. Without it, generate the files and point the language server at the folder with a `.luarc.json` in the folder
the editor opens:

```json
{
    "runtime.version": "Lua 5.5",
    "runtime.plugin": "../build/lua-definitions/plugin.lua",
    "workspace.library": ["../build/lua-definitions"]
}
```

`workspace.library` and `runtime.plugin` take paths relative to the `.luarc.json`'s folder, or absolute ones. Other
editors with an LSP client use the same server and the same file.

**Element ids.** `Text { id = "title" }` makes `title` a free name of every
UI script ([Element ids](lua-api.md#element-ids)), which the language server can't know from a string. The plugin
(`runtime.plugin`) tells it: for each app-level id in a script, it adds `_G.title = Text {}` to the text the server
analyses (not to the file), so `title` is a global of the whole workspace, typed like what its constructor returns
(`title.text` is a `string`, `title.wrap = 1` is flagged), in every script. The declarations go on one line under
`---@diagnostic disable-next-line`, before the chunk's final `return` (where the file's locals, a component's
constructor included, are in scope) or at the end; the server maps positions back, so the file's diagnostics keep
their lines. The server asks once whether to trust the plugin (VS Code shows a prompt): it runs inside the language
server, never in the app, so it costs the app nothing. It reads the text, not the program, so it declares:

- an `id = "<name>"` field written as a string in a constructor call's table (`Name { ... }`, `ui.Name { ... }`),
  outside comments and strings, and not in a nested table or a function inside it;
- not one inside the function given to `component(...)`, one assigned to `delegate`, or any function with a
  parameter named `ids` (a builder or delegate defined apart): those ids are in a scope of their own
  ([Element ids](lua-api.md#element-ids)), reached as `ids.name`, typed `any`;
- not an id built by code (`id = "row" .. i`), one that isn't a Lua name, or one that collides with a Lua global or a
  name the definitions declare (`state`, a `ui` member, a constructor, a singleton): the runtime reports those
  ([Id collisions](lua-api.md#element-ids)).

**How C++ declarations appear.**

- **Properties**: their `LuaConvert` type (below). A read-only one is in the element class only, not in the props.
  An `std::optional<T>` is `T?`; a binding may always return `nil` (that resets the prop). A property that takes
  functions (`LuaFunction`) takes a function as its value, not as a binding.
- **[Raw properties](#raw-properties)**: optional fields of both classes (`menu? Element|false`): in the props as a
  value, a binding or a `bind` (`RawRead::Bindable`) or the value alone (`RawRead::ValueOnly`); no change signal.
- **Signals**: `on*` fields of both classes, and of the singleton's class. `type.signal("onPeak")` doesn't say its
  arguments, so the handler is `fun(self: Gauge, ...: any)`; declare them with
  `type.signal<double>("onPeak", {"value"})` (the types after `self`, and optionally their names) to get
  `fun(self: Gauge, value: number)`. They only document: `emit` isn't checked against them. The change signal of
  every property is `fun(self: Gauge, value: T)`. Singleton handlers have no `self`.
- **Methods**: `fun(self: Gauge, ...)` fields with the parameter and result types; a `Future<T>` result is
  `Future<T>`. Parameters are `arg1`, `arg2`, ... unless named:
  `type.method("setRange", &Gauge::setRange, {"min", "max"})` (one name per parameter; another count throws at
  registration). An `std::optional` parameter is optional (`max?: number`).
- **Constructors** take `<Name>Props`, or a value of the
  [default property](#nonvisual-defaultpropertyname-and-fillswidth) (`Gauge(0.5)`).
- **Docs** ([`doc(text)`](#docs-doctext)): the type's above `---@class <Name>Props`, `---@class <Name>` and the
  constructor; a member's as `---` lines above its `---@field` in each class it's in (the singleton's class too); the
  change signals get "Called when `name` changes, with the new value.". Each line of the text is a `---` line (a `\r`,
  trailing spaces and empty lines at the ends dropped, control characters made spaces); a line starting with `@` or
  `|` gets a `\` first, so it isn't read as an annotation. Handler and method types are in parentheses,
  `(fun(self: Gauge))`: LuaLS (3.19) drops the doc of the field after a line that ends in a bare `fun(...)`.
- **Named structs and enums** are declared once, in the "Value types" section: the struct's or enum's `doc` above its
  `---@class` / `---@alias`, a field's `.doc(...)` above its `---@field`. A struct's fields are required when every
  use of it goes to Lua, optional when any comes from Lua (or `outputOnly` decides): see
  [Enums and structs](#enums-and-structs). To know that, the generator describes every member twice: the first pass
  records the way each named type's values go (`LuaTypes::Flow`: `Output` for property values, results, signal
  arguments and value singletons, `Input` for writable properties in the props class, parameters and raw props; a
  struct passes its flow on to the types of its fields), the second writes the declarations.
- **`connect`** takes the signal names of the registered types (`ImluiSignal`), so a misspelled one is flagged. It has
  an overload per signal, `fun(target: Slider, signal: "onReleased", fn: (fun(self: Slider, value: number))): fun()`,
  so the listener's parameters are typed like the handler's: `connect(slider, "onReleased", function(self, value) ...
  end)` gets `self: Slider` and `value: number`, and a listener with a parameter too many is flagged. That needs the
  target's type: on an untyped one (`ui.ids.x` is `any`) `fn` is an untyped function.

**Types of values.** Each `LuaConvert<T>` describes its values as a LuaLS type expression (`luaTypeOf<T>()`, module
`imlui.types.lua_convert`):

| C++ | LuaLS |
|---|---|
| `bool`, integers, floats, strings | `boolean`, `integer`, `number`, `string` |
| `imlui::Color` | `Color` (a role, `"role/alpha"`, hex or `{r, g, b, a}`) |
| `std::optional<T>` | `T?` |
| `std::vector<T>` | `T[]` |
| string-keyed maps | `table<string, T>` |
| `std::pair<A, B>`, `std::tuple<Ts...>` | `[A, B]` (a LuaLS tuple) |
| `std::variant<Ts...>` | `A\|B` (`nil` for `std::monostate`) |
| an enum with `EnumNames<E>` | its names, `"low"\|"high"`; with a `name` that is a Lua identifier, an `---@alias` of that name |
| a struct with `LuaFields<T>` | `{ x: number, y: number }`; with a `name` that is a Lua identifier, a `---@class` of that name with a field per `field()`: required when the struct only goes to Lua, else optional (a missing one keeps its default); see [Enums and structs](#enums-and-structs) |
| `imlui::LuaFunction` | `function` |
| `imlui::Future<T>` | `Future<T>` (`Future<nil>` for `Future<void>`) |
| a [list model](#list-models) (`VectorModel<T>`, a `ListModel` subclass with an `Item` type, a pointer or `shared_ptr` to one) | `ListModel<T>` (`ListModel<any>` without `Item`; `?` for a pointer): `model[i]` is a `T`, `#model` an integer |

Named structs and enums are declared once in `types.lua`, wherever they're used. A `LuaConvert` of your own may add
the hook `static std::string luaType()`, or `static std::string luaType(imlui::LuaTypes& types)` when it's built from
other types (`luaTypeOf<M>(types)`) or declares named ones (`if (types.claim(name)) types.define(name, "---@class
...\n");`, module `imlui.types.lua_types`):

```cpp
template <> struct imlui::LuaConvert<Vec2> {
    static constexpr std::string_view name = "{x, y}";
    static std::string luaType() { return "{ x: number, y: number }"; }
    // push, check, get as before
};
```

Without one, its `name` is used when it is a LuaLS built-in type (`number`, `string`, `table`, `function`, ...), and
`any` otherwise.

**What LuaLS isn't told.**

- Element ids the plugin doesn't declare (**Element ids** above) are undefined globals to the language server: reach
  them through `ui.ids` (an `Ids`: `table<string, any>`, like a component's and a delegate's `ids`, since an id can name
  any type) or annotate a local (`---@type TextField` above `local nameField = ui.ids.nameField`).
- An unknown key in a constructor's table isn't flagged (LuaLS allows extra fields in a table literal), and neither is a
  prop a parent reads from a child of any type (a `TabBar` reads the `title` and `icon` of a child that isn't a `Tab`):
  only the child's own class is known.
- The fields imlui sets for itself (`__type`, `__base`, `__radioGroup`, ...) aren't declared.
- A binding function's result isn't checked against the prop's type (LuaLS checks the function, not the table it
  returns).
- `connect`'s overloads match the target's type loosely, so a signal of another type isn't always flagged.
- An element's class has what the C++ side holds (`nameField.text` is a `string`), though a field a script set to a
  binding function holds that function.
- `state(init)` returns a `table<string, any>` (a field initialized to `nil` would otherwise be typed `nil` for good),
  and `await(f)` unwraps a `Future<T>` to `T` (anything else passes through as `any`).
- A `Repeater`'s or `ListView`'s delegate gets its `item` as `any`, also for a `ListModel<T>` model: LuaLS 3.19 doesn't
  infer a callback's parameter from a generic table field, nor from a generic constructor (`---@generic T` over a props
  table) or class (`ListViewProps<T>`), and overloads per row type cancel each other out once there are two. Type it
  where it is written, with the `Delegate<T>` alias of the prelude's definitions (`KeyFunction<T>` for a `key`):
  `---@type Delegate<LogLine>` on the line above `delegate = function(line) ... end`, or `---@param line LogLine` above
  the function.
- `connect(model, signal, fn)` checks the signal against `ListModelSignal`.

## Threading and frame requests

Lua, the element tree, `notify` and `emit` are **main-thread only**. These tools hand work between threads, from the
highest level down:

| Tool | For |
|---|---|
| `runAsync(work, done[, fail]) -> Task` (on every `ScriptObject`) | Work an element or singleton starts: `work` on the background pool, its result to `done` on the main thread, only while the object lives. The [`Task`](#cancelling-a-job-task) cancels it. |
| `runAsync(work) -> Future<R>`, `imlui::Promise<T>` (module `imlui.types.future`) | A result a method returns to Lua, which the script [awaits](lua-api.md#async), with optional [progress](#progress); a method can also take a Lua future as a `Future<T>` argument. [Combinators](#combinators): `delay`, `withTimeout`, `race`, `all`. React to one settling with [`whenSettled` / `notifyWhenSettled`](#a-pending-property-backed-by-a-member-future). |
| `imlui::Live<T>` (module `imlui.types.live`) | A property a worker updates at any rate (telemetry, progress, status text): the UI applies the latest value at most once per loop iteration. |
| `VectorModel<T>::appender()` (module `imlui.types.vector_model`) | Rows a worker produces at any rate (a log tail): they reach the [list model](#list-models) in one batch per loop iteration. |
| `ScriptObject::Handle`, `imlui::post`, `runInBackground` | The lower level both are built on: your own threads, objects the host keeps alive. |

All of them are in `import imlui`.

### Background work owned by an element

`runAsync` runs `work` on the [background pool](#the-background-pool) and `done(result)` on the main thread:

```cpp
class Fetch final : public imlui::Element {
public:
    static void declare(imlui::TypeBuilder<Fetch>& type) {
        type.property("url", &Fetch::url, &Fetch::setUrl).property("text", &Fetch::text).signal("onError").nonVisual();
    }
    void render(imlui::Frame&) override {}

    void setUrl(std::string url) {
        if (url == m_url) return;
        m_url = std::move(url);
        runAsync(
            [url = m_url](std::stop_token stop) { return download(url, stop); }, // a worker thread: copies only
            [this, url = m_url](std::string body) {                           // the main thread, while `this` lives
                if (url != m_url) return; // a newer request replaced this one
                m_text = std::move(body);
                notify("text");
            },
            [this](std::string error) { emit("onError", error); });          // optional: what `work` threw
    }
    // url(), text() ...

private:
    std::string m_url, m_text;
};
```

| Argument | Called | Rules |
|---|---|---|
| `work` | On a worker thread, as `work(std::stop_token)` or `work()`. Returns `R` or `void`. | Never touches the object: give it copies of its inputs (and [`Live` writers](#live-properties)). Poll the token: it stops when the object dies (its handles go dead) or the pool shuts down. Work whose token stopped before it started is skipped. |
| `done` | On the main thread, as `done(R&&)` (`done()` for `void`), after `work` returned, **only if the object still lives**. | May use `this`, `notify`, `emit`. Also runs after a pool shutdown stopped the token, if the object lives: `work` decides what it returns then. |
| `fail` (optional) | On the main thread, as `fail(std::string message)`, when `work` threw; only while the object lives. | The message is `what()`, or `unknown C++ exception`. Without `fail`, the exception is reported like a script error (the error overlay and the log): `runAsync (<type>): <what>`. |

`work`, `done`, `fail` and `R` may be move-only. They are destroyed on whichever thread drops them last (a worker,
or the main thread), so their captures must not need the main thread (no Lua references). An exception thrown by
`done` or `fail` is reported like any posted function's (`posted function: <what>`). Call `runAsync` on the main
thread (it takes `handle()`); after `cancelHandles()` it does nothing.

#### Cancelling a job: `Task`

`runAsync(work, done[, fail])` returns an `imlui::Task` (module `imlui.types.task`), which call sites may ignore:

```cpp
void Finder::setQuery(std::string query) {
    m_search.cancel(); // the previous search: its token stops, its `done` never runs
    m_search = runAsync([query](std::stop_token stop) { return search(query, stop); },
                        [this](std::vector<Hit> hits) { m_hits = std::move(hits); notify("hits"); });
}
imlui::Task m_search;
```

| `Task` member | What |
|---|---|
| `cancel()` | Ends a running task as cancelled: stops `work`'s token (work not started yet is skipped) and **`done`/`fail` are never called** (an exception isn't reported either). `false` once the task ended. |
| `running()` | True until the task ends: `done`/`fail` is about to run (it is already false inside them), it was cancelled, or the job was dropped (the object died, the pool shut down before it started). |
| `cancelled()` | True once `cancel()` ended it. |

Copies share one state; every member is thread-safe. The end is decided once, atomically, so `cancel()` returning
`true` guarantees that `done`/`fail` won't run, from any thread. A default-constructed `Task` isn't running.
(`make()`, `stopToken()` and `finish()` are for the code that runs the job.)

The object's death is the cancellation: every way an element dies goes through the registry's finalizer, which calls
`cancelHandles()` before `destroyed()` and the destructors (garbage collection, a rebuilt page, a hot reload or
shutdown closing the Lua state). A singleton isn't cancelled by a hot reload: its work keeps running into the next
script ([work a singleton started](#singletons)). A singleton the host destroys keeps its handles alive until
`ScriptObject`'s destructor, after your own: call `cancelHandles()` first in your destructor if its work must see the
stop while your members still live.

### Futures

`imlui::Future<T>` (module `imlui.types.future`) is a result that arrives later. A method returns it like any value;
the script gets a [Lua future](lua-api.md#async) to `await` or chain:

```cpp
struct Report { std::string title; int pages = 0; };
template <> struct imlui::LuaFields<Report> {
    static constexpr std::tuple fields{imlui::field("title", &Report::title), imlui::field("pages", &Report::pages)};
};

imlui::Future<Report> Backend::fetch(std::string url) {
    return runAsync([url](std::stop_token stop) { return download(url, stop); }); // a worker: copies only
}
type.method("fetch", &Backend::fetch);
```

```lua
local load = async(function()
    local ok, report = pcall(await, backend:fetch(url))
    s.text = ok and report.title or ("failed: " .. report)
end)
```

**`runAsync(work) -> Future<R>`** runs `work` like the [two-argument form](#background-work-owned-by-an-element)
(`work(std::stop_token, imlui::Progress)`, `work(std::stop_token)` or `work()`, on the pool; it may be move-only)
and returns a future of its result (`Future<void>` for `void` work):

- done with what `work` returned; failed with the message of what it threw (`what()`, or `unknown C++ exception`);
- `work`'s token also stops when the future is cancelled (`fut:cancel()` in Lua, `Future::cancel()`);
- **the object's death cancels the future** (on the main thread, at the next loop iteration), and a result that
  arrives after that is dropped: the script's `await` raises `"cancelled"` (when its state is still alive), and
  nothing the object would have been needed for runs. Work stopped before it started is skipped, its future
  cancelled;
- it settles in the one function the worker posts with the result (the promise's `resolve`), at the next loop
  iteration: there is no main-thread step before it, so nothing on the main thread sees the result while the
  future is still pending.

**`runAsyncThen(work, then) -> Future<R>`** puts a main-thread step between the work and the future: `work` runs
exactly as for `runAsync(work)` (same signatures, token, `Progress`), then `then(result)` (`then()` for `void` work)
runs on the main thread, while the object lives, and the future is done with what it returns (`Future<void>` for
`void`). Use it when the work's result is big or C++-only (rows for a [model](#filling-a-model-and-reporting-to-lua),
a decoded image) and the script only needs a summary. Details:

- `then` may use `this`, edit models, `notify()` and `emit()`; it isn't called when `work` threw (the future fails with
  that message) or when the future was cancelled or the object died first (the future is cancelled);
- what `then` throws fails the future with its message (not a script error);
- **the future settles synchronously right after `then` returns**, in the same main-thread step: its `onSettled`
  handlers, then the Lua future's awaiters, run before anything else does. Inside `then` it is still pending
  (`pending()` is true there: notify a property defined by it with
  [`notifyWhenSettled`](#a-pending-property-backed-by-a-member-future)). So a cancel, or the object's death, wins
  only before `then` starts; once `then` ran, the future is done with its value (or failed with what it threw). A
  cancel from inside `then` cancels it, and what `then` returns is dropped;
- `work` and `then` may be move-only, and are destroyed on a worker or the main thread (no Lua references).

**Promises.** A result that comes from elsewhere (a callback API, another thread, a dialog) goes through a promise:

```cpp
imlui::Future<int> Backend::ask(std::string question) {
    auto [promise, future] = imlui::makePromise<int>(handle().stopToken()); // owner token: optional
    m_api.ask(question, [promise](int answer) { promise.resolve(answer); }, // any thread
              [promise](std::string error) { promise.reject(std::move(error)); });
    return future;
}
```

| `Promise<T>` member | What |
|---|---|
| `resolve(value)` (`resolve()` for `void`), `reject(message)` | Thread-safe. Settles the future on the main thread (posted with `imlui::post`, so at the next loop iteration). The first call wins; later ones do nothing. |
| `stopToken()` | Thread-safe. Stopped when the future is cancelled (by the script, C++ or the owner). |
| `progress(value)`, `reporter()` | Thread-safe. [Progress](#progress) before the result; `reporter()` is an `imlui::Progress` for work that shouldn't hold the promise (it doesn't keep it alive). |
| destructor | When the last copy goes without settling, the future is **cancelled**: a dropped job never leaves a script waiting. |

`makePromise<T>(owner)` takes an optional `std::stop_token`: once it stops, the future is cancelled and a value that
arrives later is dropped. `runAsync` passes its object's `handle().stopToken()`.

| `Future<T>` member (main thread) | What |
|---|---|
| `status()`, `pending()` | `FutureStatus::Pending`, `Done`, `Failed` or `Cancelled`. A default-constructed future is cancelled. |
| `value()` | `const T*`: the value once done, else `nullptr` (not for `Future<void>`). |
| `error()` | The message once failed; `"cancelled"` once cancelled. |
| `cancel()` | Settles it as cancelled and stops the promise's token (an adopted Lua future is cancelled too). `false` once settled. |
| `onSettled(fn)` | Calls `fn(const Future&)` once settled (now if it is). An exception it throws is reported. A handler that uses an object goes through the object's [`whenSettled`](#a-pending-property-backed-by-a-member-future) instead, which runs it only while the object lives. |
| `progress()` | `std::optional<double>`: the last progress applied, `nullopt` before the first. |
| `onProgress(fn)` | Calls `fn(double)` at each progress applied from now until it settles. An exception it throws is reported. |

- **Conversion.** Pushing needs `LuaConvert<T>::push` (a C++-only future of any `T` works without it). The value is
  converted when the future settles, into each Lua state it was pushed to that still lives: a future the new script
  of a failed hot reload read too still settles the old script's, which the engine fell back to. Pushing the same
  future again into a state pushes the same Lua object; a future that settled (or got progress) before it was pushed
  arrives that way.
  Reading needs `LuaConvert<T>::check`/`get` (or `T = void`): see [futures as arguments](#lua-futures-as-arguments).
- **Lifetime.** The Lua side is linked through a [`LuaFunction`](#lua-functions-luafunction), so a future whose
  state closed (hot reload, shutdown) settles only on the C++ side: a safe no-op for Lua. The shared state is
  released on the main thread (a promise's destructor hands it there), so promises may die on any thread. A future an
  element's method returns has its link kept with the element (and by the Lua future itself), like the element's
  other functions: an element that keeps its own pending future (`m_fill`), with a Lua handler on it that refers to
  the element (`self:fill(n):next(function() self.text = ... end)`), is still collected once Lua drops it; its death
  cancels the future, and the handlers see that.
- **Errors.** A rejection reaches the script as the error of `await` (or `catch`). One nothing handles is reported
  in the error overlay at the next frame ([unhandled rejections](lua-api.md#async)); a C++ `onSettled` handler counts
  as handling it. C++ itself reports nothing.
- `Future`, `onSettled` and `cancel` are main-thread only; a worker gets a `Promise` (or `runAsync`'s token and
  `Progress`).

#### Guarantees

What code that combines futures (the [combinators](#combinators), your own) may rely on, on the main thread:

- **The first settlement wins.** A future settles once; whatever comes later (`resolve`, `reject`, `cancel`, the
  owner stopping) does nothing. A promise's `resolve()`/`reject()` from any thread may race a `cancel()`: the first
  to reach the main thread wins, and a value that lost is dropped (`resolve` only posts; `cancel` settles at once, so
  a cancel made before the posted settlement ran wins). A `runAsyncThen` future has no such gap: it settles in the
  main-thread step that ran `then`, right after it, so a cancel wins only before `then` starts. `cancel()`
  returning `true` means no value or error follows.
- **Handlers run in order.** The `onSettled` handlers run once each, in the order they were added, right after the
  status changed (inside a handler the future is settled: `status()` says how, `cancel()` returns `false`), and
  before the Lua future hears, so Lua's awaiters and `next` handlers run after the C++ ones. A handler added to a
  settled future runs at once, inside `onSettled`, also from inside another handler. The `onProgress` handlers run
  in the order added, until one of them settles the future.
- **Handlers are released on settle.** Once the settled handlers ran, they and the progress handlers are destroyed,
  with what they captured. So a handler may capture futures and promises that lead back to its own future (a
  result's promise, the future it waits on): the cycle ends when the future settles. A future that never settles
  keeps its handlers as long as its state lives; that's what a promise that is never dropped, or an adopted Lua
  future that stays pending, does.

#### Combinators

Module `imlui.types.future_combinators` (in `import imlui`) builds futures from futures, on the main thread:

```cpp
imlui::Future<Report> Backend::fetchWithin(std::string url, int ms) {
    return imlui::withTimeout(fetch(std::move(url)), std::chrono::milliseconds{ms}); // "timed out after 800 ms"
}
imlui::Future<Report> Backend::fastest(std::string a, std::string b) {
    return imlui::race(fetch(std::move(a)), fetch(std::move(b))); // the slower one is cancelled
}
imlui::Future<std::vector<Report>> Backend::fetchAll(const std::vector<std::string>& urls) {
    std::vector<imlui::Future<Report>> each;
    for (const auto& url : urls) each.push_back(fetch(url));
    return imlui::all(std::move(each));
}
imlui::Future<void> Backend::pause(int ms) { return imlui::delay(std::chrono::milliseconds{ms}); }
```

| Function | Result |
|---|---|
| `delay(ms) -> Future<void>` | Done after `ms` (`std::chrono::milliseconds`; `<= 0`: at the next loop iteration) on the app clock. Cancelling it removes its timer. |
| `withTimeout(f, ms) -> Future<T>` | Settles like `f` (its value, error or cancellation) and reports `f`'s progress, unless `f` is still pending after `ms`: then it **fails** with `"timed out after <ms> ms"` and `f` is cancelled. |
| `race(f1, f2, ...)`, `race(std::vector<Future<T>>) -> Future<T>` | Settles like the first input to settle, **whichever way**: done, failed or cancelled. An input settled already wins at once (the first in order). The losers are cancelled. No inputs: cancelled. |
| `all(std::vector<Future<T>>) -> Future<std::vector<T>>` (`Future<void>` for `void` inputs) | Done with the values in order once all are done (at once for none). Fails or is cancelled like the first input that fails or is cancelled, and **the other inputs are cancelled** then (Lua's [`all`](lua-api.md#async) leaves them running). |

Shared rules:

- **Synchronous.** The result settles inside the settlement of the input that decides it, so a chain of
  combinators adds no loop iteration. `withTimeout` and `race` of a settled input settle at once.
- **Cancellation both ways.** Cancelling the result cancels every input still pending; so does the result settling
  any other way (a timeout, a race won, an `all` failed): nothing keeps running for a result nobody can get. An
  input cancelled from elsewhere makes `race`/`all`/`withTimeout` cancelled (it decides the race; `all` and
  `withTimeout` can't finish without it). The inputs are cancelled with `Future::cancel()`: a C++ future's work sees
  its token stop, an [adopted Lua future](#lua-futures-as-arguments) is cancelled outright.
- **Rejections.** Watching an input counts as handling its rejection. The result's own isn't marked handled: pushed
  to Lua and failed with nothing taking it (a timeout nobody awaits), it is reported like any
  [unhandled rejection](lua-api.md#async).
- **Lifetime.** A pending input keeps the result alive (its handler holds it, like a promise), so `onSettled`
  handlers on the result run although the method dropped it; the result keeps its inputs. Every such link is a
  handler, released on settle, and every input is settled by the time the result is, so all of it is freed then.
  An empty (default-constructed) input counts as cancelled. Values are copied out of the inputs (`T` must be
  copyable). `race` and `all` report no progress.
- **The timer.** `delay` (and `withTimeout`'s clock) is a main-thread timer of `imlui.runtime.main_timers`
  (`addMainTimer(seconds, fn) -> MainTimerId`, `removeMainTimer`), on the app clock. The engine runs the due timers
  at every loop iteration, after the posted functions and outside any frame, and sleeps no longer than until the
  next one, so it fires on time while the app idles, without rendering a frame or needing a Lua state (a delay
  outlives a hot reload, like any C++ future). The timer holds the future like a promise; dropped without ringing
  (the engine's shutdown, `clearMainTimers()`), it cancels it, and so a `withTimeout` waiting on it. Tests drive the
  timers on the simulated clock: `test::HeadlessFrame` runs them in `renderFrame` and `advanceTime`; without it,
  call `runDueMainTimers()` after `setClockSource`.

#### Progress

A future may report how far it got before it settles: a `double`, by convention 0..1 (not clamped; NaN is dropped).
Work passed to `runAsync` that takes a second parameter gets an `imlui::Progress` (module `imlui.types.progress`);
a promise reports with `promise.progress(v)`, or hands out `promise.reporter()`:

```cpp
imlui::Future<Report> Backend::fetch(std::string url) {
    return runAsync([url](std::stop_token stop, imlui::Progress progress) {
        return download(url, stop, [&](double done) { progress.report(done); }); // any thread, any rate
    });
}
```

Reports are coalesced like [`Live<T>`](#live-properties): the latest value wins, and the main thread applies at most
one per loop iteration (`imlui::post`) to `Future::progress()`, the `onProgress` handlers and the Lua future's
`f.progress` field (which requests a frame, so bindings update; `f:onProgress(fn)` in [Lua](lua-api.md#async)).
Reports made before `resolve`/`reject` apply before the settlement; reports after it (or after the future settled
another way) are dropped. `Progress` is cheap to copy, thread-safe, and an empty one drops every report.

#### Lua futures as arguments

A method may take an `imlui::Future<T>`: the script passes any Lua future.

```cpp
void Lab::after(imlui::Future<Report> f) { // lab:after(f), lab:after(async(fn)()), lab:after(backend:fetch(url))
    f.onSettled([this](const imlui::Future<Report>& done) { if (done.value()) show(*done.value()); });
}
```

- **A C++ future read back is itself.** The Lua future a `Future<T>` was pushed as reads back as that same
  `Future<T>` (same state, no extra hop), when `T` matches; and pushing a read future back gives the same Lua object.
- **Any other Lua future is adopted**: `future()`, an async function's, `sleep`, `all`, `next`/`catch`. The C++
  future settles when the Lua one does, synchronously inside Lua's settle: done with its first value converted by
  `LuaConvert<T>` (`nil` when there is none; `T = void` ignores values), failed with its error (as a string), cancelled
  when it is. A value that doesn't convert **fails** the C++ future with the conversion's mismatch, field path
  included: `bad future value (pages: integer expected, got string)`. Progress the Lua future reports
  reaches `progress()`/`onProgress`. Passing a future to C++ counts as handling its rejection (not reported).
- **Cancelling either side cancels the other**: they are one future. `Future::cancel()` cancels the Lua future (and
  what it waits on, per the [Lua rules](lua-api.md#async)); `f:cancel()` cancels the C++ one.
- **Lifetime.** While the Lua future is pending it keeps the C++ state alive (like a promise does), so `onSettled`
  handlers run even when the method kept no `Future`. If the Lua state closes first (hot reload, shutdown), the C++
  future is cancelled (at the next loop iteration). The C++ side doesn't keep the Lua future: one that Lua dropped while
  pending can never settle, so it is collected, and that cancels the C++ future too (at the next loop iteration).
  Reading the same pending Lua future over and over (every frame) costs nothing that stays: a read as the type of its
  first read gives that first C++ future back, and a read as another type whose `Future` C++ dropped without an
  `onSettled`/`onProgress` handler (and didn't push into another Lua state) is let go, with its Lua entries, the next
  time the Lua future's lists grow. A settled Lua future read again adds nothing to it.
- A non-future argument raises `bad argument #1 to 'lab:after' (future expected, got number)`.

**Any future: `Future<void>`.** `T` decides which Lua futures a parameter takes. `Future<void>` takes **every** Lua
future and ignores its values (`sleep(ms)`, an async function, `future()`, a C++ future of another type, which is
adopted rather than read back). `Future<std::optional<T>>` takes one with a `T` or with no value (`nil`:
`std::nullopt`). Any other `T` fails the C++ future (`bad future value (integer expected, got nil)`) when the Lua
future settles with no value or a wrong one. So a combinator over Lua futures is written for the values it needs:

```cpp
// Any future; the script gets a Future<nil> back (the values are lost).
imlui::Future<void> Lab::timeout(imlui::Future<void> f, int ms) {
    return imlui::withTimeout(std::move(f), std::chrono::milliseconds{ms});
}
// A typed one keeps the value: lab:fetchWithin(backend:fetch(url), 800).
imlui::Future<Report> Lab::fetchWithin(imlui::Future<Report> f, int ms) {
    return imlui::withTimeout(std::move(f), std::chrono::milliseconds{ms});
}
```

A script that wants a timeout or a race that keeps whatever values the futures have uses the prelude's
[`timeout(f, ms)` and `race{...}`](lua-api.md#async), which need no C++.

#### A `pending` property backed by a member future

`Future::onSettled(fn)` knows nothing of the object that added it: a handler capturing `this` may run after the
object died (the object's death cancels its `runAsync` futures at the next loop iteration, and runs their handlers
then), or inside its destructor. Two `ScriptObject` members tie the handler to the object's life instead:

| Member (main thread) | What |
|---|---|
| `whenSettled(f, fn)` | Calls `fn(const Future<T>&)` (or `fn()`) once `f` settles, any way, **only while the object lives**: at once when `f` is settled already (an empty future counts as cancelled), else synchronously inside its settlement. Once the object's handles die (`cancelHandles()`, which an element gets before `destroyed()`, or else `ScriptObject`'s destructor), `fn` is never called and is destroyed then, with what it captured; after that, `whenSettled` does nothing. `fn` may be move-only and may use `this`, `notify()` and `emit()`. An exception it throws is reported. |
| `notifyWhenSettled(f, "name")` | `whenSettled(f, [this] { notify("name"); })`. |

They work with every future: `runAsync`/`runAsyncThen` ones, promises, [combinator](#combinators) results and
[adopted Lua futures](#lua-futures-as-arguments). The usual use is a read-only property that says whether a job runs,
defined by the job's future, so it can't disagree with it:

```cpp
class Backend : public imlui::ScriptObject {
public:
    static void declare(imlui::TypeBuilder<Backend>& t) {
        t.property("filling", &Backend::filling).method("fill", &Backend::fill);
    }
    [[nodiscard]] bool filling() const { return m_fill.pending(); }

    imlui::Future<FillReport> fill(std::string path) {
        m_fill.cancel(); // the previous fill: cancelled, and its notifyWhenSettled notifies (false)
        m_fill = runAsyncThen([path](std::stop_token stop) { return readLogFile(path, stop); },
                              [this](std::vector<LogLine> rows) {
                                  m_logs.replace(std::move(rows));
                                  return FillReport{static_cast<int>(m_logs.size())};
                              });
        notify("filling");                   // true
        notifyWhenSettled(m_fill, "filling"); // false: done, failed or cancelled
        return m_fill;
    }

private:
    imlui::VectorModel<LogLine> m_logs;
    imlui::Future<FillReport> m_fill; // default-constructed: cancelled, so `filling` starts false
};
```

```lua
Text { text = function() return backend.filling and "Loading..." or "" end }
local load = async(function()
    local report = await(backend:fill("app.log"))
    assert(not backend.filling) -- settled: notified before the await resumed
end)
```

The notification runs inside the settlement, before Lua's awaiters resume, so `backend.filling` already reads
`false` in `onFillingChanged` and right after the `await`. Notifying from inside `then` would read `true`: the future
is still pending there.

**Destructors.** The object's death cancels its `runAsync` futures (and stops their work), so a destructor needn't
cancel them. One that cancels member futures anyway (or settles them another way) calls `cancelHandles()` first:
before that the object still lives, and the handlers would run inside the destructor, notifying from an object being
destroyed.

### Live properties

`imlui::Live<T>` is a property value that any thread sets and the UI sees at most once per main-loop iteration,
latest value wins:

```cpp
class Backend : public imlui::ScriptObject {
public:
    static void declare(imlui::TypeBuilder<Backend>& t) { t.property("load", &Backend::load); }
    [[nodiscard]] double load() const { return m_load.get(); } // the last applied value

    void startSampling() {
        runAsync([load = m_load.writer()](std::stop_token stop) { // the writer, not `this`
            while (!stop.stop_requested()) load.set(sampleCpuLoad()); // any rate
        }, [] {});
    }

private:
    imlui::Live<double> m_load{*this, "load"}; // the owner and its declared property (and an initial value)
};
```

| `Live<T>` member | What |
|---|---|
| `Live(owner, "name", initial = T{})` | A member of `owner` (element or singleton), constructed in its constructor (main thread). |
| `set(v)` | Any thread, while the owner lives: stores `v` under a lock; if no apply is queued, posts one through the owner's handle. Sets on the main thread are deferred the same way. |
| `get()` | Main thread: the last applied value. The declared getter returns it. |
| `writer()` | A `Live<T>::Writer`: copyable, thread-safe `set(v)` that stays safe after the owner died (it does nothing then). Give workers this, not `this`. |

The apply runs on the main thread, only while the owner lives: it moves the latest value to `get()`'s side and calls
`owner.notify("name")`, which writes it back to Lua, emits `on<Name>Changed` and requests a frame. A thousand sets
between two loop iterations cost one apply and one `notify`.

### The background pool

`imlui::runInBackground(work)` (module `imlui.runtime.background`) queues `std::function<void(std::stop_token)> work` from
any thread on a process-wide pool that starts lazily: threads are created as work comes in, up to
`backgroundThreadLimit()` (`hardware_concurrency() - 1`, clamped to [2, 8]). Tasks start in the order they were
queued. One that throws is reported on the main thread (`background task: <what>`). When the OS has no thread for another
worker, the running ones take the task; without any, `runInBackground` throws `std::system_error` and drops it.

`Engine::run()` shuts the pool down when it returns (`shutdownBackground()`, after the Lua state closed and the window
went):

1. Work queued from then on starts a new pool.
2. Every task's stop token is stopped (stop callbacks run on the shutting-down thread).
3. Queued tasks are dropped: destroyed without running.
4. If every running task returns within 1 s (`backgroundShutdownWait`; `shutdownBackground(wait)` takes another),
   the workers are joined. Otherwise they are detached: each ends after its current task, keeping the pool's state
   alive itself. Threads a subsystem keeps for itself end with these: `addBackgroundShutdown(fn)` makes every
   shutdown call `fn(deadline)` before it waits (the file picker's disk calls, whose threads may block in the OS for
   good, do).

So a task should poll its token and return soon after it stops; one that doesn't delays the exit by at most the
wait. A pool never shut down (no `Engine::run()`, or work queued after it returned) is not joined: the OS ends its
threads at process exit. The pool's and the main-thread queue's state are never destroyed, so a worker that outlives
`main()` can't meet them half-destroyed; what its own captures use is up to it.

### Lower level: handles and posts

`imlui::post(fn)` (module `imlui.runtime.main_thread`) queues a function on the main thread from any thread:

```cpp
imlui::post([&backend, result] { backend.setResult(result); }); // thread-safe; wakes the loop
```

`engine.post(fn)` is the same call for code that has the `Engine`. The function runs at the next loop iteration,
outside any frame, in the order things were posted. It may call `notify` or `emit`, which request a frame. The
loop is woken through an SDL user event (`platform::Window::postEmptyEvent`), so this works while the app is idle and sleeping. A posted function
that throws is reported like a script error (the error overlay and the log, `posted function: <what>`), and the
functions after it still run. `notify` and `emit` run protected, so a Lua error they meet (a script's `__newindex` on
the element table, out of memory) is reported the same way instead of aborting the process. Functions posted before
`run()` wait and run at its first loop iteration. Functions still queued when `run()` returns are dropped (destroyed
on the main thread without running), and so is what their destructors post (a `Promise`'s last copy posts its
future's cancel): nothing of theirs stays queued.

This is fine for objects the host owns and keeps alive (the `Engine`, a singleton held by a `shared_ptr`). It is
**not** enough for an element: Lua owns it and deletes it when it collects the element table, when a page is
rebuilt, and when a hot reload closes the Lua state, possibly while a worker is still busy. A worker that posts
`[this] { notify("value"); }` would then touch a deleted object. For your own threads, take a **handle** on the main
thread and give the worker only the handle and copies of its inputs (what `runAsync` does for you):

```cpp
std::thread{[handle = handle(), this, url = m_url] {
    std::string body = download(url, handle.stopToken()); // slow; stops when the element dies
    handle.post([this, body = std::move(body)] {           // main thread, and only while `this` lives
        m_text = body;
        notify("text");
    });
}}.detach();
```

`ScriptObject::handle()` (main thread) returns a `ScriptObject::Handle`, a weak, copyable, thread-safe token. Elements
and singletons both have it:

| `Handle` member | What |
|---|---|
| `alive()` | True until the object is destroyed (or `cancelHandles()` ran). Thread-safe; a worker polls it as its "cancelled" flag. |
| `stopToken()` | A `std::stop_token` stopped when `alive()` turns false (already stopped for an empty handle). Stop callbacks on it run on the main thread, inside `cancelHandles()` or the destructor. |
| `post(fn)` | Queues `fn` like `imlui::post`. On the main thread, `fn` runs **only if the object is still alive** (otherwise it is destroyed without running), so it may use the object's `this`. Returns false, dropping `fn`, when the object is already gone. |

`cancelHandles()` or, at the latest, `ScriptObject`'s destructor stops the handles on the main thread, where posted
functions run too, so the object can't die between the check and `fn`. Rules for your own threads:

- **Don't join slow work in the destructor** (or in `destroyed()`): that freezes the UI, a reload or the app's exit
  until the work finishes. Detach the thread (or let a shared object own it) and let it notice the cancellation
  through `handle.alive()` / `handle.stopToken()`, or a flag of your own that your destructor sets.
- The worker never touches the object or its members itself, only the copies it was given. Everything that reads
  or writes the object goes into `handle.post`.
- A detached worker may outlive the element, the `Engine`, even `main()`'s return: what it uses must stay alive
  through its own captures, and the work should be short or cancellable.

### Frame requests

Frames are rendered on demand. `notify` and `emit` request one, and so do input and animations. An element whose
look changes over time by itself (a clock, an indeterminate animation, a timer) must ask for the next frame from
`render()`: `frame.requestFrame()` for "as soon as possible", or `frame.requestFrameAfter(seconds)` for the next
due time. The built-in `Timer` does the latter.

A transition doesn't need either: the animation helpers of `imlui.runtime.animation` (namespace `imlui::motion`;
`imlui.widgets.common` and `import imlui;` re-export them) request frames while their value moves and stop once it has
settled. Each is called every frame from `render()` with the current target, keyed by an
ImGui ID (the item's, plus a small offset per value), returns this frame's value, and starts at the target on its first
call (nothing animates on appear). They run at the same pace at any frame rate, and with [reduced
motion](theming.md#reduced-motion) return the target at once. An element that moves by the clock on its own asks
`motion::reduced()`.

| Function | Motion |
|---|---|
| `motion::animate(id, target, speed = 14, epsilon)` | Exponential smoothing: a 60 Hz frame closes `speed / 60` of the distance. Pass `motion::pixelEpsilon` for a value in pixels. |
| `motion::tween(id, target, seconds, easing = motion::Easing::Standard)` | A fixed duration along an easing (`Linear`, `In`/`Out`/`InOutQuad`, `...Cubic`, `OutBack`, `Standard`: Material 3's, the default). A new target while it moves bends the curve and keeps its progress, so the move still ends on time; at rest (and near the curve's end, or past `OutBack`'s overshoot) it starts over from the current value. `motion::easingByName("outCubic")` reads a script's name. |
| `motion::spring(id, target, stiffness = 170, damping = 1, epsilon)` | A spring that keeps its velocity, so a target that moves mid-way bends the motion; `damping` is the ratio (1 critical, below 1 overshoots; cut to 0.05..10), `stiffness` at most 1e6. The best fit for a target that changes all the time (a value that streams in). |
| `motion::animateColor(id, ImVec4 target, speed = 14)` | `animate` per channel (each under its own id, `motion::channelId(id, channel)`). |

Each settles on its target once within `epsilon`, or once a frame's step no longer moves it (near a large value a step
is below a float's resolution), and then stops requesting frames. `motion::jumpTo(id, value)` puts a value at rest (a
widget set it itself), `motion::forget(id)` drops it, `motion::hasValue(id)` and `motion::valueOf(id)` look at the
store. Two readers that ask for one id with different targets in the same frame each frame don't request frames forever:
the last one's target is taken for the next frame, but only the first such frame asks for one.

## Ticking elements

`render()` only runs while the element is rendered. An element that must act on its own, also when its page isn't
shown (a timer, a poller), turns on **ticking** with `setTicking(true)` (protected; typically in the constructor or
in a setter). While it's on, `tick(now)` runs at the start of every frame, before the tree renders, whether the
element is rendered or not, with its properties synced first. `now` is the app clock's time in seconds
(`clockTime()` from `imlui.runtime.clock`, what `ui.time()` returns). Turning ticking on requests a frame, so the first
`tick()` comes on the next frame; after that, frames are rendered on demand, so ask for the frame you need with
`requestFrameAfter(seconds)` (module `imlui.runtime.frame_request`). `setTicking(false)` stops it, and so does the
destructor.

```cpp
class Poller final : public imlui::Element {
public:
    static void declare(imlui::TypeBuilder<Poller>& type) {
        type.property("interval", &Poller::interval, &Poller::setInterval).signal("onPoll").nonVisual();
    }
    Poller() { setTicking(true); }
    void render(imlui::Frame&) override {}
    void tick(double now) override {
        if (now - m_last >= m_interval) {
            m_last = now;
            emit("onPoll");
        }
        imlui::requestFrameAfter(m_interval - (now - m_last));
    }
    // interval() / setInterval() ...

private:
    double m_interval = 1.0;
    double m_last = 0.0;
};
```

An element ticks until ticking is turned off or the element is destroyed, that is until Lua collects its element
table. Ticking follows the table's lifetime, not whether it is in the rendered tree: an element on a hidden page, in
an unselected `Loader` page kept in a table, or held only by a variable keeps ticking. When an inline container
**drops** children (a `Repeater`/`ListView` delegate rebuilt or removed because its model changed, a `Loader` or
`Responsive` item replaced by another), the next frame's `ui.__tick` runs a full garbage collection before ticking
when a ticking element is among the dropped children or inside one (it follows each ticking element's parent links;
dropped content without one costs no collection), so a dropped element that nothing else references is destroyed
and stops right away. An element dropped some other way (a table you edit yourself), or one that only a dropped
element's function refers to (not a child in its tree), stops at the next garbage collection. An `id`
doesn't keep a dropped element alive ([ids are weak](lua-api.md#element-ids)). Give the element a `running`
property (like the built-in `Timer`) when scripts need to stop it. `timer.cppm` is the complete example.

A ticking element that something else still references (a script's variable) lives on after the drop. It is told:
`dropped()` runs for each ticking element found among the dropped children or inside one, at that frame's start,
before the collection and before `tick()`. The default does nothing (a `Timer` keeps firing until it's collected);
the audio feature's `AudioPlayer` stops its sound there, as leaving the tree means for a player. An element that a
script makes and never puts in a tree is never dropped.

## Skins

What the controls look like is a **skin**: an `imlui::Skin` (module `imlui.skin`, part of `import imlui;`) draws and
measures every control the elements show, and gives the chrome some elements draw themselves. The base class is abstract
and draws nothing: every control is a pure virtual function (only `tokens()` has a default). Each look is an add-on
skin: `MaterialSkin` (`"material"`, module `imlui.skin.material`, target `imlui::skin_material`) draws Material 3's
controls (the `md::` widgets), `FluentSkin` (`"fluent"`, `imlui.skin.fluent`, `imlui::skin_fluent`) Fluent 2's. A skin
of your own usually **derives from one of them** and overrides only the controls it draws differently; everything else
stays what that skin draws. Its program chooses that skin too (`SKINS material`, which links `imlui::skin_material`), or
the skin's own target links it (`LINKS imlui::skin_material` when the skin is an add-on of its own, [Adding a
design](#adding-a-design)): then a program that chooses your skin alone carries the base skin's files too (Roboto:
`linkedBaseSkins()`), without registering its design. **A design's data** lives in its folder: Material's in `src/imlui/skin/material/`, Fluent's
in `src/imlui/skin/fluent/` ([Registering a design](#registering-a-design)). Register it by name, and a script selects
it with the theme ([Designs](theming.md#designs)). [Adding a design](#adding-a-design) walks through a complete one:

```cpp
import std;
import imgui;
import imlui;
import imlui.skin.material; // MaterialSkin: the program chooses `material` (SKINS material)

// Flat, square buttons; every other control (and the FAB) stays Material.
class SquareSkin : public imlui::MaterialSkin {
public:
    std::string_view name() const override { return "square"; }

    bool button(const char* label, imlui::ButtonVariant variant, ImVec2 size,
                std::string_view icon) const override {
        using namespace imlui;
        if (variant == ButtonVariant::Fab) return MaterialSkin::button(label, variant, size, icon);
        const ImVec2 sz = buttonSize(label, variant, size, icon); // draw exactly what layouts measured
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool clicked = ImGui::InvisibleButton(label, sz);
        const Scheme& s = widgets::scheme();
        const bool dis = widgets::itemDisabled();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        draw::fillRoundRect(dl, p, {p.x + sz.x, p.y + sz.y}, 0.0f,
                          dis ? widgets::disabledContainer() : ImGui::IsItemHovered() ? s.primaryContainer : s.primary);
        draw::drawTextV(dl, TextStyle::LabelLarge, p.x + dp(16), p.y + sz.y * 0.5f,
                      dis ? widgets::disabledContent() : s.onPrimary, widgets::visibleLabel(label));
        return clicked;
    }

    ImVec2 buttonSize(const char* label, imlui::ButtonVariant variant, ImVec2 size,
                      std::string_view icon) const override {
        using namespace imlui;
        if (variant == ButtonVariant::Fab) return MaterialSkin::buttonSize(label, variant, size, icon);
        const float natural = draw::measure(TextStyle::LabelLarge, widgets::visibleLabel(label)).x + dp(32);
        return {layout::itemWidth(size.x, natural), size.y > 0 ? size.y : dp(32)};
    }
};

int main(int argc, char** argv) {
    imlui::registerSkin("square", [] { return std::make_unique<SquareSkin>(); });
    imlui::Engine engine{imlui::defaultConfig(argc, argv)};
    return engine.run();
}
```

```lua
theme { design = "square" }
```

- **Override a draw function together with its size function** (`button` + `buttonSize`, `checkbox` +
  `checkboxSize`, ...). Layouts place a control by its size before it draws ([intrinsic sizes](#intrinsic-sizes)),
  so the two must agree; have the draw function call the size function, as above. Containers come as begin/end pairs
  (`beginCard`/`endCard`, `beginDialog`/`endDialog`, `beginMenu`/`endMenu`, ...): override both. A card's `padding`
  is an `Insets` (dp, a side each, the Card element's `padding` and `paddingLeft`, ...): a card drawn on
  `widgets::beginCard` pads each side by it (`widgets::window_padding` where the two sides of an axis differ), and its
  `cardSize` adds the top and bottom ones.
- **The parameters are the same for every skin**: the vocabulary types (`ButtonVariant`, `TextFieldOptions`, ..., module
  `imlui.controls`, namespace `imlui`: they belong to no skin) and the same meaning (a width of 0 is the natural size,
  -1 fills: resolve it with `layout::itemWidth(requested, natural)`). The virtuals have no default arguments, so a call
  means the same through any subclass. See `src/imlui/skin/base.cppm` and the Material controls' declarations in
  `src/imlui/skin/material/` for what the arguments mean.
- **One instance draws every control**, from the main thread, through `const` functions: keep per-control state in
  ImGui (`motion::animate(id, target)`, `motion::tween`, `motion::spring`, `motion::animateColor`, the window's
  storage) keyed by the item's ID, not in members.
  The factory runs when the design becomes active (and again when its registration changed); the instance lives
  until another design is picked.
- **The theme picks it between frames.** `skin()` returns the active skin: the one registered under
  `theme().design`, looked up again whenever the theme changed (`themeGeneration()`). A design switches with the
  theme at the start of a frame, never in the middle of one, and the layouts measure the new sizes on that frame.
  `registerSkin` before `engine.run()`; registering later (or replacing a name, `"material"` included) takes effect
  from the next frame, never in the middle of one: replacing the active design's skin makes it again from the new
  factory, while registering another name leaves the active instance alone. Registering a skin under the name of a
  design a script registered (`registerDesign`) takes the name: the Lua design goes, and a reload doesn't clear the
  skin's. `unregisterSkin(name)` removes one (a plugin unloading its skin): a theme naming it draws the default
  design from the next frame; the design registered under the name stays (`unregisterDesign`), and a skin a Lua
  design still draws with stays (it returns false). `hasSkin(name)` and `skinNames()` list what `theme { design = ... }` accepts; a `Theme`
  built in C++ with an unknown `design` draws the default design, the first skin the build chose (and logs a
  warning).
- **Use the drawing helpers.** `draw::fillRoundRect`, `strokeRoundRect`, `drawTextV`, `drawIcon`, `widgets::scheme()`,
  the disabled colors and the rest of `imlui.widgets.common` (the core's `imlui::draw`, `imlui::text`,
  `imlui::motion`, `imlui::layout` and `imlui::widgets`) decide no look, so they're shared by every skin (and cull
  off-screen drawing for you). Colors come from the scheme's roles, so `theme { colors = ... }` works under any skin.
- **Reuse the behaviour, draw your own look.** Where a control has rules beyond its drawing, the core's
  `imlui.widgets.*` modules export them for every skin (Material and Fluent draw with them):
  `widgets::spinBoxApply`/`spinStepSize` (a spin box's value),
  `widgets::sliderRange`/`sliderDragTo`/`sliderFraction`/`sliderStops`/`sliderStopAt` (a slider's drag, snap and ticks),
  `widgets::colorPickerBody` (a color field's popup content, with your hex box; `widgets::colorPicker` is the picker alone, `widgets::colorHexBox` the box alone), `widgets::beginModal`/
  `closeModalOnRequest` (a dialog's open and close rules; `modalCloseRequested` and `closeModal` apart, for a dialog
  that plays an exit before it goes), `widgets::beginModalDrawerWindow`/`beginModalDrawerSheet` (a modal drawer's slide,
  window and dismissal), `imlui.widgets.calendar_view` (a calendar's days, limits, keyboard and month and year views:
  your `calendar()` places and paints `widgets::calendarDay`s), and `widgets::drawChart` with a `ChartPalette` (a chart
  in your colors). Your controls then behave like the built-in ones, edge cases included.
- **Your own elements** draw controls with `imlui::skin().button(...)`, so they follow the design.
- **A skin of your own from scratch** derives from `Skin` and implements every function, `focusRing` (the ring around
  a focused element with a pointer prop) included; the compiler lists what is missing.

What goes through the skin and what stays a direct call into the core is listed in
[Architecture](architecture.md#skins). The controls a Material composite draws inside go through your skin too (when it
derives from `MaterialSkin`): override `iconButton` and the spin box's steppers and the snackbar's close button follow
it; `menuItem` and `beginAnchoredMenu`/`endAnchoredMenu` restyle the dropdown's menu, `textField` the color field's hex
box, `button` the date and time popups' actions (the `colorpicker` and `calendar` features' Material looks nest the
active skin's controls the same way). Override the composite itself (`snackbar`, `spinBox`, `dropdown`) when its own
frame should change too; the color field, the calendar and the pickers' popups are the features' looks ([Feature
looks](#feature-looks)). A date or time field is your `textField()` with `TextFieldOptions::opener` set
(`widgets::textFieldInput` does its part) and the calendar look's `pickerChrome()` icon.

**Run your skin through the skin test kit.** imlui ships the checks every skin passes, its own included, in
`imlui::testing` ([The skin test kit](development.md#the-skin-test-kit)), and one CMake call runs them on yours, from
imlui's source or an installed imlui alike:

```cmake
imlui_skin(square DIR skins/square ICONS material LINKS imlui::skin_material)   # step 5 of Adding a design
imlui_add_skin_tests(square_skin_tests SKINS square)                            # SkinTest.<Check>/square, label skin
```

It checks that each control's footprint is exactly its size function's; that every call and begin/end pair leaves
ImGui's and imlui's stacks, and your skin's own scopes, as it found them; that every state draws (hovered, pressed,
focused, disabled, checked, empty and long labels, unknown icons) in light and dark, at the small, medium and large
token presets and other DPI scales; that the chrome queries are sane; that every name `iconNames()` lists is in your
pack and your controls draw no other (a skin that draws another pack's names than Material's overrides
`iconNames()`); that your type ramp draws with your faces; that text meets WCAG 2's contrast on what it is drawn over, in [high contrast](theming.md#high-contrast) too;
that keyboard focus changes what a control draws; that a control draws inside its item rect; and that switching to the
program's other skins and back from Lua errs, leaks and moves nothing. Name with SKINS the skins your app ships with
yours: the switch goes through all of them.

Two virtuals tell the kit what your skin does on purpose, so it holds you to the rest:

- `Outset drawOutset(ControlKind kind) const`: how far, in pixels, a control of that kind may draw past its item rect
  on each side: a focus ring outside it, a shadow, a label on its border. The default is none. `MaterialSkin` derives
  its values from its tokens (the focus ring's offset and width, its buttons' shadow, an outlined field's floating
  label), so a skin that derives from it and keeps its controls inherits them; a control you draw yourself past its
  rect needs its kind's outset raised.
- `std::vector<ScopeDepth> scopeDepths() const` and `void restoreScopes(std::span<const ScopeDepth>) const`: the depth
  of each push/pop scope of the skin's own (a token stack of yours), which every call must leave as it found, and how
  to put them back after a call that didn't. The default has none.

### Tokens: `tokens()`

`Skin::tokens()` returns the skin's metrics, a `SkinTokens` (module `imlui.theme.skin_tokens`): control and compact
heights, the control and overlay radii, the stroke, focus and underline widths, `buttonFill`, `paddingX`, `gap`,
`iconSize`, `submenuGap`, `density`, and the selection, hover and pressed fills the features' neutral looks draw with
(`selectedFill`, `selectedContent`, `hoverFill`, `pressedFill`; [Tokens](theming.md#tokens)). Both skins draw from it. `Skin::tokens()`'s default, which
`MaterialSkin` keeps, returns `designTokens(theme())`: its design's tokens (Material's for `"material"` and for a skin
registered without a design: `material::tokens()`, its overlay radius the theme's `shape.extraLarge`) with the theme's
`tokens` overrides applied (`applyTokenOverrides`), made again whenever the theme changes. Each of its forwards makes
`tokens()` the `md::` widgets' tokens for the call (`md::pushTokens`/`md::popTokens`, module
`imlui.skin.material.tokens`), so a `MaterialSkin` subclass that overrides `tokens()` restyles every Material control it
keeps; an `md::` call outside a skin draws with `material::tokens()`. `FluentSkin` returns `fluent::tokensFor(theme())`
the same way, and its controls draw from it. A skin of your own can change the defaults:

```cpp
class RoundSkin : public imlui::FluentSkin {
public:
    std::string_view name() const override { return "round"; }
    const imlui::SkinTokens& tokens() const override {
        // Pill controls; the theme's overrides still apply on top. Made again when the theme changes.
        if (m_generation != imlui::themeGeneration()) {
            m_generation = imlui::themeGeneration();
            imlui::SkinTokens base = imlui::fluent::tokensUnder(imlui::theme());
            base.controlRadius = 16.0f;
            m_tokens = imlui::applyTokenOverrides(base, imlui::theme().tokens, imlui::theme().scheme);
        }
        return m_tokens;
    }

private:
    mutable imlui::SkinTokens m_tokens;
    mutable std::uint64_t m_generation = ~std::uint64_t{0};
};
```

Every Fluent control reads `look()` (`{tokens(), colors()}`), so overriding `tokens()` or `colors()` restyles all
of them; on a Material subclass, overriding `tokens()` restyles the Material controls the same way. The ImGui style
follows the design's tokens (`designTokens(theme())`), not a skin's `tokens()` override: the theme layer can't ask a
skin. Give the design the tokens ([Registering a design](#registering-a-design)) when raw ImGui should follow them too.

`MaterialSkin` also pushes its own tokens with them, `look()` (a `material::MaterialLook`: the state-layer opacities and
the ripple, [Material's tokens](theming.md#materials-tokens)); `md::look()` reads them, and an `md::` call outside a
skin draws with Material's defaults. A subclass can override `look()` as it overrides `tokens()`.

### Declaring tokens for a new skin

The shared tokens (`SkinTokens`) are what every skin draws with. A skin with values of its own a theme should reach
(colors, opacities, a switch) declares them as **its tokens**: a theme then sets them by name with the shared ones
(`theme { tokens = { glow = 0.5 } }`), a design per mode (`modes.dark.tokens`), and the library does the rest:
validation and errors, `tokensOf(design)`, the editor's definitions (`skin_tokens.lua`), the skin test kit's
DeclaredTokens and TokenDefaults checks. Fluent's 106 alias colors and Material's `MaterialLook` are declared so
(`src/imlui/skin/fluent/design.cppm`, `src/imlui/skin/material/design.cppm`). The parts, module
`imlui.theme.skin_tokens` and `imlui.theme.theme`:

```cpp
// The values, a plain struct: float, bool, Color or an enum members.
struct GlowLook {
    float glow = 0.4f;               // a Number
    bool pulse = true;               // a Bool
    imlui::Color glowColor{1, 1, 1, 1}; // a Color
};

// One TokenField per member: its spec (name, kind, doc, a number's range, an enum's choices) and how to get and set it.
constexpr std::array<imlui::TokenField<GlowLook>, 3> glowFields{
    imlui::tokenField<&GlowLook::glow>({.name = "glow", .doc = "How far a hovered control glows.", .min = 0, .max = 1}),
    imlui::tokenField<&GlowLook::pulse>({.name = "pulse", .kind = imlui::TokenKind::Bool, .doc = "Whether it pulses."}),
    imlui::tokenField<&GlowLook::glowColor>({.name = "glowColor", .kind = imlui::TokenKind::Color,
                                             .doc = "The glow's color."}),
};
constexpr auto glowSpecs = imlui::tokenSpecs(glowFields);

// The schema: the skin's name, the specs and the defaults under a theme (per mode, or from its seed, as you like).
const imlui::TokenSchema glowSchema{
    .skin = "glow",
    .specs = glowSpecs,
    .defaults = [](const imlui::Theme& t) {
        GlowLook look;
        if (t.dark) look.glowColor = {0.6f, 0.8f, 1.0f, 1.0f};
        return imlui::readTokenValues<GlowLook>(look, glowFields);
    },
};

// In the design: d.skinTokens = &glowSchema; registerSkin("glow", d, ...) as below.

// In the skin: the theme in effect's values, resolved when it was applied, cached per theme.
const GlowLook& themeGlow() {
    static GlowLook look;
    static std::uint64_t generation = ~std::uint64_t{0};
    if (generation != imlui::themeGeneration()) {
        generation = imlui::themeGeneration();
        look = GlowLook{};
        if (const imlui::SkinTokenValues v = imlui::skinTokenValues(); v.schema == &glowSchema)
            imlui::applyResolved<GlowLook>(look, glowFields, v.values);
    }
    return look;
}
```

- **Names are flat.** A theme's `tokens` are looked up among the shared tokens, then among the design's skin's: a
  skin's token must not take a shared name (registering the design logs an error). Two skins may use the same name;
  a theme reaches the one of its design's skin, and one of another linked skin is reported as that skin's.
- **Colors** are color specs in Lua (hex, a role, `"role/alpha"`, `{r, g, b, a}`), resolved against the theme's final
  scheme when it is applied: the skin gets a `Color`. An enum's choices are its names, in the enum's order.
- **Resolution.** `resolveSkinTokens(theme)` gives the values in the schema's order: `defaults(theme)`, then the
  design's tokens for both modes (`Design::both.tokens`), its mode's (`Design::light`/`dark`), the theme's. For the
  theme in effect, `skinTokenValues()` holds them (made once, by `applyPendingTheme`), so drawing does no lookup;
  `resolveSkinTokens` serves a theme that isn't in effect (a preview, `themeFor`). `defaults` must give one value per
  spec: without it, or with a list of another size, `resolveSkinTokens` gives none (the skin draws with its own
  struct's values, `applyResolved` sets nothing) and `tokensOf` leaves the skin's tokens out, with a warning.
- **Unchecked.** The kit's DeclaredTokens fails a token that changes nothing it draws. A token the skin declares but
  doesn't draw yet, or draws only in a state the kit doesn't reach, says why in `TokenSpec::unchecked`; the kit lists
  it as skipped, with the reason.

### Registering a design

A skin draws the controls; the rest of a look (the default seed, the tokens, the type ramp, the text faces, the icons,
and ImGui's own style for scrollbars, popups, trees and menu bars) is its **design**, an `imlui::Design` (module
`imlui.theme.theme`). Register both under one name with `registerSkin(name, design, factory)`, and
`theme { design = name }` takes all of it; no core code needs to know the name. Set every part: a default `Design`
is neutral, not Material's (its parts are the theme layer's own defaults, the table below). To start from Material's,
copy `imlui::material::design()` (module `imlui.skin.material.design`, in `import imlui.skin.material;`, in a
program that links the Material skin) or take its parts (`material::tokens()`, `material::typeScale()`,
`material::applyImGuiStyle`). `registerSkin(name, factory)` alone draws with the default design's data (the first
skin the program's build chose) for the name (or the one `registerDesign(name, design)` gave it).

```cpp
import std;
import imgui;
import imlui;
import imlui.skin.material;

imlui::Design squareDesign() {
    imlui::Design d;
    d.label = "Square"; // what Lua's designs() lists
    // Seed: a Lua theme with this design and no `seed` starts from it (a theme's `seed` still wins). A color spec.
    d.both.seed = "#00696D";
    // Tokens under a theme, before its `tokens` overrides: what the skin's tokens() and the ImGui style read.
    d.tokens = [](const imlui::Theme&) {
        imlui::SkinTokens k = imlui::material::tokens();
        k.controlRadius = 0.0f;
        k.overlayRadius = 0.0f;
        return k;
    };
    // Type ramp: size, weight and line height of each TextStyle (here: Material's, a little tighter).
    d.typeScale = imlui::material::typeScale();
    d.typeScale[static_cast<std::size_t>(imlui::TextStyle::BodyMedium)].lineHeight = 18.0f;
    // Fonts: the Regular and Medium faces a theme's `fonts` leaves unset (empty: the built-in faces, the default
    // design's; Material's are imlui::material::regularFont and mediumFont, Roboto in the Material skin's files).
    d.fonts.regular = "app:/fonts/Inter-Regular.ttf";
    d.fonts.medium = "app:/fonts/Inter-Medium.ttf";
    // Icons: the icon pack a plain name tries first. SquareSkin keeps Material's controls, which draw Material
    // Icons' names (Skin::iconNames()), so "material". An app's own icons can come from a pack of its own, after the
    // linked ones ("Adding an icon pack"): `icon = "gear"`, or "square:gear".
    d.iconPack = "material";
    imlui::addIconPack({.name = "square",
                        .font = "app:/fonts/MyIcons.ttf",
                        .codepoints = "app:/fonts/MyIcons.codepoints"}); // "name hex" per line, its own names
    // ImGui's own style under the "design" preset: start from Material's, then change it.
    d.imguiStyle = [](const imlui::Theme& t, ImGuiStyle& st) {
        imlui::material::applyImGuiStyle(t, st);
        st.ScrollbarRounding = 0.0f;
    };
    return d;
}

int main(int argc, char** argv) {
    imlui::registerSkin("square", squareDesign(), [] { return std::make_unique<SquareSkin>(); });
    imlui::Engine engine{imlui::defaultConfig(argc, argv)};
    return engine.run();
}
```

| `Design` member | What it does | Empty / default (neutral) | Material's (`material::design()`) |
|---|---|---|---|
| `base`, `label` | the design it was built on (a Lua design's `base`), the name a settings page shows (`designNames()`, Lua's `designs()`) | none (made in C++), the name | none, `"Material"` |
| `both`, `light`, `dark` | `DesignSection`: a seed, color role overrides and raw ImGui colors as color specs (text), and token overrides (`TokenOverride`), for both modes and for each (a Lua design's top-level values and its `modes.light`, `modes.dark`); a theme made from the design (`themeFor(design, dark)`, a Lua theme) starts from them, the mode's over both | none: the `Theme`'s own seed and generated scheme | `both.seed` `#6750A4` (`material::seed`) |
| `mode` | the mode (`DesignMode::Light`, `Dark`, `System`) of a Lua theme with no `dark` | dark | none |
| `shape`, `spacing` | the shape scale and spacing a theme made from the design starts from | the `Theme`'s own | none |
| `tokens(theme)` | the design's `SkinTokens`; `designTokens(theme)` applies the design's and the theme's overrides over them | `SkinTokens{}` | `material::tokens()`, overlay radius `shape.extraLarge` |
| `skinTokens` | the `TokenSchema` of its skin's own tokens ([Declaring tokens for a new skin](#declaring-tokens-for-a-new-skin)), or none | none | `material::tokenSchema()` (`MaterialLook`) |
| `typeScale` | a `TypeScale`: one `TextStyleInfo` (size, `Weight`, line height) per `TextStyle` | `baseTypeScale()`: 16dp Regular | `material::typeScale()` |
| `fonts` | a `FontSet`: resource names of the Regular and Medium faces, fallbacks and named fonts, under the theme's `fonts` key by key (`designFonts(theme)`); the default design's faces are the built-in faces, what an unset or failing face draws with | the built-in faces (the default design's; none: ImGui's own default font) | `imlui:/fonts/Roboto-Regular.ttf`, `Roboto-Medium.ttf` (the skin's files) |
| `iconPack` | the name of the [icon pack](theming.md#icons) a plain icon name tries first; the app's other linked packs follow | none first: the packs in their order | `"material"` (Material Icons) |
| `icons` | icon aliases (`IconAlias`), under the theme's `icons` | none | none |
| `imguiStyle(theme, style)` | maps the theme onto `ImGuiStyle`; `applySchemeStyle` (the scheme, spacing and shape) and `material::applyImGuiStyle` (that plus the tokens) are there to start from | `applySchemeStyle` | `material::applyImGuiStyle` |
| `style` | raw `ImGuiStyle` overrides after `imguiStyle` (every preset), under the theme's `style` | none | none |

The starting values (`both`, `light`, `dark`, `mode`, `shape`, `spacing`) are read when a theme is made from the
design: a Lua `theme { design = name }`, or `themeFor(name, dark)` (`imlui.theme.theme_for`) in C++. A C++ `Theme`
that only sets `design` gets the other parts, not these. A script can build a design on a registered one without
C++, with `registerDesign(name, { base = ..., ... })`: [Designs from Lua](theming.md#designs-from-lua). It is a
`Design` like this one, a copy of its base's with the table's values over it, and its name is an alias of its base's
skin (`registerSkinAlias(name, base)`, `skinOf(name)`; `designNames()` lists the skins and the aliases).

- **Your skin's own colors** come from the theme: the scheme's roles (`widgets::scheme()`), or a palette of your own
  made from `keyColor(theme())` (the seed, or a `primary` override), as Fluent's brand ramp is. Keep it in the skin's
  module and cache it per `themeGeneration()`, as `fluent::Look` does.
- **The fonts and the icon font** are read from the app's resources (`app:/...`), like a theme's `fonts`. The icon
  font is loaded the first time the design is applied.
- **A design takes effect with the next theme applied**, between frames; registering the design of the theme in effect
  applies that theme again. Main thread only.
- **imlui's `"material"` and `"fluent"`** are registered the same way, `registerSkin("material",
  material::design(), ...)` and `registerSkin("fluent", fluent::design(), ...)`, at static initialization: their data
  is all under `src/imlui/skin/material/` (`material::design()` in `imlui.skin.material.design`) and
  `src/imlui/skin/fluent/` (`fluent::design()` in `imlui.skin.fluent.design`), and `design_isolation_test` keeps it
  there, with their controls (Material's `md::` widgets, Fluent's `fluent::` functions). Read either as the full
  example.

### Element chrome

Some elements draw their own background or rules around the controls. They ask the skin for it, so a skin restyles
them too; the Material defaults are what those elements always drew:

| Hook | Element | Material |
|---|---|---|
| `applicationBackground()` | `ApplicationWindow` without `color` | `nullopt`: the ImGui style's `WindowBg` |
| `windowChrome()` (`Skin::WindowChrome`: `background`, `titleBar`, `titleBarActive`, `border`, `borderSize`) | `Window` | `surfaceContainerLow`, `surfaceContainer`, `surfaceContainerHigh`, `outlineVariant`, 1dp |
| `windowShadow()` | a floating `Window`, from inside it right after its Begin | none (Fluent: `shadow28`) |
| `scrollViewRounding()` | `ScrollView` without `rounding` | `shape.medium` |
| `navigationBarColor()` | `NavigationBar` without `color`, a `NavigationSuite`'s bar layout | `surfaceContainer` |
| `navigationRailColor()` | `NavigationRail` without `color`, a `NavigationSuite`'s rail and drawer layouts | `surface` |
| `topAppBarChrome(variant)` (`Skin::TopAppBarChrome`: `rowHeight`, `height`, `background`, `scrolledBackground`, `title`) | `TopAppBar` | 64dp row; 64, 112 or 152dp; the current surface; `surfaceContainer` while content scrolls under it; `onSurface` |
| `titleBarChrome()` (`Skin::TitleBarChrome`: `height`, `padding`, `button`: a caption button's size, a height of 0 for the bar's, `buttonGap`, `buttonInset`) and `captionButton(id, kind, size, active)` (draws one caption button, a `CaptionButton`, at the cursor; returns whether it was clicked; `active`: the window has the focus) | `TitleBar` | 48dp, 16dp, standard icon buttons (48dp) 4dp from the end; Fluent: 32dp, 46dp x the bar's height, Windows 11's glyphs |
| `separatorTextColor()` | `Divider` with text | `onSurfaceVariant` |
| `linkColor()` | `Link` | `nullopt`: the ImGui style's `TextLink` |
| `snackbarTiming()` (`Skin::SnackbarTiming`: `enterSeconds`, `exitSeconds`) | `Snackbar`: how long its `t` takes to reach 1 after it shows and 0 once it goes | 0.18 s and 0.15 s (Fluent: 0.4 s each, v9's toast fade) |
| `dialogActionsChrome()` (`Skin::DialogActionsChrome`: `gap`, `spacing`, `divider`, `dividerSize`, `border`) | a `Dialog`'s `actions` row: from the content to the row, and between two actions; the dividers across the dialog between content that scrolls and the title (while scrolled down) and the actions (while there is more below), `dividerSize` thick (0: none); how far inside the dialog's left and right edges that scrolling region stays (`border`: a border the skin draws there, which its scrollbar mustn't cover) | 24dp and 8dp, 1dp `outlineVariant` dividers, `border` 0 (Fluent: 8dp and 8dp, v9's DIALOG_GAP; no dividers; the terminal's: a column) |

Sizes are pixels (dp-scaled), like the size functions'. An element's own `color` prop still wins. Elements drawn
by ImGui itself (`TreeNode`, `MenuBar`, `ImGuiDemo`, scrollbars) take the ImGui style, which the theme maps per
design.

### Adding a design

imlui ships two designs, `"material"` and `"fluent"`, both add-on skins linked by the apps that choose them
([Designs](theming.md#designs)). A third is added from outside the library: a `Design` (data) and a `Skin`
subclass (drawing), registered together under one name, by the app's code or, packaged as an add-on, by the build
(step 5). The worked example is the **test skin
`"flat"`**, `tests/example_skin/flat_skin.cppm` (module `example.flat_skin`, about 400 lines with its comments): it
exists to check that a design can be added through the public API alone. It imports only `std`, `imgui`, `imlui`
and `imlui.skin.material` (it derives from `MaterialSkin`), it is declared as an add-on skin of the tests
(`imlui_skin(flat DIR example_skin ...)` in `tests/CMakeLists.txt`, target `imlui_skin_flat`) that links only `imlui`
and `imlui::skin_material`, and only the tests link it; it is not a design imlui ships. The walk-through below follows it.

**What you provide, and what stays Material's** (the example derives from `MaterialSkin`):

| Part | You provide | Left out |
|---|---|---|
| The name | `registerSkin(name, design, factory)`, before `engine.run()` | none: a name is required |
| `Design` fields | the ones that differ (start from a default `Design`) | Material's, per field ([table above](#registering-a-design)) |
| Skin virtuals | the controls drawn differently, each draw function with its size function | `MaterialSkin`'s: Material's control, drawn with your design's tokens |
| Element chrome | the hooks whose look differs ([Element chrome](#element-chrome)) | Material's chrome |
| Colors | from the scheme's roles (`widgets::scheme()`) and `keyColor(theme())` | the Material scheme made from the seed |

A design with only a `Design` and no overrides already looks different: every Material control reads its tokens
(corners, heights, paddings, icon size, density), the type ramp, the fonts and the icons.

**1. The `Design`, field by field** (`flatDesign()`):

- `seed`: `#E8590C`. A Lua theme with `design = "flat"` and no `seed` starts from it; the Material scheme the
  fallback controls draw with is generated from it, and the skin's one accent is `keyColor(theme())` (the seed, or the
  theme's `primary` override), so `theme { design = "flat", seed = "#006A6A" }` recolors the accent.
- `tokens(theme)`: `material::tokens()` with `controlRadius` and `overlayRadius` 0 (square), `strokeWidth` 1, `iconSize`
  16 and `density` 0.875 (compact). `Skin::tokens()`'s default (`MaterialSkin` keeps it) returns them with the theme's
  `tokens` overrides applied, so a radio button or a text field, which "flat" doesn't draw, is square and compact too.
- `typeScale`: `material::typeScale()` with Body Medium and Label Large at 13dp and Label Large in Regular. Index it by
  `TextStyle` (`d.typeScale[static_cast<std::size_t>(TextStyle::BodyMedium)]`).
- `regularFont`, `mediumFont`: resource names of the faces; the example uses Selawik (`imlui:/fonts/...`), which the
  Fluent skin carries, so it is there only in a program that links Fluent (the tests link every skin); a design of
  your own names files it carries itself (`app:/fonts/...`, or its own manifest, step 5). A face that covers few
  languages or symbols can have companions, fonts of what it lacks at the same weight:
  `setFaceCompanions(face, { {font}, ... })` (`imlui.theme.font_library`) where the skin is registered, as the Fluent
  skin does for Selawik. One may also draw a range of characters in the face's place (`replacesFrom`, `replacesTo`), as
  Material's arrows do in Roboto's.
- `iconPack`: `"material"`: the controls "flat" doesn't draw are Material's, which draw Material Icons' names. A plain
  icon name is looked up in it first, then in the program's other packs. A skin whose controls draw another pack's
  names names that pack (one imlui ships or its own, [Adding an icon pack](#adding-an-icon-pack)) and lists the names
  it draws by overriding `Skin::iconNames()`, as `FluentSkin` does. The skin test kit checks that the pack has
  every listed name and that the skin's controls draw no other.
- `imguiStyle(theme, style)`: `material::applyImGuiStyle(t, st)`, then every rounding 0 and 1px window, popup and frame
  borders, so scrollbars, popups and trees match.

**2. The `Skin` subclass** (`FlatSkin`). Override first what the eye meets most: `button`, `checkbox`,
`switchToggle`, then the containers (`beginCard`) and overlays (`tooltip`), then `divider` and the chrome hooks
(`scrollViewRounding`). The rest of the virtuals keep `MaterialSkin`'s control. Rules the example follows:

- **Size and draw agree.** Each draw function calls its own size function and submits one item of exactly that size
  (`widgets::navButton(label, size)`, which also takes part in keyboard navigation). `dividerSize` changes because
  `divider` draws a taller band. A layout measures before it draws; when they disagree, the next control overlaps or
  leaves a gap. `layout::itemWidth(size.x, natural)` resolves a width (`> 0` fixed, 0 natural, -1 fill).
- **Reuse the base class where only the paint differs.** `FlatSkin::beginCard` calls `MaterialSkin::beginCard` with the
  outlined variant, its own fill and `tokens().overlayRadius`: Material's child window, size, card stack and
  `endCard()` are kept, so `endCard` and `cardSize` need no override.
- **Token scopes.** `MaterialSkin` pushes `tokens()` around its own forwards (`md::pushTokens`), so a Material
  control reads your tokens. An override that draws itself has nothing pushed: read `tokens()` (the skin's), not
  `md::controlHeight()` and the like, which would read `material::tokens()` there. The example converts them once per
  call (`metrics()`: `dp(controlHeight * density)`, whole-pixel strokes).
- **Nested controls.** The Material composites (snackbar, spin box, dropdown, color field) draw their inner controls
  through the skin. Overriding `iconButton`, `menuItem`, `beginAnchoredMenu`/`endAnchoredMenu` or `textField`
  restyles them inside those composites too; "flat" overrides none, so they are Material's with the flat tokens.
- **Light and dark.** Take every color from the scheme's roles (`surface`, `onSurface`, `outline`,
  `onSurfaceVariant`, `inverseSurface`, ...) and the disabled colors (`widgets::disabledContent()`,
  `widgets::disabledContainer()`), never a literal: they follow `dark`, the seed and `colors` overrides. A color of your
  own (the accent) is derived from the theme (`keyColor`), and its contrast color is chosen from it.
- **DPI.** Tokens and constants are dp: convert with `dp()` when drawing and measuring, round strokes to whole pixels
  (`std::max(1.0f, std::round(dp(w)))`), place marks on whole pixels. `draw::drawIcon` takes its size in dp.
- **State lives in ImGui, not in members.** One instance draws every control through `const` functions; "flat" has
  no motion, a skin that animates keys `motion::animate`/`motion::tween` by the item's ID.

**3. Register and select it.** One call before the engine runs (the example's `registerFlatSkin()`):

```cpp
imlui::registerSkin("flat", flatDesign(), [] { return std::make_unique<FlatSkin>(); });
```

```lua
theme { design = "flat", dark = false }
theme { design = "flat", tokens = { gap = 6 } } -- a theme's own values still win over the design's
```

`hasSkin("flat")` and `skinNames()` then list it; the design switches with the theme, between frames.

**4. Test it.** `tests/example_skin_test.cpp` shows the checks a design needs: it is registered and selected from
Lua; each `Design` field takes effect (seed, tokens with overrides, type ramp, fonts, icon names and code points, the
ImGui style) and goes again under Material; each overridden control's drawn item is its measured size, in light and
dark, with and without a label; a control it doesn't override has `MaterialSkin`'s size; a click toggles; sizes
scale with the zoom; and switching material -> flat -> fluent -> flat repeatedly keeps the same layouts and leaves
the memory counts (`memoryCounters`) where the warm-up left them. Run the skin test kit on it as well: one line of
CMake, `imlui_add_skin_tests(<program> SKINS flat ...)` ([Run your skin through the skin test kit](#skins)), runs each
control's footprint, balanced stacks, the states, light and dark, the token presets, DPI scales, the chrome queries,
its icon pack's coverage, its type ramp, text contrast, visible focus, bounds and skin switching on it. imlui's tests run
it on "flat" with Material and Fluent (`imlui_add_skin_tests(imlui_skin_tests SKINS material fluent flat)` in
`tests/CMakeLists.txt`); "flat" declares the entry the build lists, `example::linkedSkin` (step 5), so the program
registers it. The contrast check is why "flat" picks its text on the accent, black or white, by WCAG 2's relative
luminance (white on its orange seed is 3.6:1, black 5.9:1), and why its Text button draws its label in the scheme's
`primary`, the seed's tone that reads on the surface in light and dark, rather than in the seed.

**5. Ship it as an add-on skin** (optional). Registered by the app's code as in step 3, the design is part of that
app. To offer it to several apps as Material and Fluent are offered, chosen in their CMake and carrying its own fonts
only into the apps that choose it, give it a folder of its own and one line of CMake, the way
`src/imlui/skin/material/CMakeLists.txt` (`imlui_skin(material ICONS material)`) does
([Add-on skins](architecture.md#add-on-skins)). The folder holds the skin's modules (`*.cppm`), a module that declares
its entry, an `imlui::LinkedSkin`, and optionally its implementation units (`*.cpp`) and its files (`resources.lua`):

```cpp
// skins/flat/linked.cppm: what a program that links the skin lists (imlui.skin.linked)
export module flat.skin;

import std;
import imlui;

export namespace flat {
void addSkin();                                     // registerSkin("flat", flatDesign(), makeFlatSkin)
std::vector<imlui::ResourcePackage> packages();     // imlui::embedded::imlui_skin_flat::packages()
void mount(imlui::Resources& resources);            // imlui::embedded::imlui_skin_flat::mount(resources)
inline constexpr imlui::LinkedSkin linkedSkin{.name = "flat", .add = &addSkin, .packages = &packages,
                                              .mount = &mount};
} // namespace flat
```

```cmake
# Every *.cppm in skins/flat/ (the modules), its *.cpp (linked.cpp: the definitions, importing the generated
# imlui.embedded.imlui_skin_flat) and skins/flat/resources.lua (its fonts). BASE: the skin it derives from (linked,
# and its feature looks inherited). ICONS: the icon pack its design names (Design::iconPack), linked with the skin.
imlui_skin(flat DIR skins/flat ICONS material BASE material)

imlui_add_app(my_app main.cpp BACKENDS gui SKINS flat fluent) # flat first: the app's default design
imlui_add_ui_tests(my_app_uitests APP my_app) # its UI tests draw with the same skins
```

`imlui_skin(<name>)` makes the targets `imlui_skin_<name>_core` (the modules) and `imlui_skin_<name>` (what a program
that chooses it links: the `.cpp` files and the files, embedded as `imlui.embedded.imlui_skin_<name>` or packed into
`imlui_skin_<name>.pak`), and declares the skin with the defaults `MODULE <name>.skin` and `ENTRY ::<name>::linkedSkin`
(an app's skin: the module `flat.skin`, the entry `flat::linkedSkin`; imlui's own skins are `imlui.skin.<name>.linked`
and `imlui::<name>::linkedSkin`). Each can be named instead: `TARGET`, `MODULE`, `ENTRY` (an entry in another
namespace: `MODULE example.flat_skin.linked ENTRY example::flatSkin`), `RESOURCES` (another manifest) and `BASE_DIR`
(the folder the module file set is relative to; default the skin's folder). A skin with neither `.cpp` files nor
`resources.lua` is one target, with `packages` and `mount` left null in its entry (the package test's
`tests/package/consumer/src/skin/plain.cppm`, a `MaterialSkin` under another name, is one).

`imlui_skin` is the convenient form of the lower-level declaration, `imlui_add_skin(<name> TARGET <target> MODULE
<module> ENTRY <expression> [ICONS <pack>] [BASE <skin>])`, which it calls once its targets exist. Use `imlui_add_skin` directly for a
skin you build some other way (your own targets and `imlui_add_resources`, a prebuilt library): it only tells the
build which target a program that chooses `<name>` links and which entry its generated list names.

#### BASE skins

`BASE <skin>` names the skin yours builds on (declared before it: `BASE material` for a `MaterialSkin` subclass).
It does two things: your skin's modules link the base's target (as `LINKS imlui::skin_material` did, which still
works for the files but declares no base), and the build records the chain, so a feature's look falls back along it:
a program that has your skin and a feature links the feature's look for your skin if there is one, else your base's,
else its base's, and the looks registry draws with the first it finds (then the feature's neutral look;
[Feature looks](#feature-looks)). The skin test kit's `FeatureLooks` check notes which one each skin got: `flat
charts: inherited (from material)`. A skin registered from C++ only (no `imlui_skin`) declares its base with
`registerSkinBase("brutal", "material")`.

**A skin that links another** (`BASE material`, `LINKS imlui::skin_material`, or any target that reaches a declared
skin's) gets that skin's files with it: the build finds the declared skins a chosen skin's target links (through the targets those link,
as they are when the program chooses its skins) and lists them in the program's `linkedBaseSkins()`. Their packages
and mounts come with the program (`defaultConfig()`, the test harnesses, a packed build's and an APK's `.pak`
archives), so a `MaterialSkin` subclass draws with Roboto even when the program doesn't choose `material`; their
designs aren't registered, so `material` isn't a design such a program offers. Link the base skin when you declare
yours (`BASE`), not later with `target_link_libraries`, so the program sees it.

The build then generates the app's list of linked skins with `flat::linkedSkin` in it, the registry registers
"flat" before `main()` (`add` is called during static initialization: build the design from constants and
function-local statics, as `flatDesign()` does), `defaultConfig()` mounts its packages, and `designs()` lists it. An
app that doesn't name it links none of its code or files; listed first, it is the app's default design. A skin
declared without `ICONS`, chosen alone (`SKINS flat`) and with no `ICONS` of the app's, would leave the program with
no icon pack, so every control icon would draw as a placeholder: the configure stops with an error instead
(`the skins chosen (flat) name no icon pack and ICONS adds none ...`). Give the skin `ICONS`, or the app `ICONS`. In a
packed build (`IMLUI_PACK_RESOURCES=ON`) the skin's files go to `imlui_skin_flat.pak` next to the executables, which
`defaultConfig()` mounts only in the programs that link the skin, so a program built without it doesn't see its files
even when another program's build put them in the same folder.

**Pitfalls.**

- A size function that ignores an argument the draw function uses (an icon, a fixed height, `##` hidden label
  parts: measure `widgets::visibleLabel(label)`) makes the two disagree for some calls only.
- A `begin...`/`end...` pair half overridden, or an early return between ImGui pushes and pops, unbalances ImGui's
  stacks; ImGui asserts at the end of the frame.
- The theme layer can't ask a skin: raw ImGui follows the *design's* tokens, not an override of `tokens()`. Put the
  metrics in `Design::tokens`, as "flat" does.
- An icon name the skin draws but its pack lacks draws with the next pack, or the missing-icon placeholder. List
  every name the skin draws in `iconNames()` (a control `MaterialSkin` draws draws Material Icons' names: override
  it, or pass your names where a helper takes them, as `FluentSkin` does for the sort arrows and the reveal
  toggle); the skin test kit checks both.
- A face the app's resources don't carry is logged (`theme.fonts.regular: ...`) and a built-in face is drawn
  instead; an icon font that can't be loaded is logged and its names draw with the other packs. Run the design once
  and read the log.
- Registering under `"material"` or `"fluent"` replaces the built-in; pick a name of your own.

### Adding an icon pack

An icon pack is an icon font with its codepoints; its names are its own (see [Icons](theming.md#icons)). imlui ships `material` and `fluent` (`src/imlui/icons/`); a pack of your own is described by an `IconPack`
(module `imlui.theme.icon_pack`, in `import imlui;`):

| `IconPack` member | What it is |
|---|---|
| `name` | what names it: `Design::iconPack`, a qualified icon name (`"mine:home"`), `iconPacks()` |
| `font`, `codepoints` | resource names of the icon font and of its name -> codepoint table (`name hex` per line, as Material Icons ships it). |
| `sizes` | the design sizes the font has each icon at, as `_<size>` suffixes of the codepoints' names (`dismiss_20`); empty: none |
| `centerInk` | center a glyph on its ink box (true, the default: an icon font made for UI) or on its line box (Material Icons) |

There are two ways to add one:

- **At run time**, for one app: `imlui::addIconPack(pack)` before the engine runs, the files in the app's resources
  (`app:/icons/...`). It comes after the linked packs, and a design names it with `Design::iconPack`.
  `imlui::removeIconPack(name)` takes it back (a test cleans up with it).
- **As an add-on**, chosen in an app's CMake and carried only into the apps that link it, as imlui's packs are: a
  target with the font, the codepoints and the license in a manifest of their own, and a module whose entry is an
  `imlui::LinkedIconPack` (`imlui.theme.linked_icons`). One line builds and declares it from its folder,
  `imlui_icon_pack(<name> [DIR <dir>])`, as `src/imlui/icons/fluent/` (`imlui_icon_pack(fluent)`) is the worked
  example:

```cpp
// mine_linked.cppm: what a program that links the pack lists (imlui.theme.linked_icons), under names of the app's own
// rather than the defaults (mine.icons, ::mine::linkedIconPack)
export module example.icons.mine.linked;

import std;
import imlui;

export namespace example {
imlui::IconPack minePack();                         // {.name = "mine", .font = "imlui:/fonts/Mine.ttf", ...}
std::vector<imlui::ResourcePackage> minePackages(); // imlui::embedded::imlui_icons_mine::packages()
void mountMine(imlui::Resources& resources);        // imlui::embedded::imlui_icons_mine::mount(resources)
inline constexpr imlui::LinkedIconPack mineIcons{.name = "mine", .pack = &minePack, .packages = &minePackages,
                                                 .mount = &mountMine};
} // namespace example
```

```cmake
# icons/mine/: mine_linked.cppm (the module), mine_linked.cpp (the definitions, importing
# imlui.embedded.imlui_icons_mine) and resources.lua (the font, codepoints, license).
imlui_icon_pack(mine DIR icons/mine MODULE example.icons.mine.linked ENTRY example::mineIcons)

imlui_add_app(my_app main.cpp BACKENDS gui SKINS fluent ICONS mine) # Fluent's pack, then this one
```

Its defaults are the target `imlui_icons_<name>`, the module `<name>.icons` and the entry `::<name>::linkedIconPack`
(imlui's own packs: `imlui.icons.<name>.linked` and `imlui::<name>_icons::linkedIconPack`); the files are embedded as
`imlui.embedded.imlui_icons_<name>`. A pack built some other way is declared with the lower-level
`imlui_add_icon_pack(<name> TARGET <target> MODULE <module> ENTRY <expression>)`, which `imlui_icon_pack` calls.

The build adds the pack to the app's generated list of linked packs (`linkedIconPacks()`, in the order the program names
them: its skins' packs in the skins' order, then its `ICONS`), `defaultConfig()` mounts its files, and `iconPacks()`
lists it. In a packed build (`IMLUI_PACK_RESOURCES=ON`) its archive `imlui_icons_<name>.pak` is mounted only by the
programs that link the pack. A skin that draws with the pack names it in its `imlui_skin(... ICONS mine)`, so choosing
the skin links it, and in its `Design::iconPack`; its controls draw the pack's names and its `iconNames()` lists them,
which the skin test kit checks for every skin it runs.

### Adding a feature

A **feature** is a larger part that a program links only when its build names it (`FEATURES <name>`, see [Optional
features](getting-started.md#optional-features)): its C++ code, its platform libraries, its Lua part and its editor
definitions. imlui's `notifications` (`src/imlui/features/notifications/`) is the worked example. A feature is an
add-on folder like a skin's, with one line of CMake:

```cmake
# features/sensors/CMakeLists.txt: every *.cppm here is a module of the feature, every *.cpp a unit of the program's
# side (linked.cpp), resources.lua its files. DESCRIPTION: what it gives, one line (the configure's list of features,
# the "no feature" error, the editor); DEPENDS: features it imports (linked with it); NAMES: its Lua functions (the
# "isn't linked" errors and the editor's hints elsewhere); CONTROLS: it has elements.
imlui_feature(sensors DESCRIPTION "readSensor, onSensor: the device's sensors" DEPENDS notifications
              NAMES readSensor onSensor)
target_sources(imlui_feature_sensors_core PRIVATE platform/${platform}.cpp) # platform code, if any
target_link_libraries(imlui_feature_sensors_core PRIVATE some_os_library)
# A runtime permission of its own (the manifest lines PERMISSIONS sensors adds; FEATURES sensors is then required),
# and its Java side on Android (in the APK only with the feature; CLASS implements org.imlui.ImluiActivity.Feature).
imlui_feature_permission(sensors sensors MANIFEST [[<uses-permission android:name="android.permission.BODY_SENSORS" />]])
imlui_feature_android(sensors JAVA android/java CLASS org.example.sensors.SensorsFeature)

imlui_add_app(my_app main.cpp BACKENDS gui SKINS material FEATURES sensors) # links notifications too
```

Its defaults are the targets `imlui_feature_<name>_core` (the modules) and `imlui_feature_<name>` (what a program
links; a feature with no `*.cpp` and no files, like `markdown`, has the second alone, holding the modules), the entry module `<name>.feature` and the entry `::<name>::linkedFeature` (imlui's own:
`imlui.features.<name>.linked`, `imlui::<name>::linkedFeature`); `MODULE` and `ENTRY` name others, and
`imlui_add_feature(<name> TARGET <target> MODULE <module> ENTRY <expression> [DEPENDS ...] [NAMES ...] [CONTROLS] [BACKEND [SKIN <skin>]] [ONLY_IN <backend>...])` declares one
built some other way. `ONLY_IN gui` says the feature does something only in those backends: a program shown in none of
them that links it, named or through a feature that `DEPENDS` on it, is a configure error (imlui's `twemoji`, a font a
terminal doesn't draw with). Its values must be backends declared before it, and a `BACKEND` takes none. The files are
embedded as `imlui.embedded.imlui_feature_<name>` (or packed into `imlui_feature_<name>.pak`).

A feature declared with `BACKEND` is what an app is shown in: its entry is a `platform::Backend`,
`::<name>::linkedBackend`, instead ([Backends](architecture.md#backends)). Programs name it in `BACKENDS`, not in
`FEATURES`. `SKIN <skin>` names the skin made for it: an app that has the backend without that skin gets a warning.

**The entry** is an `imlui::LinkedFeature` (module `imlui.features.linked`, in `import imlui;`): what the core calls,
and only through it. Every member but `name` may be left null or empty (list them all: imlui's warning flags want
every field of a designated initializer):

| `LinkedFeature` member | Called |
|---|---|
| `name` | the name `features()` lists and `FEATURES` names |
| `permissions` | its runtime permissions, `span<const FeaturePermission>`: `{name, android, androidSince, windowsConsentStore, windowsSettingsUri}`, which `permission()` and `requestPermission()` take after the core's names |
| `functions() -> span<const FeatureFunction>` | once per Lua state: each `{name, fn}` (a `lua::CFunction`) becomes `imlui.native.<name>`, wrapped so a C++ exception is a Lua error |
| `newState()` | when a Lua state starts (a run, a reload): clear what a test injected |
| `shutdown()` | when the Engine stops |
| `foreground(there)` | when the app came back to the foreground (`true`) or went to the background |
| `appIcon(png)` | when the window's icon is known (empty: none) |
| `permissionBlocked(name) -> bool` | from `permission(name)` on the desktop: the feature knows the OS blocks it |
| `packages()`, `mount(resources)` | with the library's own files: `imlui::embedded::imlui_feature_<name>::packages()` and `mount(resources)` |
| `luaPart` | not called: whether its files hold a Lua part (default true); false: none is looked for (imlui's `twemoji`) |
| `emojiFont` | not called: a color emoji font in its files (a full resource name), which every text face draws emoji from before the system's; the features' come first in their order (`setEmojiFonts()`). imlui's `twemoji` is one: `.emojiFont = "imlui:/fonts/Twemoji.Mozilla.ttf"` |

```cpp
// features/sensors/sensors_feature.cppm (module sensors.feature)
export module sensors.feature;

import std;
import lua;
import imlui;

export namespace sensors {
std::span<const imlui::FeatureFunction> luaFunctions(); // { {"readSensor", &readSensorFn}, ... }
std::vector<imlui::ResourcePackage> packages();         // in linked.cpp, importing imlui.embedded.imlui_feature_sensors
void mount(imlui::Resources& resources);
inline constexpr imlui::LinkedFeature linkedFeature{
    .name = "sensors", .permissions = {}, .functions = &luaFunctions, .newState = nullptr, .shutdown = nullptr,
    .appIcon = nullptr, .permissionBlocked = nullptr, .packages = &packages, .mount = &mount};
} // namespace sensors
```

**The Lua part** is `resources/imlui/_features/<name>.lua` (`resources.lua`: `{ prefix = "imlui", base =
"resources", include = "**" }`). `imlui.lua` runs it after the DSL's parts, with `(ui, dsl)`: it defines the feature's
`ui.*` functions over `ui.native`, and may use the DSL's extension points: `dsl.tickHooks` (functions run at the start
of every frame, e.g. to deliver events) and `dsl.callbackLists` (handler lists, which a reload clears). Its editor
definitions are `resources/definitions/features/<name>.lua` (`---@meta`), which `--lua-defs` writes as
`feature_<name>.lua`. Its `NAMES` give programs of the same build without the feature the "isn't linked" error for
those functions, an app's features as imlui's. A feature that is C++ alone (imlui's `markdown`) has no
`resources.lua` and leaves `packages` and `mount` null: no Lua part runs for it. One whose files hold no part (imlui's
`twemoji`: a font and its license) sets `.luaPart = false`; for any other with files, a missing part is an error when
the app loads.

**An emoji font of your own** is a feature too: a COLR version 0 font and its license in its `resources.lua` (at
`app:/fonts/`, say), the font's name in its entry's `emojiFont`, and `.luaPart = false`. A program that names it draws emoji from it before
Twemoji (when it names both, in its `FEATURES` order) and the system's font, each read only for an emoji the fonts
before it lack. `src/imlui/features/twemoji/` is the whole of one: four short files.

**A core hook.** A feature that changes what a core element does instead of adding one (imlui's `markdown`: a
`Text`'s `format = "markdown"`) sets a hook the core declares, from its `registerTypes`; the core checks the hook and,
without it, reports that the feature isn't linked. A hook is a function pointer in a core module, so the core still
imports no feature.

**The web.** A feature's JavaScript (an Emscripten `addToLibrary` file) is linked only with the feature: on the web its
`CMakeLists.txt` adds it to the `_core` target's interface (`filedialogs`' `web/filedialogs.lib.js`, `video`'s
`web/video.lib.js` and `web/picture.lib.js`), or to that of a part for a backend (below; `camera`'s
`web/camera.lib.js`, to `imlui_feature_camera_backend_gui`):

```cmake
if(EMSCRIPTEN)
    target_link_options(imlui_feature_sensors_core INTERFACE "SHELL:--js-library \"${CMAKE_CURRENT_SOURCE_DIR}/web/sensors.lib.js\"")
endif()
```

**Android.** The Java side (`imlui_feature_android`) is compiled into the APK of an app that links the feature, and
`ImluiActivity` makes one `CLASS` (an `org.imlui.ImluiActivity.Feature`: `name()`, and optionally `onCreate(activity,
savedInstanceState)` and `onNewIntent(activity, intent)`) before SDL starts. The C++ side gets it with
`ImluiActivity.feature("<name>")` through JNI and calls its methods, passing the activity (the notifications'
`ImluiNotifications` and `platform/android.cpp` are the example). Its native methods are found by name: `libmain.so`
exports `Java_org_imlui_*` only, so put them in a class under the `org.imlui` package.

**A part for a backend.** What a feature does with a backend's libraries, or needs in that backend only, goes into a
module of its own, which only a program with that backend links, so the others carry none of it:

```cmake
imlui_feature(sensors NAMES sensorValue)
imlui_feature_backend(sensors gui LINKS ext::sdl3) # backends/gui.cppm
```

```cpp
export module sensors.backends.gui;
...
export namespace sensors::backends::gui {
void use(bool on); // the app is shown in this backend: give the feature what this part has; false: take it back
inline constexpr imlui::FeatureBackendPart linkedPart{.feature = "sensors", .backend = "gui", .use = &use};
}
```

`.functions = &luaFunctions` adds the part's own functions to `imlui.native`, in every program that links the part: the
feature's Lua part finds nil in one that doesn't.

`imlui_feature_backend(<feature> <backend> [SOURCE <file>] [MODULES <file>...] [TARGET ...] [MODULE ...] [ENTRY ...] [LINKS ...])` takes its
names as the example shows (imlui's own: module `imlui.features.<feature>.backends.<backend>`, entry
`imlui::<feature>::backends::<backend>::linkedPart`); `MODULES` are the part's other modules. The part imports the feature's modules, never the other way
round. `use(true)` comes before the app's first Lua state; without it (a terminal, a test harness) the feature does
without the part or in another way, as `filedialogs` does: the system's dialogs in a window (its part for
`gui`), a picker of imlui's own in a terminal (its part for `tui`). `imlui_add_feature_backend(<feature> <backend> TARGET MODULE ENTRY)` declares one built some other way.

**Options.** A choice a program makes inside a feature it links, such as the formats `audio` decodes, is an option:
`imlui_feature_option(<feature> <option> TYPE <type> CHOICES <choice>=<entry>... [MODULE <m>] [NAMESPACE <ns>]
[FUNCTION <f>])` declares it, and the module (`MODULE`, by default `imlui.features.<feature>.<option>` for imlui's own
and `<feature>.<option>` for an app's) declares `std::span<const <type>> <function>()` (by default `linked<Option>`, in
`NAMESPACE`, by default `imlui::<feature>` or `<feature>`). The build defines it for each program that links the
feature, in a unit of that module (`imlui_app/<target>/imlui_<feature>_<option>.cpp`), from the entries of the choices
the program names with `imlui_set_feature_option(<target> <feature> <option> <choice>...)`, every choice without one.
The linker keeps only what those entries reach. `audio` declares its formats this way:

```cmake
imlui_feature_option(audio formats TYPE FormatDecoder
                     CHOICES "wav=wavDecoder()" "ogg=vorbisDecoder()" "mp3=mp3Decoder()" "flac=flacDecoder()")
```

`imlui_add_app`'s `AUDIO_FORMATS wav ogg` and `imlui_set_audio_formats(<target> wav ogg)` are shorthands for
`imlui_set_feature_option(<target> audio formats wav ogg)`. Choosing an option of a feature the program doesn't link
is an error.

**Elements.** A feature with elements registers them in `registerTypes(TypeRegistry&)` (`types.registerType<Plot>("Plot")`),
called for each program's types after the built-ins, and names them in its Lua part (`ui.Plot = ui.element("Plot")`);
the generated `types.lua` describes them only for a program that links it. For the skin test kit it lists its
controls (`controls()`: a `FeatureControl{name, draw, size, outset}` each, drawn from a `FeatureControlArgs{label, icon,
on, width}`) and a sample of each element (`sampleElements`: Lua, `Plot { id = "k_Plot", ... },`) for the page every
registered type is on.

| More `LinkedFeature` members | Called |
|---|---|
| `registerTypes(types)` | with each program's types, after the built-ins |
| `tokens() -> span<const TokenSpec>` | at static initialization: its looks' tokens (`<feature>.<name>`), registered with the theme |
| `controls() -> span<const FeatureControl>` | by the skin test kit |
| `sampleElements` | by the skin test kit's SkinSwitch page |

**The rules.** The core never imports a feature, and a feature imports another only if it `DEPENDS` on it: the test
`FeatureIsolation` reads every source's imports and fails otherwise. Each feature has its own test program,
`imlui_add_feature_tests(<target> FEATURE <name> SOURCES ... [REQUIRE_OWN])`, which links the feature alone; a
feature with `CONTROLS` also runs under every skin through the skin test kit (`REQUIRE_OWN`: each skin must have a
look of its own). See [Development](development.md#testing).

### Feature looks

A feature with controls draws them through its own skin interface, a **look**, never through `Skin`. The charts are
the worked example (`src/imlui/features/charts/`):

| File | Holds |
|---|---|
| `look.cppm` | the interface, `class ChartLook : public imlui::FeatureLook` (`chart`, `chartSize`, `drawOutset`, `tokenDefaults`, `drawsCells`, and `tokens()`: the resolved `ChartTokens`), the options and the token specs |
| `neutral.cppm` | `NeutralChartLook`, the look of a skin that has none (drawn only through `skin()` and the shared tokens: its readout is the skin's tooltip, its colors scheme roles, its bar radius `controlRadius`), `chartLook()`: `lookOf<ChartLook>("charts", neutralChartLook())`, and `chartLookFor(cells)` |
| `looks/material.cppm`, `looks/fluent.cppm`, `looks/terminal.cppm` | `MaterialChartLook`, `FluentChartLook`, `TerminalChartLook`, each with a `LinkedLook` entry `{feature, skin, make}` |

A chart in a terminal's cells has `ChartOptions::cells` set (the Plot's `Frame::characters()`). A look that draws
characters then says so (`drawsCells()`, false by default) and draws with `imlui.skin.terminal.tui` and braille dots
(`imlui.draw.dots`); outside the cells it draws a window's chart (the terminal's draws its base skin's). A Plot in cells
under a skin whose look doesn't draw cells draws with the terminal skin's look (`chartLookFor`), so a Material app shown
in a terminal gets lines too.

```cmake
# features/charts/CMakeLists.txt
imlui_feature(charts CONTROLS)
imlui_feature_look(charts material) # looks/material.cppm: target imlui_feature_charts_look_material
imlui_feature_look(charts fluent)
```

`imlui_feature_look(<feature> <skin> [SOURCE <file>] [TARGET ...] [MODULE ...] [ENTRY ...])` builds the look's module
(default `looks/<skin>.cppm`; imlui's own: module `imlui.features.<feature>.looks.<skin>`, entry
`imlui::<feature>::looks::<skin>::linkedLook`; an app's: `<feature>.looks.<skin>`, `::<feature>::looks::<skin>::linkedLook`)
into a target linking the feature's and the skin's modules, and a program that has the feature and the skin (or a
skin whose `BASE` chain reaches it) links it and lists it in its `linkedLooks()`. A skin this build leaves out is
skipped. `imlui_add_feature_look(<feature> <skin> TARGET MODULE ENTRY)` declares one built some other way.

**An app's skin** restyles a feature by deriving from its base's look, and either declares it in CMake
(`imlui_feature_look(charts brutal SOURCE src/brutal/chart_look.cppm)`, defining `::charts::looks::brutal::linkedLook`)
or registers it from C++, from its skin's `add`:

```cpp
class BrutalChartLook final : public imlui::charts::MaterialChartLook {
    imlui::charts::ChartTokens tokenDefaults(const imlui::Theme&) const override { return {.lineWidth = 4}; }
};
imlui::registerLook("charts", "brutal", [] { return std::make_unique<BrutalChartLook>(); });
```

**The lookup** (`imlui.features.looks`): `resolveLook(feature, skin)` returns the look and where it came from
(`LookSource::Own`, `Inherited` with `from`, or `Neutral`); `activeLook(feature)` for the active skin; a control draws
with `lookOf<L>(feature, neutral)`. Looks are made on first use and live for the program.

**Tokens.** A look's tokens are the feature's (`LinkedFeature::tokens`), declared with `TokenField`s over the
feature's token struct as a skin's are; each look gives its defaults (`tokenDefaults(theme)`) and reads the resolved
values with `resolveFeatureTokens(specs, defaults, theme)`. See [A feature's tokens](theming.md#a-features-tokens).
A neutral look takes no tokens of its own: it reads the shared ones (`designTokens(theme())` or `skin().tokens()`),
including the selection, hover and pressed fills (`selectedFill`, `selectedContent`, `hoverFill`, `pressedFill`),
which are the scheme's unless the design sets them, so a skin written from scratch gets them from its colors.

**A button's face without its item.** A neutral look whose cells must look like the skin's buttons but aren't each an
item (the calendar's days: one Tab stop, moved through with the arrow keys) draws them with
`Skin::buttonFace(drawList, a, b, {variant, hovered, pressed, focused, disabled, radius})`, which paints a button of
that variant in that state, hover and press layer and focus ring included, and returns its content color; the caller
keeps the item (`InvisibleButton`, a grid's keys). The default draws it from the scheme and the shared tokens (Filled
in `primary`, Tonal in `selectedFill`, Outlined in a `primary` stroke, Text bare, hover `hoverFill`, pressed `pressedFill`, the skin's
`focusRing()`): a skin whose buttons look otherwise overrides it, and every neutral look follows. A neutral look takes
icons only by name from the skin's list (`iconNames()`), never a pack's: the calendar's fields use the first of a few
well-known names the pack has (`calendar_today`, `event`, `calendar_ltr`, ...; `schedule`, `clock`, ...; else a
chevron) and are typed in, and with none of them open as a button. imlui's `plain` test skin (`tests/plain_skin/`:
Material's controls, no `BASE`) is what the neutral looks are checked under: the skin test kit, golden images
(`neutral_pickers_test`) and keyboard tests.

**Moving a feature's controls out of `Skin`** (the recipe the charts followed): define the look interface with the
`Skin` functions it replaces; move Material's and Fluent's implementations into `looks/<skin>.cppm` as subclasses;
write the neutral look from `skin()`'s controls and the shared tokens; move the element into the feature
(`registerTypes`), its Lua name into the feature's Lua part and its `NAMES`, and its kit control into `controls()`;
delete the functions from `Skin`, `NullSkin`, `MaterialSkin` and `FluentSkin`. When the skins' drawing is large, a look
can stay a thin adapter instead (the `calendar` and `colorpicker` features): the `md::` and `fluent::` functions stay
in the skin's modules, called only by the look, so a program without the feature drops them at link time. A skin's
token only that look draws names the feature (`TokenSpec::feature`), and the kit checks it where the feature is
linked. The table (`TableLook`:
`chrome`, `headerCell`, `cell`) and the docking (`DockLook`: `chrome`, `tab`, `floatingFrame`) followed it too: what
was `Skin::tableChrome`, `tableHeaderCell`, `tableCell`, `dockChrome`, `dockTab` and `dockFloatingFrame` is now each
feature's look, so a skin that overrode them derives from `MaterialTableLook` / `MaterialDockLook` (or Fluent's) and
registers the look instead. A core element that needs a feature (`Window` docking) reaches it through a hook the core
declares and the feature fills when it registers its types (`imlui.ui.window_docking`).

The feature looks imlui ships:

| Feature | Look | Draws |
|---|---|---|
| `charts` | `charts::ChartLook` | `Plot` |
| `calendar` | `calendar::CalendarLook` (`calendar`, `calendarSize`, `datePopup`, `timePopup`, `pickerChrome`) | `Calendar`; `DatePicker`'s and `TimePicker`'s popups and icons |
| `colorpicker` | `colorpicker::ColorFieldLook` (`colorField`, `colorFieldSize`) | `ColorPicker` |
| `table` | `table::TableLook` (`chrome`, `headerCell`, `cell`; `beginTree`/`endTree`, ImGui's by default) | `Table`, `TreeNode` |
| `docking` | `docking::DockLook` (`chrome`, `tab`, `floatingFrame`, `gaps`) | `DockSpace` and docked `Window`s |
| `keyhints` | `keyhints::KeyHintsLook` (`metrics`, `keysWidth`, `textWidth`, `draw`); `keyhints::KeycapLook` draws keycaps from a `KeycapStyle` (`style()`), the base of the neutral, Material and Fluent looks | `KeyHints` |

## Reading a camera's pictures in your own C++

For what an app wants to know of a [`Camera`](elements.md#camera)'s picture and imlui doesn't tell: the QR code in it, where
a face is, what color something has. An `imlui::camera::FrameListener` (module
`imlui.features.camera.frame_listener`, with `FEATURES camera`) is given the pictures in memory, on a thread of its own,
and Lua says which `Camera`'s they are.

The program finds the module by its `FEATURES camera`. A library of yours that imports it (the app's C++ apart from its
`main.cpp`, for the tests to link too) links the feature itself, or the compiler doesn't find the module, and
`imlui::imlui` as well: a feature's target brings imlui's modules, not its files and `defaultConfig()`. The program still
names the feature:

```cmake
add_library(my_app_native STATIC)
target_sources(my_app_native PUBLIC FILE_SET CXX_MODULES FILES src/meter.cppm)
target_link_libraries(my_app_native PUBLIC imlui::imlui imlui::feature_camera)
```

```cpp
import std;
import imlui;
import imlui.features.camera.frame_listener;
import imlui.embedded.my_app;

// How bright the camera's picture is.
class Meter final : public imlui::ScriptObject {
public:
    static void declare(imlui::TypeBuilder<Meter>& type) {
        type.property("listener", &Meter::listener).property("brightness", &Meter::brightness);
    }
    const imlui::camera::FrameListener& listener() const { return m_listener; }
    double brightness() const { return m_brightness.get(); }

private:
    void look(const imlui::camera::CameraFrame& frame) { // the listener's thread
        const auto sum = std::ranges::fold_left(frame.grey, std::uint64_t{0}, std::plus{});
        m_brightness.set(static_cast<double>(sum) / (255.0 * static_cast<double>(frame.grey.size())));
    }

    imlui::Live<double> m_brightness{*this, "brightness"}; // set by any thread, read by Lua
    // Last, so that it is the first to go: its functions use the members above.
    imlui::camera::FrameListener m_listener{
        {.perSecond = 5,
         .longestSide = 640,
         .frame = [this](const imlui::camera::CameraFrame& frame) { look(frame); }}};
};

int main(int argc, char** argv) {
    imlui::Engine engine{imlui::defaultConfig(argc, argv, imlui::embedded::my_app::packages())};
    engine.registerSingleton("meter", std::make_shared<Meter>());
    return engine.run();
}
```

```lua
return Column {
    Camera { width = "fill", height = 300, frameListener = meter.listener },
    Text { text = function() return ("brightness %.0f%%"):format(meter.brightness * 100) end },
}
```

`tests/camera_host/light_finder.cppm` in imlui's repository is a larger one: it finds the brightest place, and gives it to Lua
as a place in the picture as it is shown.

**`FrameListener::Options`**

| Field | |
|---|---|
| `frame` | Called with each picture, a `CameraFrame`. |
| `perSecond` | The most pictures a second, 10 by default; `imlui::camera::everyFrame` for all of them. |
| `longestSide` | Neither side is longer than this, 0 (as it is) by default. The picture is made smaller by a whole number (a half, a third), each pixel the mean of those it is made of: of 1280 x 720 `640` gives 640 x 360, and `500` 426 x 240. |
| `color` | `false`: grey alone. `true`: `CameraFrame::rgba` as well. |
| `started(width, height)` | Pictures of this size are to come: the camera came on, or its picture has another size (a phone was turned). |
| `stopped()` | The camera went off, or its `Camera` has another listener or none. |

**`CameraFrame`**: `width`, `height`; `grey`, a byte a pixel from 0 (black) to 255, row by row without padding; `rgba`, 4 bytes
a pixel the same way, empty without `color`; `time`, when it came, by `std::chrono::steady_clock`. The picture is upright
however the phone is held, and **as the camera saw it, never mirrored**, so text in it reads right. `shownMirrored` says that
the `Camera` shows it mirrored: what was found at `x` is then at `width - x` on the screen. **The memory is good during the
call alone**: copy what is to stay. **It is the camera's whole picture**: where `zoom` is the camera's own (Android, a
browser that lets a page do it) the picture is zoomed as the camera gives it, and where imlui shows the picture's middle
instead, a listener still gets all of it.

**When it is called**

- **While the camera is on, and only then.** A listener doesn't turn a camera on: the element does, while it is
  [seen](elements.md#camera). An app that wants the pictures shows the `Camera`, as small as it likes.
- **On the listener's own thread**, one call after the other, `started` and `stopped` too. So `frame` may take its time: the
  preview and a recording don't wait for it. The pictures that come meanwhile are left out, except for the newest, which is
  next: never an old one, and at most two in memory.
- **In a browser on the main thread**, between two frames of the UI, as its programs have no threads. The code is the same,
  but there a slow `frame` makes the page stutter: ask for fewer and smaller pictures.
- **Results go to Lua** as from any thread of one's own: a [`Live`](#live-properties) for a value, `handle().post(fn)` for an
  event (`notify` and `emit` are the main thread's). What a function throws is reported like a script error.

**How long it lives**

- Its destructor waits for a call that goes on, and nothing is called after it, `stopped` neither. Any thread may destroy it. So
  don't let a call wait for the thread that destroys the listener, and declare it after what its functions use. Destroyed
  inside a call, that one is the last.
- A `Camera` that is gone, or a script that was reloaded, lets go of the listener, which is `stopped()`, and the next
  `Camera` takes it. A `Camera` left over with the value of a listener that is gone simply gives it nothing.
- **One `Camera` at a time**: of two with the same listener the first has it, until it goes. Two listeners need two
  `Camera`s, which share a camera that shows the same device.

**What it costs**: for each picture the listener is given, one pass over the camera's (grey) or a conversion of it (color); nothing for
those left out. In a browser each is read back from the browser's picture, which holds up the page until it is there: a
`longestSide` of a few hundred there. An app that has no `FrameListener` doesn't link it.

### Reading a QR code

imlui has no decoder and doesn't plan one; the app adds a library of its own and calls it in `frame`. In C++
[ZXing-C++](https://github.com/zxing-cpp/zxing-cpp) (Apache 2.0) reads QR codes and most barcodes; in C
[quirc](https://github.com/dlbeer/quirc) (ISC) is small and reads QR codes alone, and
[ZBar](https://github.com/mchehab/zbar) (LGPL 2.1) both. All of them take what `grey` is, a byte a pixel. With ZXing-C++,
vendored by the app and linked to it (not compiled in imlui's tests):

```cpp
void Scanner::look(const imlui::camera::CameraFrame& frame) {
    const ZXing::ImageView image{frame.grey.data(), frame.width, frame.height, ZXing::ImageFormat::Lum};
    const auto codes = ZXing::ReadBarcodes(image, ZXing::ReaderOptions{}.setFormats(ZXing::BarcodeFormat::QRCode));
    if (!codes.empty()) m_code.set(codes.front().text()); // an imlui::Live<std::string>
}
```

5 to 10 pictures a second are enough, as a code is held still for longer than that. Start with a `longestSide` of 640 to 1000: a decoder needs a few
pixels for each of the code's squares, so a small code far away needs a larger picture. A decoder may take tens of
milliseconds, which the listener's thread has; in a browser it is the page that waits.

## The built-ins as examples

Every built-in element (`Button`, `Column`, `TabBar`, ...) is an `Element` class in its own module in
`src/imlui/ui/elements/`, registered under its Lua name(s) by `registerBuiltinTypes()` (`builtin.cppm`). The class
doc comment lists its props with defaults, the *raw* props it reads from the element table, its signals and its
two-way props. Good places to start:

| Module | Shows |
|---|---|
| `button.cppm` | A plain control: declared props, a default property (`Button { "OK" }`), a signal, raw `width`/`height` through `frame.size()`, the `menu` popup (`frame.attachMenu`). |
| `checkbox.cppm` | A two-way prop: after a user change, the new value, `notify("checked")`, which writes it back and emits `onCheckedChanged`. |
| `row.cppm` | A custom layout with `Frame::Child` handles: last-frame sizes, fill spacers, `justify`, non-visual children. |
| `tab_bar.cppm` | Typed children (`child.as<Tab>()`), rendering only one child's content (`frame.renderStack(child.node())`). |
| `text_area.cppm` | A subclass: `TextArea` extends `TextField` with `type.extends<TextField>(&TextField::declareShared)` (all but the single-line members) and one constructor line. |
| `navigation_rail.cppm` | An element-valued prop (`withElementProp("header")`) and a scrolling child region. |
| `modal_navigation_drawer.cppm` | A non-visual overlay, and a two-way prop that also works under a function binding. |
| `timer.cppm` | A [ticking element](#ticking-elements). |

Registering a type under a built-in's name replaces the built-in: the last registration of a name wins.

## Reference

| Module | Contents |
|---|---|
| `imlui.types.lua_convert` | `LuaConvert<T>` and its built-in specializations (an umbrella: `imlui.types.lua_convert_core`, `_containers` and `_structs` are its parts; import it, not them) (scalars, strings, `Color`, `optional`, `vector`, string-keyed maps, `pair`/`tuple`, `variant`/`monostate`); `EnumNames<E>`, `LuaFields<T>` with `field(key, &T::member)`; the `LuaPushable` / `LuaReadable` concepts, `takesLuaFunction<T>()` |
| `imlui.types.lua_function` | `LuaFunction`: a handle to a Lua function (`call(args...)`, `call<R>(args...)`, `expired()`, `push`), expired once its state closes; its `LuaConvert` |
| `imlui.types.progress` | `Progress`: `report(double)`; thread-safe, copyable |
| `imlui.types.future` | `Future<T>` (`status`, `value`, `error`, `cancel`, `onSettled`, `progress`, `onProgress`; `LuaConvert`: pushes a Lua future, reads one back or adopts it), `Promise<T>` (`resolve`, `reject`, `stopToken`, `progress`, `reporter`; thread-safe), `makePromise<T>(owner)`, `FutureStatus` |
| `imlui.types.future_combinators` | `delay(ms)`, `withTimeout(f, ms)`, `race(f1, f2, ...)` / `race(vector)`, `all(vector)`: futures made from futures, on the main thread ([Combinators](#combinators)) |
| `imlui.types.task` | `Task`: `cancel`, `running`, `cancelled` (thread-safe); what `runAsync(work, done[, fail])` returns |
| `imlui.types.script_object` | `ScriptObject`: `notify`, `emit`, `runAsync(work, done[, fail]) -> Task`, `runAsync(work) -> Future<R>`, `handle()` (`ScriptObject::Handle`: `alive()`, `stopToken()`, `post(fn)`, for worker threads), `cancelHandles()`, `scriptReloading()` (virtual, singletons' reload hook), the Lua link (`luaState`, `pushSelf`, `attach`/`relink`/`detach`, `noteConnection`, used by the registry) |
| `imlui.types.list_model` | `ListModel`: rows for Lua (`count`, `pushItem`, `hasKeys`/`key`), the notifications (`rowsInserted`, `rowsRemoved`, `rowsChanged`, `rowsMoved`, `rowsRemapped`, `reset`), `revision`, its Lua value (`pushLua`, `pushShared`, `fromLua`); `LuaConvert` of a model, a pointer to one and a `shared_ptr` |
| `imlui.types.vector_model` | `VectorModel<T>`: a `ListModel` over a `std::vector<T>` (`append`, `insert`, `erase`, `set`, `update`, `move`, `sort`, `replace`, `clear`, ...), optional keys, `appender()` (`VectorModel<T>::Appender`, thread-safe) |
| `imlui.types.live` | `Live<T>`: a property any thread `set()`s, applied on the main thread at most once per loop iteration (latest wins); `Live<T>::Writer` |
| `imlui.runtime.background` | `runInBackground(work)`: the process-wide worker pool; `shutdownBackground(wait)` (the engine calls it), `backgroundThreadLimit`, `backgroundTaskCount` |
| `imlui.runtime.main_thread` | `post(fn)`: hand work to the main thread from any thread; `runPosted`, `clearPosted`, `postedCount`, `setPostWakeHandler` (used by the engine) |
| `imlui.runtime.main_timers` | `addMainTimer(seconds, fn) -> MainTimerId`, `removeMainTimer(id)`: a function run once on the main thread after a delay on the app clock, without Lua (what `delay` uses); `runDueMainTimers`, `secondsUntilMainTimer`, `clearMainTimers`, `mainTimerCount` (used by the engine and tests) |
| `imlui.types.frame` | `Frame`: the render-time context; `Frame::Child`: a child handle |
| `imlui.types.render_host` | `RenderHost`: what a `Frame` reaches of the renderer (`forEachChild`, `ChildRef`, identities, `RenderHost::Types`, the interface the type registry implements); the `Renderer` is the one implementation |
| `imlui.types.element` | `Element`: `render`, `intrinsicSize`, `contentFillsWidth`, `componentComplete`, `destroyed`, `tick` / `setTicking` |
| `imlui.types.type_info` | `TypeInfo`: the type-erased member table a `TypeBuilder` fills in, with the members' Lua types; `RawRead` |
| `imlui.types.type_builder` | `TypeBuilder<T>`: `property` (with an optional default), `signal` (optionally typed: `signal<Args...>(name, argNames)`), `method` (optionally with parameter names), `rawProperty`, `nonVisual`, `defaultProperty`, `fillsWidth` / `fillsWidthWhen`, `extends` |
| `imlui.types.lua_types` | `LuaTypes`: the named types (`claim`, `define`) the Lua definitions declare, and helpers for type expressions (`fromName`, `grouped`, `optional`, `required`, `isIdentifier`, `quoted`) |
| `imlui.types.lua_definitions` | `luaTypeDefinitions(registry)`, `writeLuaDefinitions(registry, dir, prelude)`, `luaPreludeDefinitions`: the LuaLS definitions |
| `imlui.runtime.layout_box` | Layout boxes (`imlui::layout`): `BoxScope`, `boxTo`, `regionBox`, `shrinkToFitBox`, `insetBox`, `pushBox`/`popBox`, `availableWidth`, `claimWidth`: the space a container gives its children |
| `imlui.runtime.layout_cache` | The layout cache (`imlui::layout`): `lastSize`, `assumeWidth`/`assumeHeight`, `recordSize`: last frame's sizes by ImGui ID and convergence (another frame when a layout placed something by a stale size) |
| `imlui.types.overload` | `overload<Args...>(&T::fn)`, `constOverload<Args...>(&T::fn)`: pick one of overloaded members |
| `imlui.types.registry` | `TypeRegistry`: `registerType<T>`, `registerSingleton<T>` (reference or `shared_ptr`; a type with a `LuaConvert`, such as a list model, is that value as a global), `install`, `activate`, `sync`, `typeNames`, `singletonTypes`; it is the `RenderHost::Types` the renderer dispatches every element to |
| `imlui.ui.elements.builtin` | `registerBuiltinTypes(TypeRegistry&)`: every built-in element |
| `imlui.features.camera.frame_listener` | `camera::FrameListener` (`Options`), `camera::CameraFrame`, `camera::everyFrame`: a `Camera`'s pictures for an app's own code ([more](#reading-a-cameras-pictures-in-your-own-c)); not in `import imlui` |
| `imlui.skin` | `Skin` (the Material skin; subclass it for another look), `MaterialSkin` and `FluentSkin` (the built-in `"material"` and `"fluent"`), `skin()` (the active one), `registerSkin(name, factory)` (`SkinFactory`), `registerSkin(name, design, factory)`, `unregisterSkin`, `hasSkin`, `skinNames`, `skinOf`, `designNames`, `registerSkinAlias` ([Skins](#skins)); the built-in designs' data, `material::design()` and `fluent::design()` with their parts; `Design`, `registerDesign`, `designFor`, `designTokens` (`imlui.theme`), `themeFor` (`imlui.theme.theme_for`) ([Registering a design](#registering-a-design)) |

`Engine` forwards `registerType<T>(name)` and both `registerSingleton(name, obj)` overloads to its registry, which
`types()` returns. All of these come with `import imlui;`.

From Lua, `ui.types()` lists the registered element type names, and `require("imlui.types")` is the small native
library the DSL uses (`names()`, `isType(name)`, `attach(element)`, `tick(now)`).

**Limitations**

- Properties are synced, not observed: a setter runs at the element's next render, method call or `as<T>()`,
  not when the Lua value changes.
- Methods are member function pointers. Default arguments aren't seen (pass all arguments, or wrap the
  method).
- A method can't share a name with a property or signal of the same type.
- Singleton handlers don't receive `self`. Element handlers do.
