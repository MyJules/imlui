// Text (alias Label): a line or paragraph in a Material type-scale style, as a typed element.
//
// Plain text is text::text(). With `spans`, `format = "markdown"` or `selectable` it is an text::RichText
// (imlui.text.rich_text), made when one of them is set: a plain Text has none, and pays a null check for it.
export module imlui.ui.elements.text;

import std;

import imgui;
import lua;
import imlui.color;
import imlui.controls;
import imlui.input.key_chord;
import imlui.input.key_label;
import imlui.lua.errors;
import imlui.skin;
import imlui.theme.dpi;
import imlui.theme.font_face_scope;
import imlui.theme.typography;
import imlui.widgets;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_info;
import imlui.types.type_builder;
import imlui.ui.context_menu;
import imlui.lua.node;
import imlui.ui.enum_names;
import imlui.ui.text_span;
import imlui.runtime.layout_box;
import imlui.types.props;
import imlui.language;

export namespace imlui {

/// How a Text reads its `text`.
enum class TextFormat { Plain, Markdown };

template <>
struct EnumNames<TextFormat> {
    static constexpr std::string_view name = "TextFormat";
    static constexpr std::string_view doc = "How a Text reads its `text`.";
    static constexpr std::pair<TextFormat, std::string_view> values[] = {{TextFormat::Plain, "plain"},
                                                                         {TextFormat::Markdown, "markdown"}};
};

/// A line or paragraph of text (also registered as Label).
///
/// Props:   text = "" (positional), style = "bodyLarge", color = unset (the theme's text color), wrap = false,
///          align = "start" ("center", "end"; each line of wrapping text; aligned text fills), font = "" (a font the
///          theme declares, drawn at the style's size; "" keeps the type scale's face), size = 0 (dp: the style's
///          face and weight at this size, larger than displayLarge too; 0: the style's size), spans = {} (parts with
///          a look of their own, in place of `text`), format = "plain" ("markdown": inline Markdown in `text`),
///          selectable = false
/// Signals: onLinkClicked(self, link)
/// Methods: selectAll(), clearSelection(), selectedText(), copy()
/// Raw:     menu (a Menu in place of the context menu of selectable text; false: none),
///          width (a box of its own: unwrapped text aligns in it and is cut with an ellipsis when longer, wrapping
///          text wraps at it; 0, the default: the text's own width)
class Text final : public Element {
public:
    static void declare(TypeBuilder<Text>& type);

    void render(Frame& frame) override;
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);
    /// A type-scale role ("bodyLarge", "titleMedium", ... in Lua).
    [[nodiscard]] TextStyle style() const;
    void setStyle(TextStyle style);
    [[nodiscard]] const std::optional<Color>& color() const;
    void setColor(std::optional<Color> color);
    [[nodiscard]] bool wrap() const;
    void setWrap(bool wrap);
    /// Wrapping or aligned (not "start"): its size depends on the available width, so it fills (a Row gives it a
    /// share, and it wraps or aligns in that).
    [[nodiscard]] bool followsWidth() const;
    /// The line's position in the available width.
    [[nodiscard]] Align align() const;
    void setAlign(Align align);
    /// A font name the theme declares (`ui.theme { fonts = { mono = ... } }`), "regular" or "medium"; "" (the
    /// default) draws in the style's own face, and so do names the theme doesn't declare.
    [[nodiscard]] const std::string& font() const;
    void setFont(std::string font);
    /// The text's size in dp, in place of the style's (its face, weight and line height ratio kept): a hero number
    /// larger than the type scale. 0 (the default), negative or not finite: the style's size.
    [[nodiscard]] float size() const;
    void setSize(float size);
    /// Parts in their own fonts, sizes and colors, links among them, in place of text(); empty: text().
    [[nodiscard]] const std::vector<text::TextSpan>& spans() const;
    void setSpans(std::vector<text::TextSpan> spans);
    /// Markdown: text() is inline Markdown, read by the markdown feature's parser (text::markdownParser()); a
    /// program without the feature reports text::markdownNotLinked() once and shows the text as it is.
    [[nodiscard]] TextFormat format() const;
    void setFormat(TextFormat format);
    /// The user can select the text and copy it.
    [[nodiscard]] bool selectable() const;
    void setSelectable(bool selectable);

    /// The selection of selectable text; nothing without `selectable`.
    void selectAll();
    void clearSelection();
    [[nodiscard]] std::string selectedText() const;
    /// Copies the selection to the clipboard; false when there is none.
    bool copy() const;

private:
    /// What only a Text with one of these has.
    struct Rich {
        std::vector<text::TextSpan> spans;
        TextFormat format = TextFormat::Plain;
        bool selectable = false;
        bool stale = true; ///< `text` isn't made from them yet
        bool menuOpen = false;
        ImVec2 menuAt{};
        text::RichText text;
    };
    /// The Rich, made when there is none.
    Rich& rich();
    /// After one of its properties changed: gone when they are all unset.
    void richChanged();
    /// The Rich's text, from the properties as they are.
    text::RichText& richText();
    [[nodiscard]] text::RichText::Options richOptions(const Frame& frame) const;
    void renderRich(Frame& frame);
    /// Draws it, calls onLinkClicked and shows the context menu.
    void drawRich(Frame& frame, const text::RichText::Options& options);
    void contextMenu(Frame& frame, std::optional<ImVec2> openAt);
    [[nodiscard]] std::optional<ImVec2> richSize(const Frame& frame, float maxWidth);
    /// The lines of plain wrapping text kept between frames (made on first use); nullptr for text that doesn't wrap or
    /// is too short to be worth it.
    text::WrapCache* wrapCache();

    std::string m_text;
    TextStyle m_style = TextStyle::BodyLarge;
    std::optional<Color> m_color;
    bool m_wrap = false;
    Align m_align = Align::Start;
    std::string m_font;
    float m_size = 0.0f;
    std::unique_ptr<Rich> m_rich;
    std::unique_ptr<text::WrapCache> m_lines; ///< wrapCache()'s; points into m_text: reset when it changes
};

} // namespace imlui

module :private;

namespace imlui {

void Text::declare(TypeBuilder<Text>& type) {
    type.doc("A line or paragraph of text in a type-scale `style` (`Label` is the same element).\n"
             "`Text { \"Hello\" }` sets `text`. Natural size: the text's; wrapping or aligned text fills the "
             "available width (in a `Row`, a share of the free width).")
        .property("text", &Text::text, &Text::setText)
        .doc("The content. The positional value: `Text { \"Hello\" }`.")
        .property("style", &Text::style, &Text::setStyle)
        .doc("A type-scale role: `\"bodyLarge\"` (default), `\"titleMedium\"`, `\"headlineSmall\"`, ... (a "
             "`TextStyle`).")
        .property("color", &Text::color, &Text::setColor)
        .doc("The text color; unset: the theme's text color (`onSurface`).")
        .property("wrap", &Text::wrap, &Text::setWrap)
        .doc("Wraps at the available width (a fixed `Column`'s, a `Grid` cell's, a `Row` share, ...).")
        .property("align", &Text::align, &Text::setAlign)
        .doc("The line's position in the available width: `\"start\"` (default), `\"center\"` or `\"end\"`; "
             "with `wrap`, each line's in the width it wraps at.")
        .property("font", &Text::font, &Text::setFont)
        .doc("A font the theme declares (`\"mono\"`, or `\"regular\"` / `\"medium\"`), drawn at the style's size; "
             "`\"\"` or an undeclared name: the style's own face.")
        .property("size", &Text::size, &Text::setSize)
        .doc("The text's size in dp, in place of the style's: the style's face and weight at any size, larger than "
             "`displayLarge` too (a hero number), rasterized at that size (crisp at any zoom, up to 512 pixels). "
             "`0` (default): the style's size.")
        .property("spans", &Text::spans, &Text::setSpans)
        .doc(
            "The content as parts with a look of their own, in place of `text`: strings and tables such as `{ \"now\", "
            "bold = true }` or `{ \"docs\", link = \"https://example.com\" }` (a `TextSpan`). They wrap as one "
            "paragraph. Empty (default): `text`.")
        .property("format", &Text::format, &Text::setFormat)
        .doc("`\"markdown\"`: `text` is inline Markdown (`**bold**`, `` `code` ``, `[link](target)`, "
             "`~~struck~~`); needs the markdown feature (`FEATURES markdown`). `\"plain\"` (default): as it is. "
             "`spans` is used as it is either way.")
        .property("selectable", &Text::selectable, &Text::setSelectable)
        .doc("The user can select the text (a drag, a double or triple click, Shift and the arrow keys, a long press "
             "under a finger) and copy it (Ctrl+C, the context menu).")
        .defaultProperty("text")
        .signal<std::string>("onLinkClicked", {"link"})
        .doc("Called when a link in the text is clicked, or chosen with Space or Enter, with its target. Nothing is "
             "opened by itself: `ui.openUrl(link)` does.")
        .method("selectAll", &Text::selectAll)
        .doc("Selects the whole text (with `selectable`).")
        .method("clearSelection", &Text::clearSelection)
        .doc("Selects nothing.")
        .method("selectedText", &Text::selectedText)
        .doc("The selected text; `\"\"` when there is none.")
        .method("copy", &Text::copy)
        .doc("Copies the selected text to the clipboard. Returns false when there is none.")
        .fillsWidthWhen(&Text::followsWidth); // takes a share of a Row, and wraps or aligns in it
    type.rawProperty("menu", "Element|false", RawRead::ValueOnly)
        .doc(
            "A `Menu { ... }` in place of the context menu of `selectable` text (Copy, Select all); `false`: no menu.");
}

namespace {

/// Whether `text` lays out in a box of its own (`width` set): not unset, and not the plain fill that wrapping or
/// aligned text takes anyway (size() answers -1 for an unset width there), which the default path already is.
bool boxed(const Frame& frame, const Text& text) {
    const float w = frame.size("width");
    return w != 0.0f && !(w == -1.0f && text.followsWidth());
}

} // namespace

void Text::render(Frame& frame) {
    FontFaceScope face{m_font};
    const TextSizeScope sized{m_size};
    if (m_rich) return renderRich(frame);
    if (!boxed(frame, *this)) {
        text::text(m_text, m_style, m_color, m_wrap, Frame::alignFactor(m_align), wrapCache());
        return;
    }
    // A box of its own: as wide whatever the text, so a value that changes doesn't move what follows.
    const float width = frame.resolvedWidth(0.0f);
    if (!m_wrap) {
        text::textIn(m_text, m_style, m_color, width, Frame::alignFactor(m_align));
        return;
    }
    // Wrapping: at the box's edge, in a group the box's width (a Column's way of reserving it).
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::BeginGroup();
    ImGui::Dummy({width, 0.0f});
    ImGui::SetCursorScreenPos(p);
    {
        const layout::BoxScope box{layout::boxTo(p.x + width)};
        text::text(m_text, m_style, m_color, true, Frame::alignFactor(m_align), wrapCache());
    }
    ImGui::EndGroup();
}

std::optional<ImVec2> Text::intrinsicSize(const Frame& frame, float maxWidth) {
    FontFaceScope face{m_font};
    const TextSizeScope sized{m_size};
    if (m_rich) return richSize(frame, maxWidth);
    if (!boxed(frame, *this))
        return text::textSize(m_text, m_style, m_wrap, Frame::alignFactor(m_align), maxWidth, wrapCache());
    const float width = frame.widthIn(maxWidth, 0.0f);
    if (!m_wrap) return text::textInSize(m_text, m_style, width);
    const std::optional<ImVec2> wrapped =
        text::textSize(m_text, m_style, true, Frame::alignFactor(m_align), width, wrapCache());
    if (!wrapped) return std::nullopt;
    return ImVec2{width, wrapped->y};
}

text::WrapCache* Text::wrapCache() {
    constexpr std::size_t shortest = 64; // bytes: a label is measured as fast as its cache is checked
    if (!m_wrap || m_text.size() < shortest) return nullptr;
    if (!m_lines) m_lines = std::make_unique<text::WrapCache>();
    return m_lines.get();
}

Text::Rich& Text::rich() {
    if (!m_rich) m_rich = std::make_unique<Rich>();
    return *m_rich;
}

void Text::richChanged() {
    m_rich->stale = true;
    if (m_rich->spans.empty() && m_rich->format == TextFormat::Plain && !m_rich->selectable) m_rich.reset();
}

text::RichText& Text::richText() {
    Rich& r = *m_rich;
    if (!std::exchange(r.stale, false)) return r.text;
    if (!r.spans.empty()) {
        r.text.set(r.spans);
    } else if (const text::MarkdownParser parse = text::markdownParser(); r.format == TextFormat::Markdown && parse) {
        r.text.set(parse(m_text));
    } else {
        std::vector<text::TextSpan> whole(1);
        whole[0].text = m_text;
        r.text.set(std::move(whole));
    }
    return r.text;
}

text::RichText::Options Text::richOptions(const Frame& frame) const {
    text::RichText::Options o;
    o.characters = frame.characters();
    o.style = m_style;
    o.color = m_color;
    o.link = skin().linkColor().value_or(Color::from(ImGui::GetStyleColorVec4(ImGuiCol_TextLink)));
    o.align = Frame::alignFactor(m_align); // with a wrap width: each line's
    o.selectable = m_rich->selectable;
    o.menuOpen = m_rich->menuOpen;
    return o;
}

void Text::renderRich(Frame& frame) {
    text::RichText::Options o = richOptions(frame);
    const bool box = boxed(frame, *this);
    const float width = box ? frame.resolvedWidth(0.0f) : 0.0f;
    if (!m_wrap) {
        if (box)
            o.box = width;
        else
            o.available = layout::availableWidth();
        return drawRich(frame, o);
    }
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const auto wrapWidth = [&] {
        const ImGuiWindow* window = ImGui::GetCurrentWindow();
        return std::max(1.0f, layout::textWrapPos() + window->Pos.x - window->Scroll.x - p.x);
    };
    if (!box) {
        o.wrapWidth = wrapWidth();
        return drawRich(frame, o);
    }
    ImGui::BeginGroup(); // the box's width, as render() does it
    ImGui::Dummy({width, 0.0f});
    ImGui::SetCursorScreenPos(p);
    {
        const layout::BoxScope edge{layout::boxTo(p.x + width)};
        o.wrapWidth = wrapWidth();
        drawRich(frame, o);
    }
    ImGui::EndGroup();
}

void Text::drawRich(Frame& frame, const text::RichText::Options& options) {
    const text::RichText::Events events = richText().draw(options);
    if (events.menu || m_rich->menuOpen) contextMenu(frame, events.menu);
    if (events.link) emit("onLinkClicked", *events.link);
}

void Text::contextMenu(Frame& frame, std::optional<ImVec2> openAt) {
    Rich& r = *m_rich;
    if (openAt) {
        r.menuAt = *openAt;
        // Its own: the common contextMenu of this element (the renderer's wrapper) and its ancestors' stay shut.
        context_menu::claim(ImGui::GetFrameCount());
    }
    lua::Type menu = frame.node().pushRaw("menu");
    const bool off = menu == lua::Type::Boolean && !lua::toboolean(frame.node().state(), -1);
    lua::pop(frame.node().state());
    // No `menu`: the common contextMenu, if it has one, in place of the default Copy / Select all.
    const lua::Key* prop = &luaui::keys::menu;
    if (menu == lua::Type::Nil) {
        menu = frame.node().pushRaw(luaui::keys::contextMenu);
        lua::pop(frame.node().state());
        prop = &luaui::keys::contextMenu;
    }
    r.menuOpen = false;
    if (off) return;
    if (menu == lua::Type::Table) {
        // The app's, at the pointer. Its items may call selectAll() and copy().
        ImGuiContext& g = *ImGui::GetCurrentContext();
        const auto item = g.LastItemData;
        g.LastItemData.Rect = {r.menuAt, r.menuAt};
        frame.attachMenu(openAt.has_value(), *prop);
        g.LastItemData = item;
        if (m_rich) m_rich->menuOpen = ImGui::IsPopupOpen("##menu");
        return;
    }
    if (openAt) ImGui::OpenPopup("##menu");
    if (skin().beginAnchoredMenu("##menu", r.menuAt, r.menuAt, dp(112))) {
        // The keys the text handles, labelled as a MenuItem's are where the app runs.
        const KeyLabelOptions keyLabels = currentKeyLabelOptions(frame.characters());
        const auto menuItem = [&keyLabels](const char* id, std::string_view label, ImGuiKeyChord chord) {
            const std::string keys = keyLabel({.chord = chord}, keyLabels);
            MenuItemOptions item;
            item.label = label;
            item.keys = keys;
            return skin().menuItem(id, item);
        };
        const bool nothing = !r.text.hasSelection();
        if (nothing) ImGui::BeginDisabled();
        if (menuItem("##copy", language::text("Copy"), text::RichText::copyChord)) r.text.copySelection();
        if (nothing) ImGui::EndDisabled();
        if (menuItem("##all", language::text("Select all"), text::RichText::selectAllChord)) r.text.selectAll();
        skin().endAnchoredMenu();
    }
    r.menuOpen = ImGui::IsPopupOpen("##menu");
}

std::optional<ImVec2> Text::richSize(const Frame& frame, float maxWidth) {
    text::RichText::Options o = richOptions(frame);
    const bool box = boxed(frame, *this);
    const float width = box ? frame.widthIn(maxWidth, 0.0f) : maxWidth;
    if (!m_wrap) {
        if (box)
            o.box = width;
        else
            o.available = width;
        return richText().size(o);
    }
    if (layout::shrinkToFit()) return std::nullopt; // as text::textSize()
    o.wrapWidth = std::max(1.0f, width);
    const ImVec2 size = richText().size(o);
    return box ? ImVec2{width, size.y} : size;
}

const std::vector<text::TextSpan>& Text::spans() const {
    static const std::vector<text::TextSpan> none;
    return m_rich ? m_rich->spans : none;
}
void Text::setSpans(std::vector<text::TextSpan> spans) {
    rich().spans = std::move(spans);
    richChanged();
}
TextFormat Text::format() const { return m_rich ? m_rich->format : TextFormat::Plain; }
void Text::setFormat(TextFormat format) {
    // Without the markdown feature: kept (so the sync doesn't set it again every frame), reported once, shown plain.
    if (format == TextFormat::Markdown && format != this->format() && !text::markdownParser())
        luaui::reportError("Text." + text::markdownNotLinked());
    rich().format = format;
    richChanged();
}
bool Text::selectable() const { return m_rich && m_rich->selectable; }
void Text::setSelectable(bool selectable) {
    rich().selectable = selectable;
    richChanged();
}

void Text::selectAll() {
    if (selectable()) richText().selectAll();
}
void Text::clearSelection() {
    if (selectable()) richText().clearSelection();
}
std::string Text::selectedText() const { return m_rich ? m_rich->text.selectedText() : std::string{}; }
bool Text::copy() const { return m_rich && m_rich->text.copySelection(); }

const std::string& Text::text() const { return m_text; }
void Text::setText(std::string text) {
    m_text = std::move(text);
    m_lines.reset();
    if (m_rich) m_rich->stale = true;
}
TextStyle Text::style() const { return m_style; }
void Text::setStyle(TextStyle style) { m_style = style; }
const std::optional<Color>& Text::color() const { return m_color; }
void Text::setColor(std::optional<Color> color) { m_color = color; }
bool Text::wrap() const { return m_wrap; }
bool Text::followsWidth() const { return m_wrap || Frame::alignFactor(m_align) > 0.0f; }
void Text::setWrap(bool wrap) { m_wrap = wrap; }
Align Text::align() const { return m_align; }
void Text::setAlign(Align align) { m_align = align; }
const std::string& Text::font() const { return m_font; }
void Text::setFont(std::string font) { m_font = std::move(font); }
float Text::size() const { return m_size; }
void Text::setSize(float size) { m_size = size; }

} // namespace imlui
