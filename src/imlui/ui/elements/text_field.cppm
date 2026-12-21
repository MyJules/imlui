// TextField: the Material 3 text field (filled or outlined), as a typed element. TextArea
// (imlui.ui.elements.text_area) is the multi-line subclass.
export module imlui.ui.elements.text_field;

import std;

import imgui;
import imlui.controls;
import imlui.lua.errors;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.enum_names;
import imlui.runtime.keyboard_reveal;
import imlui.theme.icons;

export namespace imlui {

/// A Material text field with a floating label (TextArea extends it, multi-line).
///
/// Props:   text = "", label = "", icon = "", trailingIcon = "", supportingText = "",
///          variant = "filled" ("outlined"), password = false, readOnly = false, error = false, required = false,
///          labelPosition = "top" ("side"), inputType = "text", capitalize = unset, autocorrect = unset (the
///          on-screen keyboard);
///          single-line only (not a TextArea's): placeholderText = "", imeAction = unset, arrowKeys = false
/// Raw:     width, height (TextArea only)
/// Signals: onTextChanged(self, text), onTrailingClicked(self), onCanceled(self); single-line only:
///          onAccepted(self, text), onArrowPressed(self, direction)
/// Two-way: text
class TextField : public Element {
public:
    static void declare(TypeBuilder<TextField>& type);

    void render(Frame& frame) override;
    /// Its width (natural 280dp, fixed, or a fill of `maxWidth`), the field (a TextArea: `height`, else 120dp) and its
    /// supporting text. None for a fill height.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);
    [[nodiscard]] const std::string& label() const;
    void setLabel(std::string label);
    [[nodiscard]] const std::string& placeholderText() const;
    void setPlaceholderText(std::string text);
    [[nodiscard]] const std::string& icon() const;
    void setIcon(std::string icon);
    [[nodiscard]] const std::string& trailingIcon() const;
    void setTrailingIcon(std::string icon);
    [[nodiscard]] const std::string& supportingText() const;
    void setSupportingText(std::string text);
    [[nodiscard]] FieldVariant variant() const;
    void setVariant(FieldVariant variant);
    [[nodiscard]] bool password() const;
    void setPassword(bool password);
    [[nodiscard]] bool readOnly() const;
    void setReadOnly(bool readOnly);
    [[nodiscard]] bool error() const;
    void setError(bool error);
    [[nodiscard]] bool required() const;
    void setRequired(bool required);
    [[nodiscard]] LabelPosition labelPosition() const;
    void setLabelPosition(LabelPosition position);
    [[nodiscard]] bool multiline() const;
    /// The on-screen keyboard's type (a number pad, an e-mail keyboard...).
    [[nodiscard]] keyboard::InputType inputType() const;
    void setInputType(keyboard::InputType type);
    /// Unset: the keyboard's default for the type (sentences for text).
    [[nodiscard]] std::optional<keyboard::Capitalize> capitalize() const;
    void setCapitalize(std::optional<keyboard::Capitalize> capitalize);
    /// Unset: on for text, off for the other types and passwords.
    [[nodiscard]] std::optional<bool> autocorrect() const;
    void setAutocorrect(std::optional<bool> autocorrect);
    /// The keyboard's action key; unset: the keyboard's own.
    [[nodiscard]] std::optional<keyboard::ImeAction> imeAction() const;
    void setImeAction(std::optional<keyboard::ImeAction> action);
    /// The plain arrow keys go to onArrowPressed instead of the caret (single-line only).
    [[nodiscard]] bool arrowKeys() const;
    void setArrowKeys(bool on);

protected:
    /// The members a TextArea has too: all but the single-line ones (placeholderText, imeAction, arrowKeys,
    /// onAccepted, onArrowPressed).
    static void declareShared(TypeBuilder<TextField>& type);

    bool m_multiline = false;

private:
    std::string m_text;
    bool m_scriptSet = false; ///< setText changed m_text since the last render: the field being edited reloads it
    std::string m_label;
    std::string m_placeholderText;
    std::string m_icon;
    std::string m_trailingIcon;
    std::string m_supportingText;
    FieldVariant m_variant = FieldVariant::Filled;
    bool m_password = false;
    bool m_readOnly = false;
    bool m_error = false;
    FieldOptions m_field;
    keyboard::Options m_keyboard;
    bool m_arrowKeys = false;
};

} // namespace imlui

module :private;

namespace imlui {

void TextField::declare(TypeBuilder<TextField>& type) {
    type.doc("A single-line text field with a label, editing `text` (two-way). Clicking anywhere in the container "
             "(but the trailing icon) focuses the input. `TextArea` is the multi-line one.\n"
             "Natural size: fills the width (`width`, raw); 56dp high in Material; 32dp in Fluent and one row in a "
             "terminal, with a line above for a `label`, plus the supporting text.");
    declareShared(type);
    type.property("placeholderText", &TextField::placeholderText, &TextField::setPlaceholderText)
        .doc("A hint, shown while the field is focused and empty (always while empty if there's no `label`).")
        .property("imeAction", &TextField::imeAction, &TextField::setImeAction)
        .doc("A phone keyboard's action key, which accepts the field (`onAccepted`) as Enter does: `\"done\"`, "
             "`\"search\"`, `\"go\"`, `\"send\"` (the field stops being edited and the keyboard goes down) or "
             "`\"next\"` (the next text field takes the focus, and the keyboard stays up; Enter does that on a desktop "
             "too). Unset: the keyboard's own.")
        .signal<std::string>("onAccepted", {"text"})
        .doc("Called when Enter (a phone keyboard's action key) is pressed, with the `text`.")
        .property("arrowKeys", &TextField::arrowKeys, &TextField::setArrowKeys)
        .doc("The plain arrow keys (no modifier) call `onArrowPressed` while the field is edited, instead of moving "
             "the caret or the keyboard focus: a search field that moves the selection in the results under it. "
             "Home, End, and the arrows with Shift or Ctrl still move the caret. Single-line only.")
        .signal<std::string>("onArrowPressed", {"direction"})
        .doc("With `arrowKeys`: called when an arrow key is pressed, and again as it repeats, with `\"left\"`, "
             "`\"right\"`, `\"up\"` or `\"down\"`.");
}

void TextField::declareShared(TypeBuilder<TextField>& type) {
    type.fillsWidth(); // an unset width fills
    type.property("text", &TextField::text, &TextField::setText)
        .doc("**Two-way.** The content.")
        .property("label", &TextField::label, &TextField::setLabel)
        .doc("The floating label.")
        .property("icon", &TextField::icon, &TextField::setIcon)
        .doc("The icon's name, at the start of the field; `\"\"` for none.")
        .property("trailingIcon", &TextField::trailingIcon, &TextField::setTrailingIcon)
        .doc("A trailing icon's name, clickable (`onTrailingClicked`); `\"\"` for none.")
        .property("supportingText", &TextField::supportingText, &TextField::setSupportingText)
        .doc("Helper text below the field, error-colored while `error` is set.")
        .property("variant", &TextField::variant, &TextField::setVariant)
        .doc("`\"filled\"` (default) or `\"outlined\"`.")
        .property("password", &TextField::password, &TextField::setPassword)
        .doc("Masks the input and adds a visibility toggle as the trailing icon, unless `trailingIcon` is set.")
        .property("readOnly", &TextField::readOnly, &TextField::setReadOnly)
        .doc("The text can't be edited (it can still be selected).")
        .property("error", &TextField::error, &TextField::setError)
        .doc("The error colors.")
        .property("required", &TextField::required, &TextField::setRequired)
        .doc("Marks the field as required: an asterisk after the `label` (Fluent: v9's red one). Only the look: "
             "imlui doesn't check the value.")
        .property("labelPosition", &TextField::labelPosition, &TextField::setLabelPosition)
        .doc("`\"top\"` (default) or `\"side\"`: Fluent puts the `label` at the left, in a column a third of the "
             "field's width, the control and its text in the rest (v9's horizontal Field). Material keeps its label "
             "in the field and ignores it.")
        .property("inputType", &TextField::inputType, &TextField::setInputType)
        .doc("The kind of text, which picks a phone's on-screen keyboard: `\"text\"` (default), `\"number\"` (a "
             "number pad), `\"decimal\"` (with a decimal point and a minus key), `\"email\"`, `\"url\"` or "
             "`\"phone\"`. With `password` it is a password keyboard (a PIN pad for the number types). Only a hint "
             "for the keyboard: what is typed isn't checked, and a desktop ignores it.")
        .property("capitalize", &TextField::capitalize, &TextField::setCapitalize)
        .doc("Which letters a phone's keyboard capitalizes: `\"none\"`, `\"sentences\"`, `\"words\"` or "
             "`\"characters\"`. Unset: sentences for `\"text\"`, none for the other types and passwords.")
        .property("autocorrect", &TextField::autocorrect, &TextField::setAutocorrect)
        .doc("Whether a phone's keyboard corrects and suggests words. Unset: on for `\"text\"`, off for the other "
             "types and passwords.")
        .signal<std::string>("onTextChanged", {"text"})
        .doc("Called on every edit, with the new `text` (after it was written back).")
        .signal<>("onCanceled")
        .doc("Called when Escape is pressed while the field is edited, after the editing ended and the `text` went back "
             "to what it was when it began. The field takes that Escape: a `Shortcut { \"Escape\" }` doesn't see it.")
        .signal<>("onTrailingClicked")
        .doc("Called when the trailing icon is clicked (the password visibility toggle too).");
}

void TextField::render(Frame& frame) {
    TextFieldOptions o;
    o.label = m_label;
    o.placeholder = m_placeholderText;
    o.leadingIcon = appIcon(m_icon);
    o.trailingIcon = appIcon(m_trailingIcon);
    o.supporting = m_supportingText;
    o.outlined = m_variant == FieldVariant::Outlined;
    o.password = m_password;
    o.multiline = m_multiline;
    o.readOnly = m_readOnly;
    o.error = m_error;
    o.field = m_field;
    o.keyboard = m_keyboard;
    o.arrowKeys = m_arrowKeys;
    o.showEnd = frame.node().has("__showEnd"); // internal: the file picker's path
    o.width = frame.size("width");
    o.height = frame.resolvedHeight(0.0f);
    // The field edits m_text in place, not a copy of it made every frame (a long text, many fields): the input (imlui's
    // text editor; ImGui's InputTextMultiline for a TextArea, growing it through the resize callback) writes it only on
    // an edit, which `changed` reports, and the skins' text fields run no Lua, so nothing else touches m_text during
    // the call. Lua runs after it: notify() and the signals (a handler may set `text` again; setText assigns m_text,
    // and the field shows it on the next frame).
    // A text set by the script while the field is edited is reloaded into the input's copy, or the input would write
    // its own back as an edit on every frame (and the script's text would show only once the editing ended).
    o.reload = m_scriptSet ? FieldReload::KeepCaret : FieldReload::None;
    m_scriptSet = false;
    const TextFieldResult res = skin().textField("##tf", m_text, o);
    // Being typed in: the whole field stays in view above the on-screen keyboard (imlui.runtime.keyboard_reveal).
    if (res.active) keyboard::fieldBounds(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    if (res.changed) notify("text"); // writes the text back and emits onTextChanged(text)
    switch (res.arrow) {
    case ArrowKey::Left: emit("onArrowPressed", std::string{"left"}); break;
    case ArrowKey::Right: emit("onArrowPressed", std::string{"right"}); break;
    case ArrowKey::Up: emit("onArrowPressed", std::string{"up"}); break;
    case ArrowKey::Down: emit("onArrowPressed", std::string{"down"}); break;
    case ArrowKey::None: break;
    }
    if (res.accepted) emit("onAccepted", m_text);
    if (res.canceled) emit("onCanceled");
    if (res.trailingClicked) emit("onTrailingClicked");
}

const std::string& TextField::text() const { return m_text; }
void TextField::setText(std::string text) {
    // The same text again (a binding's sync, the two-way write-back) isn't a change: one that was typed isn't reloaded.
    // ImGui's multi-line input takes the text as a C string: it shows what comes before a NUL character, and the first
    // edit wrote that over the whole text, without a word. Left out here, so `text` is what the field shows.
    if (const std::size_t nul = text.find('\0'); nul != std::string::npos) {
        luaui::reportError("TextField: `text` has a NUL character (\"\\0\"): the text from it on is left out");
        text.resize(nul);
    }
    if (text == m_text) return;
    m_text = std::move(text);
    m_scriptSet = true;
}
const std::string& TextField::label() const { return m_label; }
void TextField::setLabel(std::string label) { m_label = std::move(label); }
const std::string& TextField::placeholderText() const { return m_placeholderText; }
void TextField::setPlaceholderText(std::string text) { m_placeholderText = std::move(text); }
const std::string& TextField::icon() const { return m_icon; }
void TextField::setIcon(std::string icon) { m_icon = std::move(icon); }
const std::string& TextField::trailingIcon() const { return m_trailingIcon; }
void TextField::setTrailingIcon(std::string icon) { m_trailingIcon = std::move(icon); }
const std::string& TextField::supportingText() const { return m_supportingText; }
void TextField::setSupportingText(std::string text) { m_supportingText = std::move(text); }
FieldVariant TextField::variant() const { return m_variant; }
void TextField::setVariant(FieldVariant variant) { m_variant = variant; }
bool TextField::password() const { return m_password; }
void TextField::setPassword(bool password) { m_password = password; }
bool TextField::readOnly() const { return m_readOnly; }
void TextField::setReadOnly(bool readOnly) { m_readOnly = readOnly; }
bool TextField::error() const { return m_error; }
void TextField::setError(bool error) { m_error = error; }
bool TextField::required() const { return m_field.required; }
void TextField::setRequired(bool required) { m_field.required = required; }
LabelPosition TextField::labelPosition() const { return m_field.labelPosition; }
void TextField::setLabelPosition(LabelPosition position) { m_field.labelPosition = position; }
bool TextField::multiline() const { return m_multiline; }
keyboard::InputType TextField::inputType() const { return m_keyboard.type; }
void TextField::setInputType(keyboard::InputType type) { m_keyboard.type = type; }
std::optional<keyboard::Capitalize> TextField::capitalize() const { return m_keyboard.capitalize; }
void TextField::setCapitalize(std::optional<keyboard::Capitalize> capitalize) { m_keyboard.capitalize = capitalize; }
std::optional<bool> TextField::autocorrect() const { return m_keyboard.autocorrect; }
void TextField::setAutocorrect(std::optional<bool> autocorrect) { m_keyboard.autocorrect = autocorrect; }
std::optional<keyboard::ImeAction> TextField::imeAction() const { return m_keyboard.action; }
void TextField::setImeAction(std::optional<keyboard::ImeAction> action) { m_keyboard.action = action; }
bool TextField::arrowKeys() const { return m_arrowKeys; }
void TextField::setArrowKeys(bool on) { m_arrowKeys = on; }

std::optional<ImVec2> TextField::intrinsicSize(const Frame& frame, float maxWidth) {
    const float height = frame.size("height");
    if (height < 0) return std::nullopt; // fills a height known only where it renders
    TextFieldOptions o;
    o.label = m_label;
    o.trailingIcon = appIcon(m_trailingIcon);
    o.supporting = m_supportingText;
    o.outlined = m_variant == FieldVariant::Outlined;
    o.password = m_password;
    o.multiline = m_multiline;
    o.field = m_field;
    o.width = frame.widthIn(maxWidth);
    o.height = height;
    return skin().textFieldSize(o);
}

} // namespace imlui
