// ListItem: the Material 3 one- or two-line list item, as a typed element.
export module imlui.ui.elements.list_item;

import std;

import imgui;
import imlui.controls;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.text.span_line;
import imlui.text.text_span;
import imlui.theme.icons;
import imlui.ui.key_pane;
import imlui.ui.text_span;

export namespace imlui {

/// A one-line (56dp) or two-line (72dp) Material list item.
///
/// Props:   text = "" (positional; the headline), supportingText = "", spans = {}, supportingSpans = {} (parts with a
///          look of their own, in place of `text` and `supportingText`), icon = "", trailingText = "",
///          trailingIcon = "", selected = false
/// Raw:     width (fills by default)
/// Signals: onClicked(self); onTrailingClicked(self): with a handler the trailing icon is a button of its own, which
///          rectOf finds as the part "trailing" (UI tests click it)
class ListItem final : public Element {
public:
    static void declare(TypeBuilder<ListItem>& type);

    void render(Frame& frame) override;
    /// Its width (natural 320dp, fixed, or a fill of `maxWidth`): 56dp, 72dp with supporting text.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& text() const; ///< the headline
    void setText(std::string text);
    [[nodiscard]] const std::string& supportingText() const; ///< a second line
    void setSupportingText(std::string text);
    /// The headline and the second line in parts (as a Text's `spans`), in place of text() and supportingText(); empty:
    /// those.
    [[nodiscard]] const std::vector<text::TextSpan>& spans() const;
    void setSpans(std::vector<text::TextSpan> spans);
    [[nodiscard]] const std::vector<text::TextSpan>& supportingSpans() const;
    void setSupportingSpans(std::vector<text::TextSpan> spans);
    [[nodiscard]] const std::string& icon() const; ///< leading icon
    void setIcon(std::string icon);
    [[nodiscard]] const std::string& trailingText() const;
    void setTrailingText(std::string text);
    [[nodiscard]] const std::string& trailingIcon() const;
    void setTrailingIcon(std::string icon);
    [[nodiscard]] bool selected() const;
    void setSelected(bool selected);

private:
    /// A line in parts, made when there are some: a plain ListItem pays a null check for it.
    struct Parts {
        std::vector<text::TextSpan> spans;
        text::SpanLine line;
    };
    /// `parts` set to `spans`: gone when there are none.
    static void setParts(std::unique_ptr<Parts>& parts, std::vector<text::TextSpan> spans);
    /// What the skin is given: the plain texts, or the parts and their plain text.
    [[nodiscard]] ListItemOptions options(const Frame& frame) const;

    std::string m_text;
    std::string m_supportingText;
    std::unique_ptr<Parts> m_spans, m_supportingSpans;
    std::string m_icon;
    std::string m_trailingText;
    std::string m_trailingIcon;
    bool m_selected = false;
};

} // namespace imlui

module :private;

namespace imlui {

void ListItem::declare(TypeBuilder<ListItem>& type) {
    type.doc("A clickable list item: a headline with optional supporting text, leading icon and trailing text or "
             "icon.\n"
             "`ListItem { \"Inbox\" }` sets `text`. Natural size: fills the width (`width`, raw); 56dp high in "
             "Material, 40dp in Fluent, one row in a terminal; 72dp, 56dp and two rows with `supportingText`.");
    type.fillsWidth(); // an unset width fills
    type.property("text", &ListItem::text, &ListItem::setText)
        .doc("The headline (`bodyLarge`). The positional value: `ListItem { \"Inbox\" }`.")
        .property("supportingText", &ListItem::supportingText, &ListItem::setSupportingText)
        .doc("A second line; makes the item two-line.")
        .property("spans", &ListItem::spans, &ListItem::setSpans)
        .doc("The headline as parts with a look of their own, in place of `text`: strings and tables such as "
             "`{ \"3\", bold = true }` (a `TextSpan`, as a `Text`'s `spans`). Cut with an ellipsis as the headline. "
             "A link in it looks like one, but a click is the item's. Empty (default): `text`.")
        .property("supportingSpans", &ListItem::supportingSpans, &ListItem::setSupportingSpans)
        .doc("The second line as parts, in place of `supportingText` (as `spans`); makes the item two-line.")
        .property("icon", &ListItem::icon, &ListItem::setIcon)
        .doc("A leading icon's name; `\"\"` for none.")
        .property("trailingText", &ListItem::trailingText, &ListItem::setTrailingText)
        .doc("A trailing label (`labelSmall`). The headline is cut with an ellipsis before it; below 64dp of "
             "headline the trailing text is cut too, then dropped.")
        .property("trailingIcon", &ListItem::trailingIcon, &ListItem::setTrailingIcon)
        .doc("A trailing icon's name; `\"\"` for none. With an `onTrailingClicked` it is a button of its own.")
        .property("selected", &ListItem::selected, &ListItem::setSelected)
        .doc("The selected look.")
        .defaultProperty("text")
        .signal<>("onClicked")
        .doc("Called when the item is clicked (not its trailing button).")
        .signal<>("onTrailingClicked")
        .doc("Called when the `trailingIcon` is clicked. A handler in the table makes the icon a button of its own, "
             "with its hover, its focus ring and its Tab stop after the item's; without one it is a part of the "
             "item.");
}

ListItemOptions ListItem::options(const Frame& frame) const {
    ListItemOptions o;
    o.headline = m_text;
    o.supporting = m_supportingText;
    if (m_spans) {
        m_spans->line.setCharacters(frame.characters());
        o.headline = m_spans->line.plain();
        o.headlineSpans = &m_spans->line;
    }
    if (m_supportingSpans) {
        m_supportingSpans->line.setCharacters(frame.characters());
        o.supporting = m_supportingSpans->line.plain();
        o.supportingSpans = &m_supportingSpans->line;
    }
    return o;
}

void ListItem::render(Frame& frame) {
    ListItemOptions o = options(frame);
    o.leadingIcon = appIcon(m_icon);
    o.trailingText = m_trailingText;
    o.trailingIcon = appIcon(m_trailingIcon);
    o.trailingButton = frame.node().has("onTrailingClicked");
    o.selected = m_selected;
    o.width = frame.size("width");
    const ListItemResult res = [&] {
        const key_pane::RowScope row{m_selected};
        return skin().listItem("##li", o);
    }();
    if (!res.trailing.empty())
        frame.recordRect({res.trailing.x, res.trailing.y}, {res.trailing.width, res.trailing.height}, "trailing");
    if (res.clicked) emit("onClicked");
    if (res.trailingClicked) emit("onTrailingClicked");
}

const std::string& ListItem::text() const { return m_text; }
void ListItem::setText(std::string text) { m_text = std::move(text); }
const std::string& ListItem::supportingText() const { return m_supportingText; }
void ListItem::setSupportingText(std::string text) { m_supportingText = std::move(text); }
const std::vector<text::TextSpan>& ListItem::spans() const {
    static const std::vector<text::TextSpan> none;
    return m_spans ? m_spans->spans : none;
}
void ListItem::setSpans(std::vector<text::TextSpan> spans) { setParts(m_spans, std::move(spans)); }
const std::vector<text::TextSpan>& ListItem::supportingSpans() const {
    static const std::vector<text::TextSpan> none;
    return m_supportingSpans ? m_supportingSpans->spans : none;
}
void ListItem::setSupportingSpans(std::vector<text::TextSpan> spans) { setParts(m_supportingSpans, std::move(spans)); }
void ListItem::setParts(std::unique_ptr<Parts>& parts, std::vector<text::TextSpan> spans) {
    if (spans.empty()) {
        parts.reset();
        return;
    }
    if (!parts) parts = std::make_unique<Parts>();
    parts->spans = spans;
    parts->line.set(std::move(spans));
}
const std::string& ListItem::icon() const { return m_icon; }
void ListItem::setIcon(std::string icon) { m_icon = std::move(icon); }
const std::string& ListItem::trailingText() const { return m_trailingText; }
void ListItem::setTrailingText(std::string text) { m_trailingText = std::move(text); }
const std::string& ListItem::trailingIcon() const { return m_trailingIcon; }
void ListItem::setTrailingIcon(std::string icon) { m_trailingIcon = std::move(icon); }
bool ListItem::selected() const { return m_selected; }
void ListItem::setSelected(bool selected) { m_selected = selected; }

std::optional<ImVec2> ListItem::intrinsicSize(const Frame& frame, float maxWidth) {
    ListItemOptions o = options(frame);
    o.width = frame.widthIn(maxWidth);
    return skin().listItemSize(o);
}

} // namespace imlui
