// BottomSheet: the Material 3 modal bottom sheet, as a typed element (non-visual).
module;

export module imlui.ui.elements.bottom_sheet;

import std;

import imgui;
import lua;
import imlui.lua.node;
import imlui.controls;
import imlui.widgets;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.elements.stack_props;
import imlui.ui.enum_names;

export namespace imlui {

/// A sheet sliding up from the bottom edge over a scrim, above everything, with its children stacked in a scrolling
/// region (Skin::beginBottomSheet). Dragging it down (a finger on it, the mouse on its handle), clicking the scrim or
/// pressing Escape or Back closes it: `open` becomes false, with onOpenChanged. Non-visual.
///
/// Props:   open = false, maxWidth = 640 (dp), padding = 16 (dp), dragHandle = true, align = "start" ("center",
///          "end"; the children's, StackAlign)
/// Raw:     spacing, cull
/// Two-way: open (as ModalNavigationDrawer's: a plain value, a bind(...), or a function binding the sheet hides under
///          until it returned false and then true again; onOpenChanged(self, false) on a close, under one too)
///
/// While it shows, rectOf finds it: the sheet's content region.
class BottomSheet final : public Element, public StackAlign {
public:
    static void declare(TypeBuilder<BottomSheet>& type);

    void render(Frame& frame) override;

    [[nodiscard]] bool open() const;
    void setOpen(bool open);
    [[nodiscard]] float maxWidth() const; ///< dp
    void setMaxWidth(float width);
    [[nodiscard]] float padding() const; ///< dp
    void setPadding(float padding);
    [[nodiscard]] bool dragHandle() const;
    void setDragHandle(bool handle);

    /// True while the sheet is shown or sliding in: `open`, and not closed under a function binding that still
    /// returns true.
    [[nodiscard]] bool shown() const;

private:
    bool m_open = false;
    float m_maxWidth = 640.0f;
    float m_padding = 16.0f;
    bool m_dragHandle = true;
    /// Closed by the user while `open` is a function binding that returned true: hidden until it returns false.
    bool m_closedUnderBinding = false;
};

} // namespace imlui

module :private;

namespace imlui {

void BottomSheet::declare(TypeBuilder<BottomSheet>& type) {
    type.doc("A modal bottom sheet: a sheet sliding up from the bottom edge over a scrim, above the app content, as "
             "tall as its content (up to 72dp below the top of the safe area, then its content scrolls) and at most "
             "`maxWidth` wide, centered. Its children stack in a scrolling region; `spacing` and `align` work as on a "
             "`Column`. Dragging it down (a finger anywhere on it once its content is at the top, the mouse on its "
             "handle), clicking the scrim, Escape or Back closes it. Its content keeps above a phone's navigation bar "
             "and the on-screen keyboard.\n"
             "Non-visual: put it anywhere, e.g. in the `ApplicationWindow`.")
        .property("open", &BottomSheet::open, &BottomSheet::setOpen)
        .doc("Shown while true. **Two-way**: closing writes `false` back to a plain value or a `bind(...)`. A "
             "function binding owns the value: closing hides the sheet until the function has returned `false` "
             "and then `true` again. Either way a close emits `onOpenChanged(self, false)`.")
        .property("maxWidth", &BottomSheet::maxWidth, &BottomSheet::setMaxWidth)
        .doc("The sheet's widest (dp, 640). A narrower window has it edge to edge; a wider one centered.")
        .property("padding", &BottomSheet::padding, &BottomSheet::setPadding)
        .doc("The padding around the content (dp, 16). With the drag handle, the content starts 48dp below the "
             "sheet's top (the handle's strip) or `padding` below the handle, whichever is lower.")
        .property("dragHandle", &BottomSheet::dragHandle, &BottomSheet::setDragHandle)
        .doc("Shows the drag handle at the top (`true`); the mouse drags the sheet by its strip. A finger drags it "
             "with or without one.")
        .nonVisual();
    stackProps(type);
}

void BottomSheet::render(Frame& frame) {
    bool open = shown();
    const BottomSheetOptions options{.maxWidth = m_maxWidth, .padding = m_padding, .dragHandle = m_dragHandle};
    if (skin().beginBottomSheet("##sheet", &open, options)) {
        // Where it shows (the sheet's content region, sliding with it), for rectOf: not laid out, but on screen.
        if (const ImGuiWindow* window = ImGui::GetCurrentWindow(); !window->Hidden)
            frame.recordRect(window->Pos, window->Size);
        frame.renderStack();
        skin().endBottomSheet();
    }
    if (open || !shown()) return; // the widget only ever closes the sheet

    // A function binding owns `open` and returns its own value at every sync, so the close is remembered locally
    // instead: `open` keeps the binding's value, and setOpen(false) ends the hiding (as ModalNavigationDrawer).
    const luaui::Node& node = frame.node();
    const bool function = node.pushRaw("open") == lua::Type::Function;
    lua::pop(node.state());
    if (function) {
        m_closedUnderBinding = true;
        emit("onOpenChanged", false); // nothing is written, but the close is told as a write's would be
    } else {
        m_open = false;
        notify("open"); // a plain value is replaced, a bind() writes through, onOpenChanged(false)
    }
}

bool BottomSheet::open() const { return m_open; }
void BottomSheet::setOpen(bool open) {
    if (!open) m_closedUnderBinding = false;
    m_open = open;
}
float BottomSheet::maxWidth() const { return m_maxWidth; }
void BottomSheet::setMaxWidth(float width) { m_maxWidth = width; }
float BottomSheet::padding() const { return m_padding; }
void BottomSheet::setPadding(float padding) { m_padding = padding; }
bool BottomSheet::dragHandle() const { return m_dragHandle; }
void BottomSheet::setDragHandle(bool handle) { m_dragHandle = handle; }
bool BottomSheet::shown() const { return m_open && !m_closedUnderBinding; }

} // namespace imlui
