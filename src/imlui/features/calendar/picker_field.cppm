// PickerField: what the DatePicker and the TimePicker share, a text field whose value is also picked in a popup. It
// keeps the typed text until it is committed, asks the subclass what it means, opens the popup and gives the focus back
// when it closes. Not a type of its own: the subclasses `extends<PickerField>()`.
//
// The text is typed with a mouse and a keyboard around. Touched, the field is a button that opens the popup: the
// on-screen keyboard would cover it, and picking is what a finger does best.
export module imlui.features.calendar.picker_field;

import std;

import imgui;
import imlui.controls;
import imlui.runtime.focus_request;
import imlui.runtime.keyboard_reveal;
import imlui.skin;
import imlui.theme.dpi;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.features.calendar.picker_locale;
import imlui.ui.enum_names;

export namespace imlui {

/// Props:   label = "", placeholderText = unset (what to type), supportingText = "", variant = "filled" ("outlined"),
///          error = false, required = false, labelPosition = "top" ("side"), clearable = false, editable = true,
///          locale = unset
/// Raw:     width
/// Signals: onRejected(self, text)
class PickerField : public Element, public PickerLocale {
public:
    static void declare(TypeBuilder<PickerField>& type);

    void render(Frame& frame) final;
    /// Its width (natural 280dp, fixed, or a fill of `maxWidth`), the field and its supporting text.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& label() const;
    void setLabel(std::string label);
    /// Unset: what to type.
    [[nodiscard]] const std::optional<std::string>& placeholderText() const;
    void setPlaceholderText(std::optional<std::string> text);
    [[nodiscard]] const std::string& supportingText() const;
    void setSupportingText(std::string text);
    [[nodiscard]] FieldVariant variant() const;
    void setVariant(FieldVariant variant);
    [[nodiscard]] bool error() const;
    void setError(bool error);
    [[nodiscard]] bool required() const;
    void setRequired(bool required);
    [[nodiscard]] LabelPosition labelPosition() const;
    void setLabelPosition(LabelPosition position);
    [[nodiscard]] bool clearable() const;
    void setClearable(bool clearable);
    [[nodiscard]] bool editable() const;
    void setEditable(bool editable);

protected:
    static constexpr const char* popupId = "##picker";

    /// What the popup did this frame.
    struct Popup {
        bool open = false;   ///< and stays open
        bool chosen = false; ///< a value was picked in it or cleared, also the one there was
        std::vector<PickerPart> parts;
    };

    /// The value as the field shows it; "" without one.
    [[nodiscard]] virtual std::string valueText() = 0;
    /// What to type: the placeholder when there is none of its own.
    [[nodiscard]] virtual std::string typeHint() = 0;
    /// The field's trailing icon.
    [[nodiscard]] virtual std::string_view icon() const = 0;
    /// Takes the text the user typed as the value (and notifies); false when it isn't one that is allowed.
    virtual bool takeText(std::string_view text) = 0;
    /// Empties the value (and notifies).
    virtual void clearValue() = 0;
    /// Draws the popup popupId (when it is open) of the field's box [a, b], and takes what is picked in it.
    virtual Popup renderPopup(Frame& frame, ImVec2 a, ImVec2 b) = 0;

    /// The popup is for a finger: opened by touch, or in a window as narrow as a phone.
    [[nodiscard]] bool large() const;

private:
    [[nodiscard]] TextFieldOptions fieldOptions() const;
    /// The text was edited and is done.
    void commit();

    std::string m_label;
    std::optional<std::string> m_placeholder;
    std::string m_supporting;
    FieldVariant m_variant = FieldVariant::Filled;
    bool m_error = false;
    FieldOptions m_field;
    bool m_clearable = false;
    bool m_editable = true;

    std::string m_text;         ///< what the field shows: the value, or what is being typed
    std::string m_shownValue;   ///< valueText() of the last frame
    bool m_editing = false;     ///< the field was being edited on the last frame
    bool m_dirty = false;       ///< edited, and not committed
    int m_lastFrame = -1;       ///< the ImGui frame it rendered on last
    bool m_rejected = false;    ///< m_text isn't an allowed value: it stays, with the error colors
    bool m_open = false;        ///< the popup was open on the last frame
    bool m_openedTyped = false; ///< by a field that is typed in, which gets the focus back
    bool m_large = false;
};

} // namespace imlui

module :private;

namespace imlui {

void PickerField::declare(TypeBuilder<PickerField>& type) {
    type.property("label", &PickerField::label, &PickerField::setLabel)
        .doc("The field's label.")
        .property("placeholderText", &PickerField::placeholderText, &PickerField::setPlaceholderText)
        .doc("A hint, shown while the field is focused and empty (always while empty if there's no `label`). Unset: "
             "what "
             "to type, by the locale's format (`MM/DD/YYYY`).")
        .property("supportingText", &PickerField::supportingText, &PickerField::setSupportingText)
        .doc("Helper text below the field, error-colored while it shows an error.")
        .property("variant", &PickerField::variant, &PickerField::setVariant)
        .doc("`\"filled\"` (default) or `\"outlined\"`.")
        .property("error", &PickerField::error, &PickerField::setError)
        .doc("The error colors. The field shows them on its own while its text was rejected (`onRejected`).")
        .property("required", &PickerField::required, &PickerField::setRequired)
        .doc("Marks the field as required: an asterisk after the `label` (Fluent: v9's red one). Only the look: "
             "imlui doesn't check the value.")
        .property("labelPosition", &PickerField::labelPosition, &PickerField::setLabelPosition)
        .doc("`\"top\"` (default) or `\"side\"`: Fluent puts the `label` at the left, in a column a third of the "
             "field's width, the control and its text in the rest (v9's horizontal Field). Material keeps its label "
             "in the field and ignores it.")
        .property("clearable", &PickerField::clearable, &PickerField::setClearable)
        .doc("The user can empty the field, by deleting its text or with the popup's Clear. Without it an emptied text "
             "goes back to the value.")
        .property("editable", &PickerField::editable, &PickerField::setEditable)
        .doc("The value can be typed. `false`: the whole field is a button that opens the popup, which it is for a "
             "finger in any case.");
    localeProp(type);
    type.signal<std::string>("onRejected", {"text"})
        .doc("Called when what was typed isn't a value that can be picked (no date or time at all, outside `min` and "
             "`max`, a disabled day), with the text. The value stays as it was; the text stays in the field with the "
             "error colors until it is edited again, Escape is pressed in it, a value is chosen in the popup or the "
             "value changes.");
}

bool PickerField::large() const { return m_large; }

TextFieldOptions PickerField::fieldOptions() const {
    TextFieldOptions o;
    o.label = m_label;
    o.trailingIcon = icon();
    o.supporting = m_supporting;
    o.outlined = m_variant == FieldVariant::Outlined;
    o.error = m_error || m_rejected;
    o.field = m_field;
    o.keyboard.autocorrect = false;
    o.keyboard.action = keyboard::ImeAction::Done;
    return o;
}

void PickerField::commit() {
    m_dirty = false;
    // The value's own text again: read back, it would lose what the format doesn't show (the year).
    if (m_text == m_shownValue) return;
    const std::string text = m_text;
    if (text.find_first_not_of(" \t") == std::string::npos) {
        if (m_clearable) clearValue();
    } else if (!takeText(text)) {
        m_rejected = true;
        emit("onRejected", text);
        return;
    }
    m_rejected = false;
    m_shownValue = valueText();
    m_text = m_shownValue;
}

void PickerField::render(Frame& frame) {
    std::string value = valueText();
    const bool set = value != m_shownValue; // by the script, or written another way
    if (set) {
        m_rejected = false;
        m_shownValue = std::move(value);
    }
    // A value set while the field, being edited, wasn't shown (a tab switched by a Shortcut) wins over its text.
    const int frameNo = ImGui::GetFrameCount();
    const bool replaced = set && m_editing && frameNo > m_lastFrame + 1;
    m_lastFrame = frameNo;
    if (replaced) m_dirty = false;
    // A focused field shows a value set meanwhile, unless another text is being typed.
    const bool reload = set && m_editing && !m_dirty;
    if (!m_dirty && !m_rejected && (!m_editing || reload)) m_text = m_shownValue;

    const bool touch = ImGui::GetIO().MouseSource == ImGuiMouseSource_TouchScreen;
    const std::string hint = m_placeholder ? *m_placeholder : typeHint();
    TextFieldOptions o = fieldOptions();
    o.placeholder = hint;
    o.width = frame.size("width");
    o.open = m_open;
    o.reload = reload ? FieldReload::SelectAll : FieldReload::None;
    // Typed in, unless it can't be or is touched; a look without the field's icon (the neutral one) has nothing to
    // click that opens it then, so the whole field is the button.
    o.opener =
        m_editable && (m_editing || !touch) && !o.trailingIcon.empty() ? FieldOpener::Typed : FieldOpener::Button;
    const TextFieldResult res = skin().textField("##field", m_text, o);
    if (res.active) keyboard::fieldBounds(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    m_editing = res.active;
    if (res.changed) {
        m_dirty = true;
        m_rejected = false;
    }
    if (res.canceled || (replaced && !res.active)) { // replaced: ImGui may hand the text back as the editing ends
        m_dirty = m_rejected = false;
        m_text = m_shownValue;
    } else if (m_dirty && (res.accepted || res.committed || res.opened || !res.active)) {
        // Not active without being told that it was left: it wasn't shown meanwhile, which ended the editing.
        commit();
        frame.requestFrame(); // the field shows the value's text
    }

    if (res.opened && !m_open) {
        m_openedTyped = o.opener == FieldOpener::Typed;
        m_large = touch || ImGui::GetMainViewport()->WorkSize.x < dp(600);
        // By a key: the popup shows where the focus is.
        if (!ImGui::IsMouseReleased(ImGuiMouseButton_Left)) ImGui::SetNavCursorVisible(true);
        ImGui::OpenPopup(popupId);
        frame.requestFrame();
    }
    const ImVec2 a{res.box.x, res.box.y}, b{a.x + res.box.width, a.y + res.box.height};
    const Popup popup = renderPopup(frame, a, b);
    if (popup.chosen) m_dirty = m_rejected = false; // a rejected text goes: the next frame shows the value's
    // Closed, but not by a click elsewhere, which puts the focus there.
    if (m_open && !popup.open && m_openedTyped && !ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        focus::request(objectId());
    // A button kept the focus: a key that closed it shows it there.
    if (m_open && !popup.open && !m_openedTyped &&
        (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_Enter, false)))
        ImGui::SetNavCursorVisible(true);
    if (m_open != popup.open) frame.requestFrame(); // the field shows it
    m_open = popup.open;

    frame.recordRect({res.trailing.x, res.trailing.y}, {res.trailing.width, res.trailing.height}, "open");
    for (const PickerPart& part : popup.parts)
        frame.recordRect({part.rect.x, part.rect.y}, {part.rect.width, part.rect.height}, part.name);
}

std::optional<ImVec2> PickerField::intrinsicSize(const Frame& frame, float maxWidth) {
    TextFieldOptions o = fieldOptions();
    o.width = frame.widthIn(maxWidth);
    return skin().textFieldSize(o);
}

const std::string& PickerField::label() const { return m_label; }
void PickerField::setLabel(std::string label) { m_label = std::move(label); }
const std::optional<std::string>& PickerField::placeholderText() const { return m_placeholder; }
void PickerField::setPlaceholderText(std::optional<std::string> text) { m_placeholder = std::move(text); }
const std::string& PickerField::supportingText() const { return m_supporting; }
void PickerField::setSupportingText(std::string text) { m_supporting = std::move(text); }
FieldVariant PickerField::variant() const { return m_variant; }
void PickerField::setVariant(FieldVariant variant) { m_variant = variant; }
bool PickerField::error() const { return m_error; }
void PickerField::setError(bool error) { m_error = error; }
bool PickerField::required() const { return m_field.required; }
void PickerField::setRequired(bool required) { m_field.required = required; }
LabelPosition PickerField::labelPosition() const { return m_field.labelPosition; }
void PickerField::setLabelPosition(LabelPosition position) { m_field.labelPosition = position; }
bool PickerField::clearable() const { return m_clearable; }
void PickerField::setClearable(bool clearable) { m_clearable = clearable; }
bool PickerField::editable() const { return m_editable; }
void PickerField::setEditable(bool editable) { m_editable = editable; }

} // namespace imlui
