// The props of the stacking containers that Renderer::renderStack (Frame::renderStack, Frame::stackSize) reads from
// the element table of every element it stacks the children of: `spacing`, `align` and `cull`; and the `justify` of
// Row and Column (Justify, distribute()). A type that stacks its
// children and doesn't declare `spacing` and `align` itself (Window, Dialog, Section, Tab, ...) declares them with
// stackProps(): `spacing` and `cull` raw (TypeBuilder::rawProperty, for the Lua definitions), `align` as a typed
// property held by StackAlign, so the sync reports a name that isn't an Align once (when the field changes, like any
// property's), as it does for Column's. The templates live in the interface (CODE_STYLE); StackAlign is their
// part of the element.
export module imlui.ui.elements.stack_props;

import std;

import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.enum_names;
import imlui.ui.props;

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
/// Renderer::renderStack places the children by the table's field (Renderer::stackAlign), which reads the same.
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

} // namespace imlui
