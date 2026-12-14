// TextField: the Material 3 text field (filled or outlined), as a typed element. TextArea
// (imlui.ui.elements.text_area) is the multi-line subclass.
export module imlui.ui.elements.text_field;

import std;

import imgui;
import imlui.controls;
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
/// Props:   text = "", label = "", placeholderText = "", leadingIcon = "", trailingIcon = "", supportingText = "",
///          variant = "filled" ("outlined"), password = false, echoMode = "normal" ("password"; "" is normal),
///          readOnly = false, error = false, required = false, horizontal = false, inputType = "text",
///          capitalize = unset, autocorrect = unset, imeAction = unset (the on-screen keyboard), arrowKeys = false
/// Raw:     width, height (TextArea only)
/// Signals: onTextChanged(self, text), onAccepted(self, text), onTrailingClicked(self), onCanceled(self),
///          onArrowPressed(self, direction)
/// Two-way: text
class TextField : public Element {
public:
    /// How the text shows: as typed, or masked.
    enum class EchoMode { Normal, Password };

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
    [[nodiscard]] const std::string& leadingIcon() const;
    void setLeadingIcon(std::string icon);
    [[nodiscard]] const std::string& trailingIcon() const;
    void setTrailingIcon(std::string icon);
    [[nodiscard]] const std::string& supportingText() const;
    void setSupportingText(std::string text);
    [[nodiscard]] FieldVariant variant() const;
    void setVariant(FieldVariant variant);
    [[nodiscard]] bool password() const;
    void setPassword(bool password);
    /// Password hides the text like `password = true`.
    [[nodiscard]] EchoMode echoMode() const;
    void setEchoMode(EchoMode mode);
    [[nodiscard]] bool readOnly() const;
    void setReadOnly(bool readOnly);
    [[nodiscard]] bool error() const;
    void setError(bool error);
    [[nodiscard]] bool required() const;
    void setRequired(bool required);
    [[nodiscard]] bool horizontal() const;
    void setHorizontal(bool horizontal);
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
    bool m_multiline = false;

private:
    std::string m_text;
    bool m_scriptSet = false; ///< setText changed m_text since the last render: the field being edited reloads it
    std::string m_label;
    std::string m_placeholderText;
    std::string m_leadingIcon;
    std::string m_trailingIcon;
    std::string m_supportingText;
    FieldVariant m_variant = FieldVariant::Filled;
    bool m_password = false;
    EchoMode m_echoMode = EchoMode::Normal;
    bool m_readOnly = false;
    bool m_error = false;
    FieldOptions m_field;
    keyboard::Options m_keyboard;
    bool m_arrowKeys = false;
};

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::TextField::EchoMode> {
    static constexpr std::string_view name = "EchoMode";
    static constexpr std::string_view doc = "How a TextField shows its text: as typed, or masked.";
    static constexpr std::pair<imlui::TextField::EchoMode, std::string_view> values[] = {
        {imlui::TextField::EchoMode::Normal, "normal"},
        {imlui::TextField::EchoMode::Password, "password"},
        {imlui::TextField::EchoMode::Normal, ""}, // the old default
    };
};

module :private;

namespace imlui {

void TextField::declare(TypeBuilder<TextField>& type) {
    type.doc("A single-line text field with a label, editing `text` (two-way). Clicking anywhere in the container "
             "(but the trailing icon) focuses the input. `TextArea` is the multi-line one.\n"
             "Natural size: fills the width (`width`, raw); 56dp high in Material; 32dp in Fluent and one row in a "
             "terminal, with a line above for a `label`, plus the supporting text.");
    type.fillsWidth(); // an unset width fills
    type.property("text", &TextField::text, &TextField::setText)
        .doc("**Two-way.** The content.")
        .property("label", &TextField::label, &TextField::setLabel)
        .doc("The floating label.")
        .property("placeholderText", &TextField::placeholderText, &TextField::setPlaceholderText)
        .doc("A hint, shown while the field is focused and empty (always while empty if there's no `label`).")
        .property("leadingIcon", &TextField::leadingIcon, &TextField::setLeadingIcon)
        .doc("A leading icon's name; `\"\"` for none.")
        .property("trailingIcon", &TextField::trailingIcon, &TextField::setTrailingIcon)
        .doc("A trailing icon's name, clickable (`onTrailingClicked`); `\"\"` for none.")
        .property("supportingText", &TextField::supportingText, &TextField::setSupportingText)
        .doc("Helper text below the field, error-colored while `error` is set.")
        .property("variant", &TextField::variant, &TextField::setVariant)
        .doc("`\"filled\"` (default) or `\"outlined\"`.")
        .property("password", &TextField::password, &TextField::setPassword)
        .doc("Masks the input and adds a visibility toggle as the trailing icon, unless `trailingIcon` is set.")
        .property("echoMode", &TextField::echoMode, &TextField::setEchoMode)
        .doc("`\"normal\"` (default; `\"\"` too) or `\"password\"`, which does the same as `password = true`.")
        .property("readOnly", &TextField::readOnly, &TextField::setReadOnly)
        .doc("The text can't be edited (it can still be selected).")
        .property("error", &TextField::error, &TextField::setError)
        .doc("The error colors.")
        .property("required", &TextField::required, &TextField::setRequired)
        .doc("Marks the field as required: an asterisk after the `label` (Fluent: v9's red one). Only the look: "
             "imlui doesn't check the value.")
        .property("horizontal", &TextField::horizontal, &TextField::setHorizontal)
        .doc("Fluent: the `label` at the left, in a column a third of the field's width, the control and its text "
             "in the rest (v9's horizontal Field). Material keeps its label in the field and ignores it.")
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
        .property("imeAction", &TextField::imeAction, &TextField::setImeAction)
        .doc("A phone keyboard's action key, which accepts the field (`onAccepted`) as Enter does: `\"done\"`, "
             "`\"search\"`, `\"go\"`, `\"send\"` (the field stops being edited and the keyboard goes down) or "
             "`\"next\"` (the next text field takes the focus, and the keyboard stays up; Enter does that on a desktop "
             "too). Unset: the keyboard's own. A TextArea's Enter types a new line: it has no action key.")
        .signal<std::string>("onTextChanged", {"text"})
        .doc("Called on every edit, with the new `text` (after it was written back).")
        .signal<std::string>("onAccepted", {"text"})
        .doc("Called when Enter (a phone keyboard's action key) is pressed, with the `text`.")
        .signal<>("onCanceled")
        .doc("Called when Escape is pressed while the field is edited, after the editing ended and the `text` went back "
             "to what it was when it began. The field takes that Escape: a `shortcut(\"Escape\", fn)` doesn't see it.")
        .signal<>("onTrailingClicked")
        .doc("Called when the trailing icon is clicked (the password visibility toggle too).")
        .property("arrowKeys", &TextField::arrowKeys, &TextField::setArrowKeys)
        .doc("The plain arrow keys (no modifier) call `onArrowPressed` while the field is edited, instead of moving "
             "the caret or the keyboard focus: a search field that moves the selection in the results under it. "
             "Home, End, and the arrows with Shift or Ctrl still move the caret. Single-line only.")
        .signal<std::string>("onArrowPressed", {"direction"})
        .doc("With `arrowKeys`: called when an arrow key is pressed, and again as it repeats, with `\"left\"`, "
             "`\"right\"`, `\"up\"` or `\"down\"`.");
}

void TextField::render(Frame& frame) {
    TextFieldOptions o;
    o.label = m_label;
    o.placeholder = m_placeholderText;
    o.leadingIcon = appIcon(m_leadingIcon);
    o.trailingIcon = appIcon(m_trailingIcon);
    o.supporting = m_supportingText;
    o.outlined = m_variant == FieldVariant::Outlined;
    o.password = m_password || m_echoMode == EchoMode::Password;
    o.multiline = m_multiline;
    o.readOnly = m_readOnly;
    o.error = m_error;
    o.field = m_field;
    o.keyboard = m_keyboard;
    o.arrowKeys = m_arrowKeys;
    o.showEnd = frame.node().has("__showEnd"); // internal: the file picker's path
    o.width = frame.size("width");
    o.height = frame.resolvedHeight(0.0f);
    // The field edits m_text in place, not a copy of it made every frame (a long text, many fields): ImGui writes the
    // buffer only on an edit (and grows it through the resize callback), which `changed` reports, and the skins' text
    // fields run no Lua, so nothing else touches m_text during the call. Lua runs after it: notify() and the signals
    // (a handler may set `text` again; setText assigns m_text, and the field shows it on the next frame).
    // A text set by the script while the field is edited is reloaded into ImGui's copy, or ImGui would write its own
    // back as an edit on every frame (and the script's text would show only once the editing ended).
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
    if (text == m_text) return;
    m_text = std::move(text);
    m_scriptSet = true;
}
const std::string& TextField::label() const { return m_label; }
void TextField::setLabel(std::string label) { m_label = std::move(label); }
const std::string& TextField::placeholderText() const { return m_placeholderText; }
void TextField::setPlaceholderText(std::string text) { m_placeholderText = std::move(text); }
const std::string& TextField::leadingIcon() const { return m_leadingIcon; }
void TextField::setLeadingIcon(std::string icon) { m_leadingIcon = std::move(icon); }
const std::string& TextField::trailingIcon() const { return m_trailingIcon; }
void TextField::setTrailingIcon(std::string icon) { m_trailingIcon = std::move(icon); }
const std::string& TextField::supportingText() const { return m_supportingText; }
void TextField::setSupportingText(std::string text) { m_supportingText = std::move(text); }
FieldVariant TextField::variant() const { return m_variant; }
void TextField::setVariant(FieldVariant variant) { m_variant = variant; }
bool TextField::password() const { return m_password; }
void TextField::setPassword(bool password) { m_password = password; }
TextField::EchoMode TextField::echoMode() const { return m_echoMode; }
void TextField::setEchoMode(EchoMode mode) { m_echoMode = mode; }
bool TextField::readOnly() const { return m_readOnly; }
void TextField::setReadOnly(bool readOnly) { m_readOnly = readOnly; }
bool TextField::error() const { return m_error; }
void TextField::setError(bool error) { m_error = error; }
bool TextField::required() const { return m_field.required; }
void TextField::setRequired(bool required) { m_field.required = required; }
bool TextField::horizontal() const { return m_field.horizontal; }
void TextField::setHorizontal(bool horizontal) { m_field.horizontal = horizontal; }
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
    o.password = m_password || m_echoMode == EchoMode::Password;
    o.multiline = m_multiline;
    o.field = m_field;
    o.width = frame.widthIn(maxWidth);
    o.height = height;
    return skin().textFieldSize(o);
}

} // namespace imlui
