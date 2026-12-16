// Icon: a Material Symbols glyph, as a typed element.
export module imlui.ui.elements.icon;

import std;

import imgui;
import imlui.color;
import imlui.widgets;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.theme.icons;

export namespace imlui {

/// An icon glyph, named by `icon`.
///
/// Props:   icon = "" (positional), size = 24 (dp), color = unset (onSurfaceVariant)
class Icon final : public Element {
public:
    static void declare(TypeBuilder<Icon>& type);

    void render(Frame& frame) override;
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    /// The icon's name, looked up in the icon packs (appIcon).
    [[nodiscard]] const std::string& icon() const;
    void setIcon(std::string icon);
    [[nodiscard]] float size() const; ///< dp
    void setSize(float size);
    [[nodiscard]] const std::optional<Color>& color() const;
    void setColor(std::optional<Color> color);

private:
    std::string m_icon;
    float m_size = 24.0f;
    std::optional<Color> m_color;
};

} // namespace imlui

module :private;

namespace imlui {

void Icon::declare(TypeBuilder<Icon>& type) {
    type.doc("An icon.\n"
             "`Icon { \"home\" }` sets `icon`. Natural size: a `size` square.")
        .property("icon", &Icon::icon, &Icon::setIcon)
        .doc("The icon's name (`\"home\"`, `\"settings\"`, ...), looked up in the design's icon pack, then in the "
             "others the app links; `\"<pack>:<name>\"` is that pack's own (`\"material:home\"`, "
             "`\"fluent:dismiss\"`). The positional value: `Icon { \"home\" }`.")
        .property("size", &Icon::size, &Icon::setSize)
        .doc("The glyph's size (dp).")
        .property("color", &Icon::color, &Icon::setColor)
        .doc("The tint; unset: `onSurfaceVariant`.")
        .defaultProperty("icon");
}

void Icon::render(Frame&) { text::icon(appIcon(m_icon), m_size, m_color); }
std::optional<ImVec2> Icon::intrinsicSize(const Frame&, float) { return text::iconSize(m_size); }

const std::string& Icon::icon() const { return m_icon; }
void Icon::setIcon(std::string icon) { m_icon = std::move(icon); }
float Icon::size() const { return m_size; }
void Icon::setSize(float size) { m_size = size; }
const std::optional<Color>& Icon::color() const { return m_color; }
void Icon::setColor(std::optional<Color> color) { m_color = color; }

} // namespace imlui
