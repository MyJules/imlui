// Divider: a 1dp rule (the skin's), horizontal or vertical, as a typed element. Separator extends it with a text heading.
module;

export module imlui.ui.elements.divider;

import std;

import imgui;
import imlui.widgets;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;

export namespace imlui {

/// A full-width 1dp outlineVariant rule, inset from the start / end; or, `vertical`, a 1dp wide one down its height,
/// inset from the top / bottom.
///
/// Props:   inset = 0, insetEnd = 0 (dp), vertical = false
/// Raw:     width (unset: the available width), height (vertical only; unset: verticalDividerHeightDp)
class Divider : public Element {
public:
    static void declare(TypeBuilder<Divider>& type);

    void render(Frame& frame) override;
    /// The width it fills (or its `width`), 1dp high; vertical: 1dp wide, its `height` high (none for a fill height,
    /// which depends on where it renders).
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] float inset() const; ///< dp
    void setInset(float inset);
    [[nodiscard]] float insetEnd() const; ///< dp
    void setInsetEnd(float insetEnd);
    [[nodiscard]] bool vertical() const;
    void setVertical(bool vertical);

    /// A vertical divider's height when `height` is unset (dp).
    static constexpr float verticalDividerHeightDp = 24.0f;

private:
    float m_inset = 0.0f;
    float m_insetEnd = 0.0f;
    bool m_vertical = false;
};

} // namespace imlui

module :private;

namespace imlui {

void Divider::declare(TypeBuilder<Divider>& type) {
    type.doc("A 1dp `outlineVariant` horizontal rule, e.g. between menu items or list sections; with `vertical`, a "
             "vertical one, e.g. between the items of a `Row`.\n"
             "Natural size: the available width (unless `width` is set), 1dp high; vertical: 1dp wide, `height` high "
             "(unset: 24dp).")
        .fillsWidthWhen([](const Divider& d) { return !d.vertical(); }); // an unset width fills, across
    type.property("inset", &Divider::inset, &Divider::setInset)
        .doc("The start inset (dp); vertical: the top one.")
        .property("insetEnd", &Divider::insetEnd, &Divider::setInsetEnd)
        .doc("The end inset (dp); vertical: the bottom one.")
        .property("vertical", &Divider::vertical, &Divider::setVertical)
        .doc("A vertical rule, 1dp wide, down its `height` (fixed, fill or fill minus; unset: 24dp; `width` doesn't "
             "apply). `Row { Text { \"A\" }, Divider { vertical = true, height = 20 }, Text { \"B\" } }`.");
}

void Divider::render(Frame& frame) {
    if (m_vertical) {
        skin().verticalDivider(m_inset, m_insetEnd, frame.resolvedHeight(frame.dp(verticalDividerHeightDp)));
        return;
    }
    skin().divider(m_inset, m_insetEnd, frame.resolvedWidth());
}

float Divider::inset() const { return m_inset; }
void Divider::setInset(float inset) { m_inset = inset; }
float Divider::insetEnd() const { return m_insetEnd; }
void Divider::setInsetEnd(float insetEnd) { m_insetEnd = insetEnd; }
bool Divider::vertical() const { return m_vertical; }
void Divider::setVertical(bool vertical) { m_vertical = vertical; }

std::optional<ImVec2> Divider::intrinsicSize(const Frame& frame, float maxWidth) {
    if (m_vertical) {
        // Fixed or unset; a fill height depends on where it renders.
        const float h = frame.size("height");
        if (h < 0.0f) return std::nullopt;
        return skin().verticalDividerSize(h > 0.0f ? h : frame.dp(verticalDividerHeightDp));
    }
    return skin().dividerSize(frame.widthIn(maxWidth));
}

} // namespace imlui
