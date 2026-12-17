// The props of the stacking containers that imlui::renderStack (Frame::renderStack, Frame::stackSize) reads from
// the element table of every element it stacks the children of: `spacing`, `align` and `cull`; and the `justify` of
// Row and Column (Justify, distribute()). A type that stacks its
// children and doesn't declare `spacing` and `align` itself (Window, Dialog, Section, Tab, ...) declares them with
// stackProps(): `spacing` and `cull` raw (TypeBuilder::rawProperty, for the Lua definitions), `align` as a typed
// property held by StackAlign, so the sync reports a name that isn't an Align once (when the field changes, like any
// property's), as it does for Column's. The templates live in the interface (CODE_STYLE); StackAlign is their
// part of the element.
//
// And the padding the layout containers share (Column, Row, Box, Grid, Card, ScrollView, ListView): `padding` and the
// four sides (Padding, paddingProps()), with the same meaning in each. The element's own size (fixed, fill or
// natural) includes the padding; its children fill, align and wrap within what is left, and a fill height ends at the
// bottom padding. A container laid out in the window it is in pads its content with beginInlinePadding() and
// endInlinePadding() (Column, Grid) or places it inset itself (Row, Box); one that opens a child window pads it with
// the window's padding (imlui.widgets.window_padding: a Card's through the skin, a ScrollView's).
export module imlui.ui.elements.stack_props;

import std;

import imgui;
import imlui.controls;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.enum_names;
import imlui.types.props;
import imlui.runtime.layout_box;

export namespace imlui {

/// How a Row or a Column places its children in the length they leave free along it, while none fills it.
enum class Justify { Start, Center, End, SpaceBetween };

/// Where `justify` puts `count` children in the `free` length they leave.
struct Distribution {
    float offset = 0.0f;   ///< center / end: where the first child starts
    float extraGap = 0.0f; ///< spaceBetween: added to each gap
};
[[nodiscard]] Distribution distribute(Justify justify, float free, int count);

/// Declares raw `cull` (Renderer::Culling reads it): whether the children out of view are skipped.
template <class T>
TypeBuilder<T>& rawCullProp(TypeBuilder<T>& type) {
    return type.template rawProperty<bool>("cull").doc(
        "`false` renders every child, also those out of view. By default (`true`) a child out of view whose size is "
        "known is skipped and only its size is laid out (its bindings don't run); positions and the scroll range are "
        "the same either way. `ui.setCulling(false)` turns it off everywhere.");
}

/// The `align` of a type declared with stackProps(): a base of the element, holding the value its property syncs.
/// imlui::renderStack places the children by the table's field (imlui::stackAlign), which reads the same.
class StackAlign {
public:
    [[nodiscard]] Align align() const;
    void setAlign(Align align);

private:
    Align m_align = Align::Start;
};

/// Declares raw `spacing` and `cull` and the property `align` (StackAlign), for a type that stacks its children with
/// Frame::renderStack and doesn't declare `spacing` and `align` itself.
template <class T>
    requires std::derived_from<T, StackAlign>
TypeBuilder<T>& stackProps(TypeBuilder<T>& type) {
    type.template rawProperty<std::optional<double>>("spacing")
        .doc("The gap between visible children (dp). Unset: ImGui's item spacing.")
        .property("align", &StackAlign::align, &StackAlign::setAlign)
        .doc("Each child's horizontal position by its width: `\"start\"` (default), `\"center\"` or `\"end\"`. A "
             "child that fills isn't moved.");
    return rawCullProp(type);
}

/// A container's padding: `padding` on every side and the four sides overriding it on theirs (dp). A base of the
/// element, declared with paddingProps().
class Padding {
public:
    [[nodiscard]] float padding() const; ///< dp on every side
    void setPadding(float padding);
    /// One side's padding (dp); unset: `padding`.
    [[nodiscard]] std::optional<double> paddingLeft() const;
    void setPaddingLeft(std::optional<double> v);
    [[nodiscard]] std::optional<double> paddingTop() const;
    void setPaddingTop(std::optional<double> v);
    [[nodiscard]] std::optional<double> paddingRight() const;
    void setPaddingRight(std::optional<double> v);
    [[nodiscard]] std::optional<double> paddingBottom() const;
    void setPaddingBottom(std::optional<double> v);

    /// Each side's padding in dp (its own, else `padding`), at least 0.
    [[nodiscard]] Insets sides() const;
    /// sides() in pixels.
    [[nodiscard]] Insets insets(const Frame& frame) const;

protected:
    /// `padding` until a script sets it (a Card's 16).
    explicit Padding(float padding = 0.0f);

private:
    float m_padding;
    std::optional<double> m_paddingLeft, m_paddingTop, m_paddingRight, m_paddingBottom;
};

/// Declares `padding` (`defaultPadding` dp by default, as the element's Padding was made with) and the four sides.
template <class T>
    requires std::derived_from<T, Padding>
TypeBuilder<T>& paddingProps(TypeBuilder<T>& type, std::string_view defaultPadding) {
    return type.property("padding", &Padding::padding, &Padding::setPadding)
        .doc(std::format("The inset on every side (dp), {} by default. The element's size (fixed, fill or natural) "
                         "includes it; the children fill, align and wrap within what it leaves.",
                         defaultPadding))
        .property("paddingLeft", &Padding::paddingLeft, &Padding::setPaddingLeft)
        .doc("The left inset (dp). Unset: `padding`.")
        .property("paddingTop", &Padding::paddingTop, &Padding::setPaddingTop)
        .doc("The top inset (dp). Unset: `padding`.")
        .property("paddingRight", &Padding::paddingRight, &Padding::setPaddingRight)
        .doc("The right inset (dp). Unset: `padding`.")
        .property("paddingBottom", &Padding::paddingBottom, &Padding::setPaddingBottom)
        .doc("The bottom inset (dp). Unset: `padding`.");
}

/// Starts the content of a container laid out in the window it is in (a Column's, a Grid's) `in` (pixels) in from the
/// cursor, its top-left: past the left padding (an indent) and the top one (on a whole pixel). Returns where the
/// content starts. Nothing without padding. Pair with endInlinePadding().
ImVec2 beginInlinePadding(const Insets& in);
/// Ends beginInlinePadding(): the bottom padding below the content (the cursor is an item spacing below it), or below
/// the top padding without content, as wide as from the container's `left` edge to the content's `right` one and the
/// padding past it, so that the container's group covers the padding on every side.
void endInlinePadding(const Insets& in, float left, float contentTop, float right);
/// Where a fill height in a container ends when the container has a bottom padding: the current box's bottom (else
/// the window's content region's) less that padding, from the container's top. None without one (the current box's).
[[nodiscard]] std::optional<float> paddedBottom(const Insets& in);

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::Justify> {
    static constexpr std::string_view name = "Justify";
    static constexpr std::string_view doc =
        "A Row's or Column's distribution of its children along it, in the length they leave (while none fills it).";
    static constexpr std::pair<imlui::Justify, std::string_view> values[] = {
        {imlui::Justify::Start, "start"},
        {imlui::Justify::Center, "center"},
        {imlui::Justify::End, "end"},
        {imlui::Justify::SpaceBetween, "spaceBetween"},
    };
};

module :private;

namespace imlui {

Distribution distribute(Justify justify, float free, int count) {
    switch (justify) {
    case Justify::Center: return {.offset = free * 0.5f};
    case Justify::End: return {.offset = free};
    case Justify::SpaceBetween: return {.extraGap = count > 1 ? free / static_cast<float>(count - 1) : 0.0f};
    case Justify::Start: break;
    }
    return {};
}

Align StackAlign::align() const { return m_align; }
void StackAlign::setAlign(Align align) { m_align = align; }

Padding::Padding(float padding) : m_padding{padding} {}
float Padding::padding() const { return m_padding; }
void Padding::setPadding(float padding) { m_padding = padding; }
std::optional<double> Padding::paddingLeft() const { return m_paddingLeft; }
void Padding::setPaddingLeft(std::optional<double> v) { m_paddingLeft = v; }
std::optional<double> Padding::paddingTop() const { return m_paddingTop; }
void Padding::setPaddingTop(std::optional<double> v) { m_paddingTop = v; }
std::optional<double> Padding::paddingRight() const { return m_paddingRight; }
void Padding::setPaddingRight(std::optional<double> v) { m_paddingRight = v; }
std::optional<double> Padding::paddingBottom() const { return m_paddingBottom; }
void Padding::setPaddingBottom(std::optional<double> v) { m_paddingBottom = v; }

Insets Padding::sides() const {
    // Not NaN, nor negative (a padding isn't a negative margin).
    const auto side = [&](const std::optional<double>& v) {
        return std::max(0.0f, v ? static_cast<float>(*v) : m_padding);
    };
    return {side(m_paddingLeft), side(m_paddingTop), side(m_paddingRight), side(m_paddingBottom)};
}

Insets Padding::insets(const Frame& frame) const {
    const Insets s = sides();
    return {frame.dp(s.left), frame.dp(s.top), frame.dp(s.right), frame.dp(s.bottom)};
}

ImVec2 beginInlinePadding(const Insets& in) {
    if (in.any()) {
        // The top padding: the children start `top` below. Not a Dummy `top - lineGap` high, which can't be negative
        // (a padding below the item spacing would pad by the spacing): an empty one starts a line (and ends a
        // SameLine), then the cursor moves to a whole pixel `top` below the container's top.
        const float top = ImGui::GetCursorScreenPos().y;
        ImGui::Dummy({0, 0});
        if (in.left > 0) ImGui::Indent(in.left);
        ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, std::trunc(top + in.top)});
    }
    return ImGui::GetCursorScreenPos();
}

void endInlinePadding(const Insets& in, float left, float contentTop, float right) {
    if (!in.any()) return;
    if (in.left > 0) ImGui::Unindent(in.left);
    const ImVec2 c = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({c.x, std::max(contentTop, c.y - ImGui::GetStyle().ItemSpacing.y)});
    ImGui::Dummy({right + in.right - left, in.bottom});
}

std::optional<float> paddedBottom(const Insets& in) {
    if (in.bottom <= 0) return std::nullopt;
    return ImGui::GetCursorScreenPos().y + layout::availableHeight() - in.bottom;
}

} // namespace imlui
