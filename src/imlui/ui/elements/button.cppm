// Button: the Material 3 common button, as a typed element.
export module imlui.ui.elements.button;

import std;

import imgui;
import imlui.controls;
import imlui.theme.font_face_scope;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.types.type_info;
import imlui.ui.enum_names;
import imlui.theme.icons;

export namespace imlui {

/// The Material 3 common button.
///
/// Props:   text = "" (positional), variant = "filled" ("tonal", "outlined", "text", "elevated", "fab"), icon = "",
///          font = "" (a font the theme declares for the label; see Text)
/// Raw:     width, height, menu (a Menu opened on click)
/// Signals: onClicked(self)
class Button final : public Element {
public:
    static void declare(TypeBuilder<Button>& type);

    void render(Frame& frame) override;
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);
    [[nodiscard]] ButtonVariant variant() const;
    void setVariant(ButtonVariant variant);
    [[nodiscard]] const std::string& icon() const; ///< optional leading Material icon
    void setIcon(std::string icon);
    [[nodiscard]] const std::string& font() const; ///< the label's font (see Text::font)
    void setFont(std::string font);

private:
    std::string m_text;
    std::string m_labelId = Frame::labelId("", "btn"); ///< `m_text###btn`, rebuilt when it changes
    ButtonVariant m_variant = ButtonVariant::Filled;
    std::string m_icon;
    std::string m_font;
};

} // namespace imlui

module :private;

namespace imlui {

void Button::declare(TypeBuilder<Button>& type) {
    type.doc("A button: a label with an optional leading icon, in one of the emphasis `variant`s.\n"
             "`Button { \"OK\" }` sets `text`.\n"
             "Natural size: as wide as the label, 40dp high in Material, 32dp in Fluent, one row in a terminal (a FAB "
             "56dp, 48dp, one row).")
        .property("text", &Button::text, &Button::setText)
        .doc("The label (`labelLarge`). The positional value: `Button { \"OK\" }`.")
        .property("variant", &Button::variant, &Button::setVariant)
        .doc("How much it stands out: `\"filled\"` (default), `\"tonal\"`, `\"outlined\"`, `\"text\"`, `\"elevated\"` "
             "or `\"fab\"` (a floating action button: a square with an empty `text`, else an extended one).")
        .property("icon", &Button::icon, &Button::setIcon)
        .doc("A leading icon's name; `\"\"` for none.")
        .property("font", &Button::font, &Button::setFont)
        .doc("A font the theme declares (`\"mono\"`, `\"medium\"`, ...) for the label, as on `Text`; `\"\"`: the "
             "style's own face.")
        .defaultProperty("text")
        .signal<>("onClicked")
        .doc("Called when the button is clicked.");
    type.rawProperty("menu", "Element|false", RawRead::ValueOnly)
        .doc("A `Menu { ... }` opened under the button on a click, as an anchored dropdown (at least 112dp wide).");
}

void Button::render(Frame& frame) {
    const std::string& label = m_labelId;
    bool clicked = false;
    {
        FontFaceScope face{m_font};
        clicked =
            skin().button(label.c_str(), m_variant, {frame.size("width"), frame.resolvedHeight(0.0f)}, appIcon(m_icon));
    }
    if (clicked) emit("onClicked");
    frame.attachMenu(clicked);
}

std::optional<ImVec2> Button::intrinsicSize(const Frame& frame, float maxWidth) {
    // A fill width is resolved against `maxWidth` (it is at least the button's minimum); a fill height depends on
    // where it renders.
    const float h = frame.size("height");
    if (h < 0.0f) return std::nullopt;
    const std::string& label = m_labelId;
    FontFaceScope face{m_font};
    return skin().buttonSize(label.c_str(), m_variant, {frame.widthIn(maxWidth), h}, appIcon(m_icon));
}

const std::string& Button::text() const { return m_text; }
void Button::setText(std::string text) {
    m_text = std::move(text);
    m_labelId = Frame::labelId(m_text, "btn");
}
ButtonVariant Button::variant() const { return m_variant; }
void Button::setVariant(ButtonVariant variant) { m_variant = variant; }
const std::string& Button::icon() const { return m_icon; }
void Button::setIcon(std::string icon) { m_icon = std::move(icon); }
const std::string& Button::font() const { return m_font; }
void Button::setFont(std::string font) { m_font = std::move(font); }

} // namespace imlui
