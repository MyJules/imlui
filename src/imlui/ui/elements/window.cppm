// Window: a floating ImGui window (movable, resizable, closable), as a typed element.
export module imlui.ui.elements.window;

import std;

import imgui;
import lua;
import imlui.lua.node;
import imlui.runtime.owned_windows;
import imlui.skin;
import imlui.widgets;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.elements.stack_props;
import imlui.log;
import imlui.lua.errors;
import imlui.ui.window_docking;
import imlui.runtime.layout_box;
import imlui.ui.enum_names;

export namespace imlui {

/// A floating ImGui window with Material surface colors that stacks its children. Non-visual.
///
/// Props:   title = "Window", open = true, x = 60, y = 60, width = 0, height = 0, autoResize = unset,
///          titleBar = true, resizable = true, movable = true, align = "start" ("center", "end"; the children's,
///          StackAlign), dock = unset (a DockSpace's name or area: docks the window there; the docking feature's),
///          dockable = true,
///          layoutName = unset (what a saved dock layout names the window by; unset: its title)
/// Raw:     menuBar (a MenuBar), spacing, cull
/// Two-way: open (as BottomSheet's: a plain value, a bind(...), or a function binding the window hides under until it
///          returned false and then true again; onOpenChanged(self, false) on a close, under a function binding too)
///
/// It has a close button when the `open` prop exists (closing writes open = false, emitting onOpenChanged). x, y,
/// width and height (dp) apply when the window first appears; `autoResize` defaults to true when neither width
/// nor height is set. An auto-resized window takes its content's size, at least width x height; a fill inside it
/// is `width` wide (240dp when unset), never the window's current width, so the window shrinks back with its
/// content. A docked window (DockSpace) takes the dock area's size: its content fills it, like a window that isn't
/// auto-resized. Docking into a DockSpace is the docking feature's (imlui.ui.window_docking): without it `dock` is
/// warned about once and does nothing.
class Window final : public Element, public StackAlign {
public:
    /// The width of a fill in an auto-resized window without a `width` (dp).
    static constexpr float defaultFillWidth = 240.0f;

    static void declare(TypeBuilder<Window>& type);

    void render(Frame& frame) override;
    void destroyed() override; ///< forgets its name for saved dock layouts (its WindowDock)

    [[nodiscard]] bool open() const;
    void setOpen(bool open);
    /// True while the window shows: `open`, and not closed under a function binding that still returns true.
    [[nodiscard]] bool shown() const;
    [[nodiscard]] const std::string& title() const;
    void setTitle(std::string title);
    [[nodiscard]] float x() const;
    void setX(float x);
    [[nodiscard]] float y() const;
    void setY(float y);
    [[nodiscard]] float width() const;
    void setWidth(float width);
    [[nodiscard]] float height() const;
    void setHeight(float height);
    /// Unset: true when neither width nor height is set.
    [[nodiscard]] std::optional<bool> autoResize() const;
    void setAutoResize(std::optional<bool> autoResize);
    [[nodiscard]] bool titleBar() const;
    void setTitleBar(bool titleBar);
    [[nodiscard]] bool resizable() const;
    void setResizable(bool resizable);
    [[nodiscard]] bool movable() const;
    void setMovable(bool movable);
    [[nodiscard]] const std::string& dock() const;
    void setDock(std::string dock);
    [[nodiscard]] bool dockable() const;
    void setDockable(bool dockable);
    [[nodiscard]] const std::string& layoutName() const;
    void setLayoutName(std::string layoutName);
    /// What a dock layout names the window by: layoutName, else the title.
    [[nodiscard]] const std::string& layoutKey() const;
    /// Whether the window was docked when it rendered last.
    [[nodiscard]] bool docked() const;

private:
    /// What its WindowDock is told on this frame.
    [[nodiscard]] window_docking::WindowInfo dockInfo() const;

    bool m_open = true;
    /// Closed by the user while `open` is a function binding that returned true: hidden until it returns false.
    bool m_closedUnderBinding = false;
    std::string m_title{"Window"};
    float m_x = 60.0f;
    float m_y = 60.0f;
    float m_width = 0.0f;
    float m_height = 0.0f;
    std::optional<bool> m_autoResize;
    bool m_titleBar = true;
    bool m_resizable = true;
    bool m_movable = true;
    std::string m_dock;
    bool m_dockable = true;
    std::string m_layoutName;
    bool m_docked = false;
    /// Its docking (the docking feature's), made when it first renders with docking on; null without the feature.
    std::unique_ptr<window_docking::WindowDock> m_dockHook;
    bool m_warnedDock = false; ///< a `dock` without the docking feature was logged
    /// The window's name (widgets::scopedWindowName: the title, and an ID from the element's scope), made again only
    /// when the title or the scope (m_nameScope, the ID it hashes) changed: formatting it every frame allocates.
    std::string m_name;
    std::string m_nameTitle;
    ImGuiID m_nameScope = 0;
    ImGuiID m_windowId = 0; ///< m_name's ImGui window ID
};

} // namespace imlui

module :private;

namespace imlui {

void Window::declare(TypeBuilder<Window>& type) {
    type.doc("A floating ImGui window in the design's colors that stacks its children. Non-visual.\n"
             "Each `Window` element is its own ImGui window: it keeps its position and size when the title changes.")
        .property("open", &Window::open, &Window::setOpen)
        .doc("Two-way. `false` hides the window. While the prop is present the window has a close button, which writes "
             "`open = false` to a plain value or a `bind(...)`. A function binding owns the value: closing hides the "
             "window until the function has returned `false` and then `true` again. Either way a close emits "
             "`onOpenChanged(self, false)`.")
        .property("title", &Window::title, &Window::setTitle)
        .doc("The title bar's text, `\"Window\"` by default.")
        .property("x", &Window::x, &Window::setX)
        .doc("The position's x (dp), applied when the window first appears; 60 by default.")
        .property("y", &Window::y, &Window::setY)
        .doc("The position's y (dp), applied when the window first appears; 60 by default.")
        .property("width", &Window::width, &Window::setWidth)
        .doc("The width in dp (a plain number: no fill values), applied when the window first appears if `width` or "
             "`height` is > 0. With `autoResize`, the minimum width; a fill inside is this wide (240dp when unset).")
        .property("height", &Window::height, &Window::setHeight)
        .doc("The height in dp (a plain number), applied when the window first appears if `width` or `height` is > 0. "
             "With `autoResize`, the minimum height.")
        .property("autoResize", &Window::autoResize, &Window::setAutoResize)
        .doc("Fits the window to its content every frame: it grows and shrinks back with it. Unset: `true` when "
             "neither `width` nor `height` is set.")
        .property("titleBar", &Window::titleBar, &Window::setTitleBar)
        .doc("Shows the title bar (`true`).")
        .property("resizable", &Window::resizable, &Window::setResizable)
        .doc("The user can resize the window (`true`).")
        .property("movable", &Window::movable, &Window::setMovable)
        .doc("The user can move the window (`true`).")
        .property("dock", &Window::dock, &Window::setDock)
        .doc("Docks the window into a `DockSpace`: its `name` (the central area) or an area of its `layout`. It docks "
             "when it first renders with the area there, and again when the area's layout is built again (a "
             "`resetLayout()`); in between, the user may undock it. Changing it docks the window anew. A layout "
             "that places the window by its `layoutName` or `title` (a saved one, `DockSpace:loadLayout`) wins over "
             "`dock`. Needs the docking feature (`FEATURES docking`) and `ApplicationWindow { docking = true }`.")
        .property("dockable", &Window::dockable, &Window::setDockable)
        .doc("The user can dock the window, into a `DockSpace` or onto another window (`true`). Needs "
             "`ApplicationWindow { docking = true }`.")
        .property("layoutName", &Window::layoutName, &Window::setLayoutName)
        .doc("What a saved `DockSpace` layout names the window by (in an area's `windows`, `selected`, "
             "`floating`): a stable identity, kept when the title changes. Unset: the `title`. App-wide: two "
             "windows with the same `layoutName` are reported.")
        .rawProperty("menuBar", "Element|false")
        .doc("A `MenuBar { ... }` below the title bar.")
        .nonVisual();
    stackProps(type);
}

void Window::render(Frame& frame) {
    if (!shown()) return;
    if (const ImGuiID scope = ImGui::GetID("win"); m_name.empty() || scope != m_nameScope || m_title != m_nameTitle) {
        // Its ID part is this same GetID("win"); ImGui draws the title (the bar, a dock tab) verbatim, "##" too.
        m_name = widgets::scopedWindowName(widgets::imguiText(m_title), "win");
        m_nameScope = scope;
        m_nameTitle = m_title;
        m_windowId = ImHashStr(m_name.c_str(), 0, 0); // ImGui's window ID: the part after "###"
    }
    const std::string& title = m_name;
    const bool dockingOn = (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_DockingEnable) != 0;
    if (dockingOn && !m_dockHook) m_dockHook = window_docking::make(this);
    if (!m_dockHook && !m_dock.empty() && !m_warnedDock) {
        log::warn("Window \"{}\": `dock` needs the docking feature (FEATURES docking) and ApplicationWindow "
                  "{{ docking = true }}",
                  m_title);
        m_warnedDock = true;
    }
    // A window that left a dock area earlier on this frame (docked elsewhere, made undockable: inside its Begin) may
    // have left a dock root pointing at a deleted node, which finding this one's area (its central node) and its
    // Begin read.
    if (dockingOn) imgui::repairDockRoots();
    // x, y are relative to the app window: with multi-viewports ImGui places windows in screen coordinates, and the
    // main viewport's position is where the app window is (0, 0 without them).
    // A docked window takes its dock area's size: no auto-resize (which ImGui would apply to the area). One docking
    // on this frame sets no position either: ImGui undocks a window whose position is set.
    const ImGuiID dockTo = dockingOn && m_dockHook ? m_dockHook->beforeBegin(dockInfo()) : 0;
    const bool docksNow = dockTo != 0;
    // Docked on this frame: docking now, or in a dock area already (ImGui docked or undocked it in NewFrame, after a
    // drag, before this Begin).
    const ImGuiWindow* imguiWindow = ImGui::FindWindowByID(m_windowId);
    const bool docking = docksNow || (imguiWindow ? imguiWindow->DockNode != nullptr : m_docked);
    if (docking && m_dockHook) m_dockHook->installChrome();
    const ImVec2 origin = ImGui::GetMainViewport()->Pos;
    if (!docksNow)
        ImGui::SetNextWindowPos({origin.x + frame.dp(m_x), origin.y + frame.dp(m_y)}, ImGuiCond_FirstUseEver);
    const bool autoResize = !docking && m_autoResize.value_or(m_width <= 0 && m_height <= 0);
    if (autoResize) {
        // `width` / `height` are the minimum size.
        ImGui::SetNextWindowSizeConstraints({frame.dp(std::max(0.0f, m_width)), frame.dp(std::max(0.0f, m_height))},
                                            {draw::hugeExtent, draw::hugeExtent});
    } else if (m_width > 0 || m_height > 0) {
        ImGui::SetNextWindowSize({frame.dp(m_width), frame.dp(m_height)}, ImGuiCond_FirstUseEver);
    }
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse;
    if (autoResize) flags |= ImGuiWindowFlags_AlwaysAutoResize;
    if (!m_titleBar) flags |= ImGuiWindowFlags_NoTitleBar;
    if (!m_resizable) flags |= ImGuiWindowFlags_NoResize;
    if (!m_movable) flags |= ImGuiWindowFlags_NoMove;
    if (!m_dockable) flags |= ImGuiWindowFlags_NoDocking;
    const bool menu = frame.node().has("menuBar");
    if (menu) flags |= ImGuiWindowFlags_MenuBar;
    const bool closable = frame.node().has("open");
    bool keep = true;
    const Skin::WindowChrome chrome = skin().windowChrome();
    // Docked, it lies on its area's pane, which the dock look draws: no background of its own.
    ImGui::PushStyleColor(ImGuiCol_WindowBg, docking ? ImVec4{0, 0, 0, 0} : chrome.background.vec4());
    ImGui::PushStyleColor(ImGuiCol_TitleBg, chrome.titleBar.vec4());
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, chrome.titleBarActive.vec4());
    // Docked, the gaps between dock areas separate it: no outline.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, docking ? 0.0f : chrome.borderSize);
    ImGui::PushStyleColor(ImGuiCol_Border, chrome.border.vec4());
    // ImGui's triangle in the corner of a docked window whose tab bar is hidden (a drag there still undocks it) would
    // stick out of the pane's rounded corner: transparent.
    const ImVec4 button = docking ? ImVec4{0, 0, 0, 0} : ImGui::GetStyle().Colors[ImGuiCol_Button];
    const ImVec4 buttonHovered = docking ? ImVec4{0, 0, 0, 0} : ImGui::GetStyle().Colors[ImGuiCol_ButtonHovered];
    const ImVec4 buttonActive = docking ? ImVec4{0, 0, 0, 0} : ImGui::GetStyle().Colors[ImGuiCol_ButtonActive];
    ImGui::PushStyleColor(ImGuiCol_Button, button);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, buttonHovered);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, buttonActive);
    if (docksNow) {
        ImGuiID node = dockTo;
        // Docking elsewhere: out of its area first. ImGui's own move, inside Begin, deletes the area it leaves when
        // that empties it (merged into its sibling) and then reads the deleted node while docking the window
        // (imgui::repairDockRoots()). The merge may delete the area it goes to too (the sibling, merged into their
        // parent): then the same placement finds the node that took its place.
        if (imguiWindow && imguiWindow->DockNode && imguiWindow->DockNode->ID != node) {
            imgui::undockWindow(m_windowId);
            if (!ImGui::DockBuilderGetNode(node)) node = m_dockHook->nodeNow(dockInfo());
        }
        ImGui::SetNextWindowDockID(node, ImGuiCond_Always);
    }
    const bool shown = ImGui::Begin(title.c_str(), closable ? &keep : nullptr, flags);
    windows::note(); // its window: deleted once it is gone
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(7);
    m_docked = ImGui::IsWindowDocked();
    if (shown && !m_docked) skin().windowShadow();
    if (shown) {
        widgets::pushSurface(m_docked && m_dockHook ? m_dockHook->pane() : chrome.background);
        if (menu) frame.renderElementProp("menuBar");
        if (autoResize && !m_docked) {
            // The window takes its content's width: a fill is the minimum width (`width`, else defaultFillWidth),
            // not the window's current width, and content may grow up to the viewport's right edge, where text
            // wraps.
            // That edge is the app window's, or the monitor's once the window was dragged out of it.
            const float right = layout::windowWorkArea().second.x;
            const float pad = ImGui::GetStyle().WindowPadding.x, x = ImGui::GetCursorScreenPos().x;
            const float fill = m_width > 0 ? frame.dp(m_width) - 2.0f * pad : frame.dp(defaultFillWidth);
            const float max = right - pad - x;
            const layout::BoxScope box{layout::shrinkToFitBox(fill, max)};
            frame.renderStack();
        } else {
            const layout::BoxScope box{layout::regionBox(), layout::Mirror::None};
            frame.renderStack();
        }
        widgets::popSurface();
    }
    ImGui::End();
    if (keep) return;
    // A function binding owns `open` and returns its own value at every sync, so the close is remembered locally
    // instead: `open` keeps the binding's value, and setOpen(false) ends the hiding (as BottomSheet).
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

void Window::destroyed() { m_dockHook.reset(); }

bool Window::open() const { return m_open; }
void Window::setOpen(bool open) {
    if (!open) m_closedUnderBinding = false;
    m_open = open;
}
bool Window::shown() const { return m_open && !m_closedUnderBinding; }
const std::string& Window::title() const { return m_title; }
void Window::setTitle(std::string title) { m_title = std::move(title); }
float Window::x() const { return m_x; }
void Window::setX(float x) { m_x = x; }
float Window::y() const { return m_y; }
void Window::setY(float y) { m_y = y; }
float Window::width() const { return m_width; }
void Window::setWidth(float width) { m_width = width; }
float Window::height() const { return m_height; }
void Window::setHeight(float height) { m_height = height; }
std::optional<bool> Window::autoResize() const { return m_autoResize; }
void Window::setAutoResize(std::optional<bool> autoResize) { m_autoResize = autoResize; }
bool Window::titleBar() const { return m_titleBar; }
void Window::setTitleBar(bool titleBar) { m_titleBar = titleBar; }
bool Window::resizable() const { return m_resizable; }
void Window::setResizable(bool resizable) { m_resizable = resizable; }
bool Window::movable() const { return m_movable; }
void Window::setMovable(bool movable) { m_movable = movable; }
const std::string& Window::dock() const { return m_dock; }
void Window::setDock(std::string dock) { m_dock = std::move(dock); }
bool Window::dockable() const { return m_dockable; }
void Window::setDockable(bool dockable) { m_dockable = dockable; }
const std::string& Window::layoutName() const { return m_layoutName; }
void Window::setLayoutName(std::string layoutName) { m_layoutName = std::move(layoutName); }
const std::string& Window::layoutKey() const { return m_layoutName.empty() ? m_title : m_layoutName; }
bool Window::docked() const { return m_docked; }

window_docking::WindowInfo Window::dockInfo() const {
    return {.title = m_title,
            .layoutKey = layoutKey(),
            .namedLayout = !m_layoutName.empty(),
            .windowId = m_windowId,
            .dock = m_dock};
}

} // namespace imlui
