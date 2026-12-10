// Rectangle: a filled shape with rounded corners and an optional border, as a typed element. One ImGui item and at most
// two shapes on the window's draw list: no child window (a Card has one) and no skin, so it looks the same under every
// design, and many of them moving stay cheap.
export module imlui.ui.elements.rectangle;

import std;

import imgui;
import imlui.color;
import imlui.widgets;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;

export namespace imlui {

/// A filled rectangle. It takes no children (a Box puts some over it).
///
/// Props:   color = unset (primary), rounding = 0 (dp; at most half the smaller side: a pill, a circle),
///          borderWidth = 0 (dp, inside the size), borderColor = unset (outlineVariant)
/// Raw:     width, height (sizes: fixed, -1 fill, < -1 fill minus; unset or 0: nothing)
class Rectangle final : public Element {
public:
    static void declare(TypeBuilder<Rectangle>& type);

    void render(Frame& frame) override;
    /// Its width and height. None for a fill height.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::optional<Color>& color() const; ///< unset: primary
    void setColor(std::optional<Color> color);
    [[nodiscard]] float rounding() const; ///< dp, as set (drawn clamped to half the smaller side)
    void setRounding(float rounding);
    [[nodiscard]] float borderWidth() const; ///< dp
    void setBorderWidth(float borderWidth);
    [[nodiscard]] const std::optional<Color>& borderColor() const; ///< unset: outlineVariant
    void setBorderColor(std::optional<Color> borderColor);

private:
    std::optional<Color> m_color;
    float m_rounding = 0.0f;
    float m_borderWidth = 0.0f;
    std::optional<Color> m_borderColor;
};

} // namespace imlui

module :private;

namespace imlui {

void Rectangle::declare(TypeBuilder<Rectangle>& type) {
    type.doc("A filled rectangle with rounded corners and an optional border: a swatch, a bar, a dot, a background. "
             "Cheaper than a `Card`, and the same under every design.\n"
             "`width` and `height` (fixed, fill or fill minus, like every size) give its size; one that is unset or 0 "
             "is 0, and nothing shows. It takes no children: put them over it in a `Box`.\n"
             "`Rectangle { width = 12, height = 12, rounding = 6, color = \"error\" }` is a dot.")
        .property("color", &Rectangle::color, &Rectangle::setColor)
        .doc("The fill; unset: `primary`.")
        .property("rounding", &Rectangle::rounding, &Rectangle::setRounding)
        .doc("The corner radius (dp), at most half the smaller side: a large one gives a pill, or a circle.")
        .property("borderWidth", &Rectangle::borderWidth, &Rectangle::setBorderWidth)
        .doc("The border's width (dp), inside the size; 0 (default): no border.")
        .property("borderColor", &Rectangle::borderColor, &Rectangle::setBorderColor)
        .doc("The border's color; unset: `outlineVariant`.");
}

void Rectangle::render(Frame& frame) {
    const ImVec2 a = ImGui::GetCursorScreenPos();
    // Unset is 0, not a fill as a Card's width: a bar whose bound width comes to 0 (which reads as unset) is empty,
    // not full.
    const ImVec2 size{frame.resolvedWidth(), frame.resolvedHeight()};
    ImGui::Dummy(size);
    const float smaller = std::min(size.x, size.y);
    if (!(smaller > 0.0f)) return;

    const Color fill = m_color.value_or(frame.scheme().primary);
    const Color line = m_borderColor.value_or(frame.scheme().outlineVariant);
    const bool bordered = m_borderWidth > 0.0f && line.a > 0.0f;
    const ImVec2 b{a.x + size.x, a.y + size.y};
    const float radius = std::clamp(frame.dp(m_rounding), 0.0f, smaller * 0.5f);
    ImDrawList* dl = frame.drawList();
    if (!bordered) {
        draw::fillRoundRect(dl, a, b, radius, fill);
        return;
    }
    // Whole pixels, as strokeRoundRect() draws it: the fill starts where the border ends, so translucent colors don't
    // add up.
    const float stroke = std::max(1.0f, std::round(frame.dp(m_borderWidth)));
    if (stroke * 2.0f >= smaller) { // all border
        draw::fillRoundRect(dl, a, b, radius, line);
        return;
    }
    draw::fillRoundRect(dl, {a.x + stroke, a.y + stroke}, {b.x - stroke, b.y - stroke}, std::max(0.0f, radius - stroke),
                        fill);
    draw::strokeRoundRect(dl, a, b, radius, line, stroke);
}

std::optional<ImVec2> Rectangle::intrinsicSize(const Frame& frame, float maxWidth) {
    const float height = frame.size("height");
    if (height < 0.0f) return std::nullopt; // a fill height depends on where it renders
    return ImVec2{frame.widthIn(maxWidth), height};
}

const std::optional<Color>& Rectangle::color() const { return m_color; }
void Rectangle::setColor(std::optional<Color> color) { m_color = color; }
float Rectangle::rounding() const { return m_rounding; }
void Rectangle::setRounding(float rounding) { m_rounding = rounding; }
float Rectangle::borderWidth() const { return m_borderWidth; }
void Rectangle::setBorderWidth(float borderWidth) { m_borderWidth = borderWidth; }
const std::optional<Color>& Rectangle::borderColor() const { return m_borderColor; }
void Rectangle::setBorderColor(std::optional<Color> borderColor) { m_borderColor = borderColor; }

} // namespace imlui
