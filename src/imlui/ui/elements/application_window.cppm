// ApplicationWindow: the root window that fills the main viewport, as a typed element.
export module imlui.ui.elements.application_window;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.image.image_cache;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.ui.elements.stack_props;
import imlui.runtime.layout_box;
import imlui.ui.enum_names;
import imlui.ui.scroll_indicator;

export namespace imlui {

/// The root element: fills the native window without decoration and stacks its children. Non-visual.
///
/// Props:   title = unset (the native window title, applied every frame while the prop exists), align = "start"
///          ("center", "end"; the children's, StackAlign),
///          color = unset (surface), padding = 24, scrollable = true, scrollbars = unset (bars; also the default of
///          every scroll view inside),
///          safeArea = true (the content keeps inside the safe area, clear of a phone's system bars and display
///          cutout, while the background goes edge to edge; false: the content covers the whole window too),
///          imageCacheBudget = unset (bytes of decoded image pixels the image cache keeps, ImageCache::setBudget;
///          0: no limit; applied every frame while the prop exists, else the cache's 64 MiB default stands),
///          imageCacheIdleSeconds = unset (an image not drawn for this long is released, ImageCache::setIdleSeconds;
///          0: never; applied every frame while the prop exists, else the cache's 30 s default stands),
///          imageAtlas = unset (false: small images get textures of their own instead of sharing atlas pages,
///          ImageCache::setAtlas; applied every frame while the prop exists, else the cache's default, on, stands)
/// Raw:     menuBar (a MenuBar), spacing, cull; width, height (the initial window size), viewports (multi-viewports:
///          Windows dragged out become OS windows), docking (Windows dock into DockSpaces and onto each other), icon
///          (the native window's icon: a PNG or JPEG resource name, relative to the entry script's folder; false: none
///          set; unset: imlui's own), renderer ("auto", "opengl", "gpu", "direct3d12", "vulkan", "metal": what the
///          window renders with, from the first load only), titleBar (false: the OS window has no system title bar and
///          frame; the app draws its own, a TitleBar; from the first load only), maximized, fullscreen (how the window
///          first shows; not applied again on a reload), persist (true: the window's normal size, maximized,
///          fullscreen and zoom remembered between runs, imlui.app.window_memory); the last ten read by the engine at
///          load; org, app (the app's ui.storage folder: read by the prelude's constructor, imlui.lua.storage)
///
/// Without a `title` prop, the host's configured title ("imlui") shows.
class ApplicationWindow final : public Element, public StackAlign {
public:
    static void declare(TypeBuilder<ApplicationWindow>& type);

    void render(Frame& frame) override;

    [[nodiscard]] const std::string& title() const;
    void setTitle(std::string title);
    /// The window background; unset: the theme's.
    [[nodiscard]] std::optional<Color> color() const;
    void setColor(std::optional<Color> color);
    [[nodiscard]] float padding() const; ///< dp
    void setPadding(float padding);
    [[nodiscard]] bool scrollable() const;
    void setScrollable(bool scrollable);
    /// How the window shows that it scrolls, and the default for the scroll views inside it; unset: bars
    /// (imlui.ui.scroll_indicator).
    [[nodiscard]] std::optional<Scrollbars> scrollbars() const;
    void setScrollbars(std::optional<Scrollbars> scrollbars);
    /// Whether the content keeps inside the safe area (the main viewport's work rect).
    [[nodiscard]] bool safeArea() const;
    void setSafeArea(bool safeArea);
    /// Bytes; 0: no limit. A negative value reads as 0.
    [[nodiscard]] std::int64_t imageCacheBudget() const;
    void setImageCacheBudget(std::int64_t bytes);
    /// Seconds; 0: never. A negative value reads as 0.
    [[nodiscard]] double imageCacheIdleSeconds() const;
    void setImageCacheIdleSeconds(double seconds);
    /// False: small images get textures of their own (ImageCache::setAtlas).
    [[nodiscard]] bool imageAtlas() const;
    void setImageAtlas(bool atlas);

private:
    std::string m_title{"imlui"};
    std::optional<Color> m_color;
    float m_padding = 24.0f;
    bool m_scrollable = true;
    std::optional<Scrollbars> m_scrollbars;
    bool m_safeArea = true;
    std::int64_t m_imageCacheBudget = static_cast<std::int64_t>(ImageCache::defaultBudget);
    double m_imageCacheIdleSeconds = ImageCache::defaultIdleSeconds;
    bool m_imageAtlas = true;
};

} // namespace imlui

module :private;

namespace imlui {

void ApplicationWindow::declare(TypeBuilder<ApplicationWindow>& type) {
    type.doc("The root element: fills the native window, with no decoration, and stacks its children. Non-visual.\n"
             "Raw `width` / `height`: the native window's size in dp, applied at load when both are > 0.")
        .property("title", &ApplicationWindow::title, &ApplicationWindow::setTitle)
        .doc("The native window's title, applied every frame while the prop exists (so it can be a binding). "
             "Without it, the host's configured title, `\"imlui\"` by default.")
        .property("color", &ApplicationWindow::color, &ApplicationWindow::setColor)
        .doc("The background. Unset: the theme's window background (`surface`).")
        .property("padding", &ApplicationWindow::padding, &ApplicationWindow::setPadding)
        .doc("The content padding (dp), 24 by default.")
        .property("scrollable", &ApplicationWindow::scrollable, &ApplicationWindow::setScrollable)
        .doc("`false` hides the scrollbar.")
        .property("scrollbars", &ApplicationWindow::scrollbars, &ApplicationWindow::setScrollbars)
        .doc("How the window shows that its content scrolls, and the default for every ScrollView, ListView and "
             "navigation region inside it without `scrollbars` of its own: `\"bars\"` (the default), `\"overlay\"` "
             "(a thin thumb only while it scrolls, as on a phone) or `\"none\"`. Per platform: "
             "`byPlatform { mobile = \"overlay\", default = \"bars\" }`.")
        .property("safeArea", &ApplicationWindow::safeArea, &ApplicationWindow::setSafeArea)
        .doc("`true` (the default): the content is laid out inside the safe area, the part of the window no system "
             "bar (a phone's status bar, its navigation or gesture bar) or display cutout covers, while the "
             "background still fills the whole window, under the bars. `false`: the content covers the whole window "
             "too, for an app that draws under the bars itself (`safeArea()` gives the insets). On a desktop the safe "
             "area is the whole window: no difference. Overlays (dialogs, menus, snackbars, drawers) keep to the safe "
             "area either way.")
        .property("imageCacheBudget", &ApplicationWindow::imageCacheBudget, &ApplicationWindow::setImageCacheBudget)
        .doc("Bytes of decoded image pixels (4 per pixel) the image cache keeps; `0`: no limit (a negative value reads "
             "as 0). Applied every frame while the prop exists; without it the cache keeps its default, 64 MiB. Over "
             "the budget, the images drawn least recently are evicted and decoded again when next drawn.")
        .property("imageCacheIdleSeconds", &ApplicationWindow::imageCacheIdleSeconds,
                  &ApplicationWindow::setImageCacheIdleSeconds)
        .doc("Seconds an image may go undrawn before the image cache releases it (its texture and its memory), "
             "within the budget too; `0`: never (a negative value reads as 0). Applied every frame while the prop "
             "exists; without it the cache keeps its default, 30 s. Also while the app is idle (no frames): the "
             "engine wakes once per batch to release them. An image on screen is never released; one released is "
             "decoded again when next drawn.")
        .property("imageAtlas", &ApplicationWindow::imageAtlas, &ApplicationWindow::setImageAtlas)
        .doc("`true` (the default): images smaller than 128 x 128 pixels share textures (atlas pages of 512 x 512) "
             "once 16 of them are loaded at the same time, which saves GPU memory where every texture costs at "
             "least 64 KiB (Direct3D 12). `false`: every image has a texture of its own; images already in a page "
             "stay there until they are released. Applied every frame while the prop exists.")
        .rawProperty("menuBar", "Element|false")
        .doc("A `MenuBar { ... }` at the top of the window.")
        .rawProperty("icon", "string|false")
        .doc("The native window's icon (title bar, task bar, Alt+Tab): a PNG or JPEG resource name, `\"app:/icon.png\"` "
             "or relative to the folder of the entry script. A square image with a transparent background, 256 x 256 "
             "pixels, scales best; the OS scales it to each size it shows. Unset: imlui's own icon. `false`: imlui "
             "sets none (the OS default, on Windows the executable's icon). Read by the engine when the script loads "
             "(and on every reload, also when the file changes), so a binding is read once; an icon already set stays "
             "when a reload asks for none.")
        .rawProperty("renderer", "\"auto\"|\"opengl\"|\"gpu\"|\"direct3d12\"|\"vulkan\"|\"metal\"")
        .doc("What the window renders with: `\"opengl\"` (OpenGL 3.3), `\"gpu\"` (SDL_GPU with the platform's driver: "
             "Direct3D 12 on Windows, Metal on Apple, Vulkan elsewhere), or one SDL_GPU driver, `\"direct3d12\"`, "
             "`\"vulkan\"` or `\"metal\"`. Unset or `\"auto\"`: Direct3D 12 on Windows, Vulkan on Android, OpenGL "
             "elsewhere. When the one asked for can't start, the window falls back to the other (OpenGL or SDL_GPU) and logs a warning. Read by the engine when the "
             "script first loads, before the window opens; a reload that changes it applies at the next start. The "
             "environment variable `IMLUI_RENDERER` overrides it.")
        .rawProperty<bool>("titleBar")
        .doc("`false`: the OS window has no system title bar or frame, and the app draws its own (a `TitleBar`, or "
             "elements with `windowDrag = true`); the window still moves from those drag areas, snaps, maximizes on a "
             "double click and resizes from its edges, and on Windows 11 keeps its shadow and rounded corners. "
             "Default `true`. Read by the engine when the script first loads, before the window opens; a reload that "
             "changes it applies at the next start.")
        .rawProperty<bool>("maximized")
        .doc("`true`: the window opens maximized (from its `width` x `height`, which a restore returns to). Read by "
             "the engine when the window first shows; a reload doesn't apply it again. To reopen as the user left it, "
             "set `persist = true`.")
        .rawProperty<bool>("fullscreen")
        .doc("`true`: the window opens fullscreen (filling its monitor, no mode change; leaving it returns to "
             "`maximized` or `width` x `height`). Read by the engine when the window first shows; a reload doesn't "
             "apply it again. `window.fullscreen` changes it while the app runs.")
        .rawProperty<bool>("persist")
        .doc("`true`: the window opens as the user left it the last time: its normal size (the one a restore returns "
             "to), maximized or not, fullscreen or not, and the zoom. `width`, `height`, `maximized` and `fullscreen` "
             "are then the first run's. Kept in the file `imlui-window.lua` of the app's `ui.storage` folder (needs "
             "the app's name), saved a second after the window last changed and at quit. Not the position. Read by "
             "the engine when the script first loads, before the window shows; a reload doesn't apply it again. "
             "Nothing in a terminal. Default `false`.")
        .rawProperty<bool>("viewports")
        .doc("`true`: a `Window` dragged out of the app window becomes an OS window of its own (ImGui's "
             "multi-viewports), and merges back when dropped inside it. Read by the engine when the script loads "
             "(and on every reload), so a binding is read once.")
        .rawProperty<bool>("docking")
        .doc("`true`: `Window`s dock, into a `DockSpace` or onto each other (dragged by the title bar onto another "
             "window: tabs, or side by side). Needed by `DockSpace`. Read by the engine when the script loads (and on "
             "every reload), so a binding is read once.")
        .rawProperty<std::string>("app")
        .doc("The app's name, which names its `ui.storage` folder: the per-user folder the OS gives the app "
             "(`%APPDATA%\\org\\app` on Windows, `~/Library/Application Support/org/app` on macOS, "
             "`~/.local/share/org/app` elsewhere). A plain folder name. Read when the window is made: `ui.storage` "
             "works from then on, not in code that runs before.")
        .rawProperty<std::string>("org")
        .doc("The organisation the app's `ui.storage` folder is under (optional; needs `app`). A plain folder name.")
        .nonVisual();
    stackProps(type);
}

void ApplicationWindow::render(Frame& frame) {
    // A `title` prop wins every frame; without one, the host's configured title shows.
    if (frame.node().has("title")) frame.setWindowTitle(m_title);
    if (ImageCache* images = frame.images(); images && frame.node().has("imageCacheBudget"))
        images->setBudget(static_cast<std::size_t>(m_imageCacheBudget));
    if (ImageCache* images = frame.images(); images && frame.node().has("imageCacheIdleSeconds"))
        images->setIdleSeconds(m_imageCacheIdleSeconds);
    if (ImageCache* images = frame.images(); images && frame.node().has("imageAtlas"))
        images->setAtlas(m_imageAtlas);
    // The work rect is the safe area (imlui.runtime.safe_area): the whole window on a desktop.
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(m_safeArea ? vp->WorkPos : vp->Pos);
    ImGui::SetNextWindowSize(m_safeArea ? vp->WorkSize : vp->Size);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                             ImGuiWindowFlags_NoDocking;
    const bool menu = frame.node().has("menuBar");
    if (menu) flags |= ImGuiWindowFlags_MenuBar;
    // Not scrollable: no scrollbar, and the wheel doesn't scroll it either (as ScrollView { scrollable = false }).
    if (!m_scrollable) flags |= ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    // The app's default for the views inside, this frame (they render within this window).
    setDefaultScrollbars(m_scrollbars.value_or(Scrollbars::Bars));
    flags |= scrollbarFlags(m_scrollbars);
    const float pad = frame.dp(m_padding);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {pad, pad});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    // No border: the app's root fills the OS window (or the screen), which frames it. A design's WindowBorderSize
    // (Fluent's 1px stroke) is for windows inside the app.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const std::optional<Color> background = m_color ? m_color : skin().applicationBackground();
    // The background goes edge to edge, under the system bars, behind every window (the bars' bands are outside this
    // window, which keeps to the safe area).
    const bool inset = vp->WorkPos.x != vp->Pos.x || vp->WorkPos.y != vp->Pos.y || vp->WorkSize.x != vp->Size.x ||
                       vp->WorkSize.y != vp->Size.y;
    if (m_safeArea && inset)
        ImGui::GetBackgroundDrawList(ImGui::GetMainViewport())
            ->AddRectFilled(vp->Pos, {vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y},
                            background ? background->u32() : ImGui::GetColorU32(ImGuiCol_WindowBg));
    if (background) ImGui::PushStyleColor(ImGuiCol_WindowBg, background->vec4());
    ImGui::Begin("##ApplicationWindow", nullptr, flags);
    if (background) ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    if (menu) frame.renderElementProp("menuBar");
    {
        const layout::BoxScope box{layout::regionBox(), layout::Mirror::None};
        frame.renderStack();
    }
    if (m_scrollable) drawScrollIndicator(m_scrollbars);
    ImGui::End();
}

const std::string& ApplicationWindow::title() const { return m_title; }
void ApplicationWindow::setTitle(std::string title) { m_title = std::move(title); }
std::optional<Color> ApplicationWindow::color() const { return m_color; }
void ApplicationWindow::setColor(std::optional<Color> color) { m_color = color; }
float ApplicationWindow::padding() const { return m_padding; }
void ApplicationWindow::setPadding(float padding) { m_padding = padding; }
bool ApplicationWindow::scrollable() const { return m_scrollable; }
void ApplicationWindow::setScrollable(bool scrollable) { m_scrollable = scrollable; }
std::optional<Scrollbars> ApplicationWindow::scrollbars() const { return m_scrollbars; }
void ApplicationWindow::setScrollbars(std::optional<Scrollbars> scrollbars) { m_scrollbars = scrollbars; }
bool ApplicationWindow::safeArea() const { return m_safeArea; }
void ApplicationWindow::setSafeArea(bool safeArea) { m_safeArea = safeArea; }
std::int64_t ApplicationWindow::imageCacheBudget() const { return m_imageCacheBudget; }
void ApplicationWindow::setImageCacheBudget(std::int64_t bytes) { m_imageCacheBudget = std::max<std::int64_t>(bytes, 0); }
double ApplicationWindow::imageCacheIdleSeconds() const { return m_imageCacheIdleSeconds; }
bool ApplicationWindow::imageAtlas() const { return m_imageAtlas; }
void ApplicationWindow::setImageAtlas(bool atlas) { m_imageAtlas = atlas; }
void ApplicationWindow::setImageCacheIdleSeconds(double seconds) {
    m_imageCacheIdleSeconds = seconds > 0.0 ? seconds : 0.0; // NaN too
}

} // namespace imlui
