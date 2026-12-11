// Separator: a Divider, or with `text` a titleSmall heading followed by a rule, as a typed element.
export module imlui.ui.elements.separator;

import std;

import imgui;
import imlui.theme.typography;
import imlui.skin;
import imlui.theme.font_scope;
import imlui.ui.elements.divider;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.runtime.layout_box;
import imlui.widgets.labels;

export namespace imlui {

/// A Divider with an optional label: with text, the text in titleSmall onSurfaceVariant followed by a rule.
///
/// Props:   Divider's, and text = "" (positional; the insets and `vertical` apply to the plain rule only)
class Separator final : public Divider {
public:
    static void declare(TypeBuilder<Separator>& type);

    void render(Frame& frame) override;
    /// A plain rule's (Divider); none with a text: that fills the layout box's width.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);

private:
    std::string m_text;
};

} // namespace imlui

module :private;

namespace imlui {

void Separator::declare(TypeBuilder<Separator>& type) {
    type.doc("A `Divider` with an optional label: with `text`, the text in `titleSmall` `onSurfaceVariant` "
             "followed by a rule.\n"
             "`Separator { \"Advanced\" }` sets `text`. Without text, a plain `Divider`.")
        .extends<Divider>()
        .docMember("inset", "The start inset (dp) of the plain rule; not applied with `text`.")
        .docMember("insetEnd", "The end inset (dp) of the plain rule; not applied with `text`.")
        .docMember("vertical", "A vertical plain rule (`Divider`'s); not applied with `text`.")
        // A labeled one fills the width across, vertical or not (`vertical` is the plain rule's).
        .fillsWidthWhen([](const Separator& s) { return !s.vertical() || !s.text().empty(); });
    type.property("text", &Separator::text, &Separator::setText)
        .doc("The label; `\"\"`: a plain rule. The positional value: `Separator { \"Advanced\" }`.")
        .defaultProperty("text");
}

void Separator::render(Frame& frame) {
    if (m_text.empty()) {
        Divider::render(frame);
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
    ImGui::SeparatorText(widgets::imguiText(m_text).c_str()); // verbatim: ImGui's would end it at a "##"
    window->WorkRect.Max.x = workRight;
    ImGui::PopStyleColor();
}

const std::string& Separator::text() const { return m_text; }
void Separator::setText(std::string text) { m_text = std::move(text); }

std::optional<ImVec2> Separator::intrinsicSize(const Frame& frame, float maxWidth) {
    if (m_text.empty()) return Divider::intrinsicSize(frame, maxWidth);
    return std::nullopt;
}

} // namespace imlui
