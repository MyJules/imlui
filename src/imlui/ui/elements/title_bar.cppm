// TitleBar: a window title bar drawn by the app, for an ApplicationWindow without the system one
// (`titleBar = false`), as a typed element.
//
// Its children are laid out side by side as a Row lays them out (it holds a Row and renders its own children through
// it, in the content area: after the padding, before the caption buttons), centered vertically in the bar. Its whole
// rect is a drag area (as `windowDrag = true`, imlui.ui.window_drag): where nothing inside takes the pointer, a press
// moves the window, a double click maximizes or restores it, and dragging it to a screen edge snaps it (the OS does
// it all, through the window's hit test). At its right end, the skin's caption buttons (Skin::captionButton:
// minimize, maximize or restore, close) ask the window for their action (imlui.ui.window_controls). It works in any
// window, also one with the system title bar, where only its buttons do something.
export module imlui.ui.elements.title_bar;

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.lua.node;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.props;
import imlui.types.type_builder;
import imlui.ui.elements.row;
import imlui.ui.elements.stack_props;
import imlui.runtime.layout_box;
import imlui.ui.window_controls;
import imlui.ui.window_drag;
import imlui.widgets.common;
import imlui.language;

export namespace imlui {

/// A window title bar drawn by the app: its children side by side (as a Row), its whole rect a drag area, the
/// skin's caption buttons at its right end. Fills the available width.
///
/// Props:   height = unset (the skin's: 32dp Fluent, 48dp Material; taller content makes it taller), buttons = true
///          (false: no caption buttons), color = unset (none: what is under it shows), padding = unset (the skin's
///          16dp, before the content and between it and the buttons), spacing = unset (ImGui item spacing),
///          align = "center" ("start", "end": the children against the tallest), justify = "start" ("center",
///          "end", "spaceBetween"; ignored while there are fills)
class TitleBar final : public Element {
public:
    static void declare(TypeBuilder<TitleBar>& type);

    void render(Frame& frame) override;
    /// The available width, as tall as the bar's height or its content (with intrinsic sizes), whichever is taller.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] std::optional<double> height() const; ///< dp
    void setHeight(std::optional<double> height);
    [[nodiscard]] bool buttons() const;
    void setButtons(bool buttons);
    [[nodiscard]] std::optional<Color> color() const;
    void setColor(std::optional<Color> color);
    [[nodiscard]] std::optional<double> padding() const; ///< dp
    void setPadding(std::optional<double> padding);
    [[nodiscard]] std::optional<double> spacing() const;
    void setSpacing(std::optional<double> spacing);
    [[nodiscard]] Align align() const;
    void setAlign(Align align);
    [[nodiscard]] Justify justify() const;
    void setJustify(Justify justify);

    /// Where the bar puts its parts in a bar `width` wide at x 0 (pixels): the content between `contentLeft` and
    /// `contentRight`, the caption buttons from `buttonsLeft` on, each `button` big (its height the bar's when the
    /// skin's is 0), `gap` apart. Without buttons, `buttonsLeft` is the bar's right end.
    struct Layout {
        float contentLeft = 0, contentRight = 0;
        float buttonsLeft = 0;
        ImVec2 button{};
        float gap = 0;
        int buttonCount = 0;
        float height = 0; ///< the bar's height before its content is measured (`height`, else the skin's)
    };
    [[nodiscard]] Layout layout(const Frame& frame, float width) const;

private:
    std::optional<double> m_height;
    bool m_buttons = true;
    std::optional<Color> m_color;
    std::optional<double> m_padding;
    Row m_row;                    ///< lays the children out (holds spacing, align and justify)
    float m_contentHeight = 0.0f; ///< the content's height on the last frame, pixels
};

} // namespace imlui

module :private;

namespace imlui {

void TitleBar::declare(TypeBuilder<TitleBar>& type) {
    type.doc("A window title bar drawn by the app, for `ApplicationWindow { titleBar = false }`: its children side by "
             "side as in a `Row` (the title, a search field, actions), centered vertically, its whole rect a drag area "
             "(a press where nothing inside takes it moves the window, a double click maximizes it, a drag to a screen "
             "edge snaps it), and the skin's caption buttons (minimize, maximize or restore, close) at its right end.\n"
             "Natural size: the available width, `height` high (taller content makes it taller).")
        .fillsWidth(); // an unset width fills
    type.property("height", &TitleBar::height, &TitleBar::setHeight)
        .doc("The bar's height (dp). Unset: the skin's, 32dp under Fluent (Windows 11's caption), 48dp under Material. "
             "Content taller than it makes the bar taller.")
        .property("buttons", &TitleBar::buttons, &TitleBar::setButtons)
        .doc("`false` leaves the caption buttons out (minimize, maximize or restore, close).")
        .property("color", &TitleBar::color, &TitleBar::setColor)
        .doc("The background. Unset: none, what is under the bar shows (the window's background).")
        .property("padding", &TitleBar::padding, &TitleBar::setPadding)
        .doc("The space (dp) before the content and between the content and the caption buttons (or the bar's right "
             "end). Unset: the skin's, 16dp.")
        .property("spacing", &TitleBar::spacing, &TitleBar::setSpacing)
        .doc("The horizontal gap between children (dp), as a Row's. Unset: ImGui's item spacing.")
        .property("align", &TitleBar::align, &TitleBar::setAlign)
        .doc("The children's vertical alignment against the tallest, as a Row's: `\"center\"` (default), `\"start\"` "
             "(the top) or `\"end\"`. The content as a whole is centered in the bar.")
        .property("justify", &TitleBar::justify, &TitleBar::setJustify)
        .doc("The horizontal distribution of the children in the content area, as a Row's: `\"start\"` (default), "
             "`\"center\"`, `\"end\"` or `\"spaceBetween\"`. Ignored while the bar has fills.");
}

TitleBar::Layout TitleBar::layout(const Frame& frame, float width) const {
    const Skin::TitleBarChrome chrome = skin().titleBarChrome();
    Layout l;
    l.height = m_height ? frame.dp(static_cast<float>(*m_height)) : chrome.height;
    const float pad = m_padding ? frame.dp(static_cast<float>(*m_padding)) : chrome.padding;
    l.buttonCount = m_buttons ? 3 : 0;
    l.gap = chrome.buttonGap;
    l.button = chrome.button;
    const float buttonsW = m_buttons ? 3.0f * l.button.x + 2.0f * l.gap + chrome.buttonInset : 0.0f;
    l.buttonsLeft = std::max(0.0f, width - buttonsW);
    l.contentLeft = pad;
    l.contentRight = std::max(l.contentLeft, l.buttonsLeft - pad);
    return l;
}

void TitleBar::render(Frame& frame) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = frame.resolvedWidth();
    const Layout l = layout(frame, w);
    const float contentW = l.contentRight - l.contentLeft;
    // The content's height: its intrinsic one, else last frame's (a frame is asked for when it renders at another).
    const std::optional<ImVec2> intrinsic = m_row.intrinsicSize(frame, contentW);
    const float contentH = intrinsic ? intrinsic->y : m_contentHeight;
    const float barH = std::max(l.height, contentH);
    // On whole pixels: ImGui anti-aliases a filled rect's fractional edges.
    if (m_color)
        frame.drawList()->AddRectFilled({std::round(p.x), std::round(p.y)},
                                        {std::round(p.x + w), std::round(p.y + barH)}, m_color->u32());

    ImGui::SetCursorScreenPos({p.x + l.contentLeft, p.y + std::floor((barH - contentH) * 0.5f)});
    {
        // Clipped to the content area: what doesn't fit (fixed widths at a high zoom, a narrow window) is cut there,
        // not drawn under the caption buttons, and a cut part takes no pointer (ImGui hovers items inside the clip
        // rect only). The app makes its content fit (shorter, fewer items); the bar keeps the buttons usable.
        const layout::BoxScope box{layout::boxTo(p.x + l.contentRight)};
        ImGui::PushClipRect({p.x + l.contentLeft, p.y}, {p.x + l.contentRight, p.y + barH}, true);
        m_row.render(frame);
        ImGui::PopClipRect();
    }
    const float rendered = ImGui::GetItemRectSize().y;
    if (rendered != m_contentHeight) {
        m_contentHeight = rendered;
        if (!intrinsic) frame.requestFrame(); // centered by last frame's height: the next one centers it
    }

    if (m_buttons) {
        const WindowState& window = windowState();
        const float bh = l.button.y > 0.0f ? l.button.y : barH;
        const ImVec2 size{l.button.x, bh};
        const float y = p.y + std::round((barH - bh) * 0.5f);
        struct Caption {
            const char* id;
            CaptionButton kind;
            WindowAction action;
            std::string_view tip; ///< in English
        };
        const Caption captions[] = {
            {"##minimize", CaptionButton::Minimize, WindowAction::Minimize, "Minimize"},
            window.maximized ? Caption{"##restore", CaptionButton::Restore, WindowAction::Restore, "Restore Down"}
                             : Caption{"##maximize", CaptionButton::Maximize, WindowAction::Maximize, "Maximize"},
            {"##close", CaptionButton::Close, WindowAction::Close, "Close"},
        };
        float x = p.x + l.buttonsLeft;
        for (const Caption& c : captions) {
            ImGui::SetCursorScreenPos({x, y});
            if (skin().captionButton(c.id, c.kind, size, window.focused)) requestWindowAction(c.action);
            if (ImGui::IsItemHovered()) skin().tooltip(language::text(c.tip), TooltipAppearance::Normal);
            x += size.x + l.gap;
        }
    }

    // The bar's rect is a drag area, unless the script says `windowDrag = false` (the renderer notes it as well when
    // it is true: the same rect twice does no harm). None while it exits (an inert scope).
    const luaui::Node& n = frame.node();
    if (widgets::inertDepth() == 0 && n.boolean(luaui::keys::windowDrag, true))
        window_drag::note(p, {p.x + w, p.y + barH});
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({w, barH});
}

std::optional<ImVec2> TitleBar::intrinsicSize(const Frame& frame, float maxWidth) {
    const float w = frame.widthIn(maxWidth, maxWidth);
    const Layout l = layout(frame, w);
    const std::optional<ImVec2> content = m_row.intrinsicSize(frame, l.contentRight - l.contentLeft);
    if (!content) return std::nullopt;
    return ImVec2{w, std::max(l.height, content->y)};
}

std::optional<double> TitleBar::height() const { return m_height; }
void TitleBar::setHeight(std::optional<double> height) { m_height = height; }
bool TitleBar::buttons() const { return m_buttons; }
void TitleBar::setButtons(bool buttons) { m_buttons = buttons; }
std::optional<Color> TitleBar::color() const { return m_color; }
void TitleBar::setColor(std::optional<Color> color) { m_color = color; }
std::optional<double> TitleBar::padding() const { return m_padding; }
void TitleBar::setPadding(std::optional<double> padding) { m_padding = padding; }
std::optional<double> TitleBar::spacing() const { return m_row.spacing(); }
void TitleBar::setSpacing(std::optional<double> spacing) { m_row.setSpacing(spacing); }
Align TitleBar::align() const { return m_row.align(); }
void TitleBar::setAlign(Align align) { m_row.setAlign(align); }
Justify TitleBar::justify() const { return m_row.justify(); }
void TitleBar::setJustify(Justify justify) { m_row.setJustify(justify); }

} // namespace imlui
