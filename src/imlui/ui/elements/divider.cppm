// Divider: a 1dp rule (the skin's), horizontal or vertical, or with `text` a titleSmall heading followed by a rule, as
// a typed element.
module;

export module imlui.ui.elements.divider;

import std;

import imgui;
import imlui.widgets;
import imlui.widgets.labels;
import imlui.skin;
import imlui.theme.font_scope;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.props;
import imlui.types.type_builder;
import imlui.ui.enum_names;
import imlui.runtime.layout_box;

export namespace imlui {

/// A full-width 1dp outlineVariant rule, inset from the start / end; or, vertical, a 1dp wide one down its height,
/// inset from the top / bottom; or, with text, the text in titleSmall onSurfaceVariant followed by a rule.
///
/// Props:   text = "" (positional; with one, the insets and `orientation` don't apply), inset = 0, insetEnd = 0 (dp),
///          orientation = "horizontal" ("vertical")
/// Raw:     width (unset: the available width), height (vertical only; unset: verticalDividerHeightDp)
class Divider final : public Element {
public:
    static void declare(TypeBuilder<Divider>& type);

    void render(Frame& frame) override;
    /// The width it fills (or its `width`), 1dp high; vertical: 1dp wide, its `height` high (none for a fill height,
    /// which depends on where it renders). None with a text: that fills the layout box's width.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);
    [[nodiscard]] float inset() const; ///< dp
    void setInset(float inset);
    [[nodiscard]] float insetEnd() const; ///< dp
    void setInsetEnd(float insetEnd);
    [[nodiscard]] Orientation orientation() const;
    void setOrientation(Orientation orientation);

    /// A vertical divider's height when `height` is unset (dp).
    static constexpr float verticalDividerHeightDp = 24.0f;

private:
    /// A plain vertical rule: vertical, without a text.
    [[nodiscard]] bool verticalRule() const;

    std::string m_text;
    std::string m_shownText; ///< widgets::imguiText(m_text), made when it is set
    float m_inset = 0.0f;
    float m_insetEnd = 0.0f;
    Orientation m_orientation = Orientation::Horizontal;
};

} // namespace imlui

module :private;

namespace imlui {

void Divider::declare(TypeBuilder<Divider>& type) {
    type.doc("A 1dp `outlineVariant` horizontal rule, e.g. between menu items or list sections; with `orientation = "
             "\"vertical\"`, a vertical one, e.g. between the items of a `Row`; with `text`, a label in `titleSmall` "
             "`onSurfaceVariant` followed by a rule. `Divider { \"Advanced\" }` sets `text`.\n"
             "Natural size: the available width (unless `width` is set), 1dp high; vertical: 1dp wide, `height` high "
             "(unset: 24dp).")
        // An unset width fills, across; a labeled one too, whatever its orientation.
        .fillsWidthWhen([](const Divider& d) { return !d.verticalRule(); });
    type.property("text", &Divider::text, &Divider::setText)
        .doc("The label; `\"\"`: a plain rule. The positional value: `Divider { \"Advanced\" }`. With a text, the "
             "insets and `orientation` don't apply.")
        .property("inset", &Divider::inset, &Divider::setInset)
        .doc("The start inset (dp); vertical: the top one.")
        .property("insetEnd", &Divider::insetEnd, &Divider::setInsetEnd)
        .doc("The end inset (dp); vertical: the bottom one.")
        .property("orientation", &Divider::orientation, &Divider::setOrientation)
        .doc("`\"horizontal\"` (default) or `\"vertical\"`: a rule 1dp wide down its `height` (fixed or \"fill\"; "
             "unset: 24dp; `width` doesn't apply). "
             "`Row { Text { \"A\" }, Divider { orientation = \"vertical\", height = 20 }, Text { \"B\" } }`.")
        .defaultProperty("text");
}

void Divider::render(Frame& frame) {
    if (m_text.empty()) {
        if (m_orientation == Orientation::Vertical) {
            skin().verticalDivider(m_inset, m_insetEnd, frame.resolvedHeight(frame.dp(verticalDividerHeightDp)));
            return;
        }
        skin().divider(m_inset, m_insetEnd, frame.resolvedWidth());
        return;
    }
    const FontScope font{TextStyle::TitleSmall};
    ImGui::PushStyleColor(ImGuiCol_Text, skin().separatorTextColor().vec4());
    // ImGui lays out the rule, and reports its item, to the window's work rect: end it at the layout box's edge. Not
    // only for the look: a window that may scroll sideways (a ScrollView) keeps its work rect as wide as last frame's
    // content, so a rule reaching the work rect's edge would hold the content at a width it once had, past the view
    // (a horizontal scrollbar that never leaves once the view narrowed or a vertical scrollbar appeared).
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const float workRight = window->WorkRect.Max.x;
    window->WorkRect.Max.x = std::max(ImGui::GetCursorScreenPos().x, std::min(workRight, layout::boxRight()));
    ImGui::SeparatorText(m_shownText.c_str()); // verbatim: ImGui's would end it at a "##"
    window->WorkRect.Max.x = workRight;
    ImGui::PopStyleColor();
}

const std::string& Divider::text() const { return m_text; }
void Divider::setText(std::string text) {
    m_text = std::move(text);
    m_shownText = widgets::imguiText(m_text);
}
float Divider::inset() const { return m_inset; }
void Divider::setInset(float inset) { m_inset = inset; }
float Divider::insetEnd() const { return m_insetEnd; }
void Divider::setInsetEnd(float insetEnd) { m_insetEnd = insetEnd; }
Orientation Divider::orientation() const { return m_orientation; }
void Divider::setOrientation(Orientation orientation) { m_orientation = orientation; }
bool Divider::verticalRule() const { return m_orientation == Orientation::Vertical && m_text.empty(); }

std::optional<ImVec2> Divider::intrinsicSize(const Frame& frame, float maxWidth) {
    if (!m_text.empty()) return std::nullopt;
    if (m_orientation == Orientation::Vertical) {
        // Fixed or unset; a fill height depends on where it renders.
        const float h = frame.size("height");
        if (h < 0.0f) return std::nullopt;
        return skin().verticalDividerSize(h > 0.0f ? h : frame.dp(verticalDividerHeightDp));
    }
    return skin().dividerSize(frame.widthIn(maxWidth));
}

} // namespace imlui
