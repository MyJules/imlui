// TextField: the Material 3 text field (filled or outlined), as a typed element. TextArea
// (imlui.ui.elements.text_area) is the multi-line subclass.
export module imlui.ui.elements.text_field;

import std;

import imgui;
import imlui.controls;
import imlui.diag.cache_registry;
import imlui.lua.errors;
import imlui.skin;
import imlui.text.edit_buffer;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.lua_function;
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
///          on-screen keyboard), maxLength = unset, inputFilter = unset, selectionStart = 1, selectionEnd = 0;
///          single-line only (not a TextArea's): placeholderText = "", imeAction = unset, arrowKeys = false
/// Read-only: canUndo, canRedo
/// Raw:     width, height (TextArea only)
/// Methods: select(from, to), undo(), redo()
/// Signals: onTextChanged(self, text), onSelectionChanged(self, selectionStart, selectionEnd),
///          onTrailingClicked(self), onCanceled(self); single-line only: onAccepted(self, text),
///          onArrowPressed(self, direction)
/// Two-way: text, selectionStart, selectionEnd
///
/// The selection, the undo history and what the editor does with them live in the field's session buffer
/// (TextEditSession: an EditBuffer the editor edits in place of its own), made at the first editing or the first
/// selection or undo a script asks for, and kept while the element lives: an Undo button that takes the focus from the
/// field still undoes its editing, however long ago it ended. Positions in Lua are 1-based bytes of the text,
/// inclusive, as string.sub takes them; the props hold what was last published (publish()), so a property sync never
/// sees a value the buffer moved to before Lua was told.
class TextField : public Element {
public:
    static void declare(TypeBuilder<TextField>& type);

    TextField();
    ~TextField() override;
    TextField(const TextField&) = delete;
    TextField& operator=(const TextField&) = delete;
    TextField(TextField&&) = delete;
    TextField& operator=(TextField&&) = delete;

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
    /// At most this many characters (code points) typed or pasted; unset: no limit.
    [[nodiscard]] std::optional<std::uint32_t> maxLength() const;
    void setMaxLength(std::optional<std::uint32_t> length);
    /// `function(character) return ok end`, asked for each character typed or pasted.
    [[nodiscard]] const std::optional<LuaFunction>& inputFilter() const;
    void setInputFilter(std::optional<LuaFunction> filter);

    // The selection, in Lua's positions: 1-based bytes of the text, inclusive (text:sub(start, end) is the selected
    // text); nothing selected: end == start - 1, the caret before start.

    [[nodiscard]] std::int64_t selectionStart() const;
    /// Moves the selection's start, its end kept (moved with it when it would be before it).
    void setSelectionStart(std::int64_t at);
    [[nodiscard]] std::int64_t selectionEnd() const;
    void setSelectionEnd(std::int64_t at);
    /// Selects from `from` to `to` (inclusive), the caret after `to`; `from` past `to` + 1 selects from `to` to `from`,
    /// the caret before `to`. Snapped to characters (a character a position is inside of is taken in), clamped to the
    /// text.
    void select(std::int64_t from, std::int64_t to);
    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] bool canRedo() const;
    void undo();
    void redo();

protected:
    /// The members a TextArea has too: all but the single-line ones (placeholderText, imeAction, arrowKeys,
    /// onAccepted, onArrowPressed).
    static void declareShared(TypeBuilder<TextField>& type);

    bool m_multiline = false;
    bool m_wrap = true; ///< a TextArea's `wrap`

private:
    /// What Lua was last told (the props' values).
    struct Published {
        std::int64_t start = 1, end = 0;
        bool canUndo = false, canRedo = false;
    };

    /// The session's buffer, made (with the text) when there is none.
    text::EditBuffer& buffer();
    /// Selects the 1-based inclusive bytes [start, end] (empty when end < start: the caret before start), the caret at
    /// the start or the end.
    void selectPositions(std::int64_t start, std::int64_t end, bool caretAtStart);
    /// Throws (a Lua error) while the field calls its inputFilter: the buffer is in the middle of an edit.
    void checkNotFiltering(std::string_view what) const;
    /// Whether the input filter lets `c` in: false only when it says so (an error lets it in, reported).
    bool filterAccepts(const LuaFunction& filter, char32_t c);
    /// Tells Lua what changed of the selection and the history since the last call (notify, onSelectionChanged).
    void publish();
    /// publish()'s one pass: whether the selection changed.
    bool publishOnce();
    /// undo() (redo() with `redo`), and what follows it: the text written back, the props told.
    void step(bool redo);
    /// The buffer's readOnly option set to the prop's while the editor (which sets them) doesn't edit it.
    void followReadOnly(text::EditBuffer& b) const;

    std::string m_text;
    bool m_scriptSet = false; ///< setText changed m_text since the last render: the field being edited reloads it
    TextEditSession m_session;
    std::optional<std::uint32_t> m_maxLength;
    std::optional<LuaFunction> m_inputFilter;
    Published m_published;
    bool m_active = false;     ///< being edited on the last frame
    bool m_inEditor = false;   ///< in the skin's call: the editor edits the session's buffer
    bool m_filtering = false;  ///< in the input filter's call
    bool m_publishing = false; ///< in publish()
    bool m_republish = false;  ///< publish() was asked again meanwhile
    bool m_inSelectionHandler = false;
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

namespace {

/// The sessions of the live fields, for the cache registry.
std::vector<const TextEditSession*>& liveSessions() {
    static std::vector<const TextEditSession*> sessions;
    return sessions;
}

// Each field's buffer (its text, selection and undo history, the history held to EditBuffer::Options' bounds) lives as
// long as its element.
const bool sessionsRegistered =
    diag::registerCache("textField.sessions", diag::Bound::ownedByElement(), [](const diag::CacheContext&) {
        diag::CacheSize size{.entries = 0, .bytes = 0};
        for (const TextEditSession* s : liveSessions()) {
            if (!s->buffer) continue;
            const text::EditBuffer& b = *s->buffer;
            ++size.entries;
            *size.bytes += sizeof(text::EditBuffer) + b.text().capacity() + b.historyBytes();
        }
        return size;
    });

/// The buffer's text's size in bytes, as Lua counts it: what positions clamp to.
std::int64_t textBytes(const text::EditBuffer& b) { return static_cast<std::int64_t>(b.text().size()); }

} // namespace

TextField::TextField() { liveSessions().push_back(&m_session); }

TextField::~TextField() { std::erase(liveSessions(), &m_session); }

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
        .property("maxLength", &TextField::maxLength, &TextField::setMaxLength)
        .doc("At most this many characters typed or pasted, counted as Unicode code points (`utf8.len`: `\"é\"` is "
             "one, an emoji made of several is several); a paste is cut to fit, at a character's start. A `text` the "
             "script sets is shown whole, a longer one too: then only erasing changes it. Unset: no limit.")
        .property("inputFilter", &TextField::inputFilter, &TextField::setInputFilter)
        .doc("`function(character) return true end`: whether a character typed or pasted may go in, asked for each "
             "one (a string of one code point) as it comes, an input method's when it commits them. One that returns "
             "`false` or `nil` is left out (the rest of a paste goes in). An error is reported and lets the character "
             "in. Not asked for a `text` the script sets.")
        .property("selectionStart", &TextField::selectionStart, &TextField::setSelectionStart)
        .doc("**Two-way.** Where the selection starts: a byte of `text`, 1-based, so `text:sub(selectionStart, "
             "selectionEnd)` is the selected text. Nothing selected: the caret is before it, and `selectionEnd` is "
             "`selectionStart - 1`. Kept when the editing ends. Setting it keeps the end (moved along when it would be "
             "before it).")
        .property("selectionEnd", &TextField::selectionEnd, &TextField::setSelectionEnd)
        .doc("**Two-way.** The last selected byte (inclusive); `selectionStart - 1` when nothing is selected. Setting "
             "it keeps the start (moved along when it would be after it).")
        .property("canUndo", &TextField::canUndo)
        .doc("Read-only: whether `undo()` has an edit to undo (never in a `readOnly` field).")
        .property("canRedo", &TextField::canRedo)
        .doc("Read-only: whether `redo()` has an undone edit to do again.")
        .method("select", &TextField::select, {"from", "to"})
        .doc("Selects the bytes `from` to `to` of `text` (1-based, inclusive), the caret after `to`; `from` past "
             "`to + 1` selects `to` to `from` with the caret before `to`, and `select(n, n - 1)` puts the caret before "
             "byte `n`. A position inside a character takes the whole character in; positions are clamped to the "
             "text. A field that isn't being edited keeps it for when it is (a click still puts the caret).")
        .method("undo", &TextField::undo)
        .doc("Undoes the last edit, as Ctrl + Z does (the `text` follows, with `onTextChanged`), whether the field is "
             "being edited or not. Nothing without one (`canUndo`).")
        .method("redo", &TextField::redo)
        .doc("Does the last undone edit again, as Ctrl + Y does. Nothing without one (`canRedo`).")
        .signal<std::string>("onTextChanged", {"text"})
        .doc("Called on every edit, with the new `text` (after it was written back).")
        .signal<std::int64_t, std::int64_t>("onSelectionChanged", {"selectionStart", "selectionEnd"})
        .doc("Called once when the selection or the caret moved (by the user, an edit or a script), with the new "
             "`selectionStart` and `selectionEnd`. A selection the handler makes doesn't call it again.")
        .signal<>("onCanceled")
        .doc("Called when Escape is pressed while the field is edited, after the editing ended and the `text` went back "
             "to what it was when it began. The field takes that Escape: a `Shortcut { \"Escape\" }` doesn't see it.")
        .signal<>("onTrailingClicked")
        .doc("Called when the trailing icon is clicked (the password visibility toggle too).");
}

void TextField::render(Frame& frame) {
    publish(); // what the sync changed (a text the script set moves the selection into it, clears the history)
    TextFieldOptions o;
    o.label = m_label;
    o.placeholder = m_placeholderText;
    o.leadingIcon = appIcon(m_icon);
    o.trailingIcon = appIcon(m_trailingIcon);
    o.supporting = m_supportingText;
    o.outlined = m_variant == FieldVariant::Outlined;
    o.password = m_password;
    o.multiline = m_multiline;
    o.wrap = m_wrap;
    o.readOnly = m_readOnly;
    o.error = m_error;
    o.field = m_field;
    o.keyboard = m_keyboard;
    o.arrowKeys = m_arrowKeys;
    o.showEnd = frame.node().has("__showEnd"); // internal: the file picker's path
    o.width = frame.size("width");
    o.height = frame.resolvedHeight(0.0f);
    // The field edits m_text in place, not a copy of it made every frame (a long text, many fields): the input (imlui's
    // text editor) writes it only on an edit, which `changed` reports, and the skins' text fields run no Lua, so
    // nothing else touches m_text during the call. Lua runs after it: notify() and the signals (a handler may set
    // `text` again; setText assigns m_text, and the field shows it on the next frame). A text set by the script while
    // the field is edited is reloaded into the input's copy, or the input would write its own back as an edit on every
    // frame (and the script's text would show only once the editing ended).
    o.reload = m_scriptSet ? FieldReload::KeepCaret : FieldReload::None;
    m_scriptSet = false;
    // The editor edits the session's buffer, which keeps the selection and the undo history while the element lives.
    o.session = &m_session;
    o.maxLength = m_maxLength;
    // The filter runs Lua in the middle of the editor's call: a copy of the function, used only during it.
    if (m_inputFilter && *m_inputFilter)
        o.filter = [this, filter = *m_inputFilter](char32_t c) { return filterAccepts(filter, c); };
    TextFieldResult res;
    {
        m_inEditor = true;
        const struct Leave {
            bool& flag;
            ~Leave() { flag = false; }
        } leave{m_inEditor};
        res = skin().textField("##tf", m_text, o);
    }
    m_active = res.active;
    // Being typed in: the whole field stays in view above the on-screen keyboard (imlui.runtime.keyboard_reveal).
    if (res.active) keyboard::fieldBounds(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    if (res.changed) notify("text"); // writes the text back and emits onTextChanged(text)
    publish();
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
    // The editor takes text up to a NUL character (EditBuffer: what comes in is made valid), and an edit would write
    // that over the whole text, without a word. Left out here, so `text` is what the field shows.
    if (const std::size_t nul = text.find('\0'); nul != std::string::npos) {
        luaui::reportError("TextField: `text` has a NUL character (\"\\0\"): the text from it on is left out");
        text.resize(nul);
    }
    if (text == m_text) return;
    m_text = std::move(text);
    m_scriptSet = true;
    // The script's text starts a new history (canUndo false), the selection kept in it (at most at its end); told on
    // the next publish(), not in the middle of the property sync. While it is edited only the caret is kept, here and
    // not by the editor's reload: a selection the script makes in its text after setting it stays.
    if (m_session.buffer && m_session.buffer->setText(m_text) && m_active) {
        const std::uint32_t caret = m_session.buffer->caret();
        m_session.buffer->select(caret, caret);
    }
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
std::optional<std::uint32_t> TextField::maxLength() const { return m_maxLength; }
void TextField::setMaxLength(std::optional<std::uint32_t> length) { m_maxLength = length; }
const std::optional<LuaFunction>& TextField::inputFilter() const { return m_inputFilter; }
void TextField::setInputFilter(std::optional<LuaFunction> filter) { m_inputFilter = std::move(filter); }
std::int64_t TextField::selectionStart() const { return m_published.start; }
std::int64_t TextField::selectionEnd() const { return m_published.end; }
bool TextField::canUndo() const { return m_published.canUndo; }
bool TextField::canRedo() const { return m_published.canRedo; }

void TextField::setSelectionStart(std::int64_t at) {
    if (m_inEditor) return; // a sync run by the input filter's Lua code: the next sync sets it
    const text::EditBuffer::Selection s = buffer().selection();
    at = std::clamp<std::int64_t>(at, 0, textBytes(buffer()) + 1);
    const auto end = static_cast<std::int64_t>(s.end());
    selectPositions(at, std::max(end, at - 1), s.caret < s.anchor);
}

void TextField::setSelectionEnd(std::int64_t at) {
    if (m_inEditor) return;
    const text::EditBuffer::Selection s = buffer().selection();
    at = std::clamp<std::int64_t>(at, 0, textBytes(buffer()) + 1);
    const auto start = static_cast<std::int64_t>(s.begin()) + 1;
    selectPositions(std::min(start, at + 1), at, s.caret < s.anchor);
}

void TextField::select(std::int64_t from, std::int64_t to) {
    checkNotFiltering("select");
    const std::int64_t size = textBytes(buffer());
    from = std::clamp<std::int64_t>(from, 0, size + 1);
    to = std::clamp<std::int64_t>(to, 0, size + 1);
    if (from > to + 1)
        selectPositions(to, from, true);
    else
        selectPositions(from, to, false);
    publish();
}

void TextField::undo() {
    checkNotFiltering("undo");
    step(false);
}

void TextField::redo() {
    checkNotFiltering("redo");
    step(true);
}

void TextField::step(bool redo) {
    if (m_readOnly || !m_session.buffer) return;
    text::EditBuffer& b = *m_session.buffer;
    followReadOnly(b);
    if (redo ? b.redo() : b.undo()) {
        m_text = b.text();
        notify("text"); // written back, onTextChanged
    }
    publish();
}

void TextField::followReadOnly(text::EditBuffer& b) const {
    // The editor sets the buffer's options while it edits; between editings they follow the props here.
    if (m_active || b.options().readOnly == m_readOnly) return;
    text::EditBuffer::Options o = b.options();
    o.readOnly = m_readOnly;
    b.setOptions(std::move(o));
}

text::EditBuffer& TextField::buffer() {
    if (!m_session.buffer) {
        m_session.buffer = std::make_shared<text::EditBuffer>(text::EditBuffer::Options{
            .singleLine = !m_multiline, .readOnly = m_readOnly, .password = m_password, .maxLength = m_maxLength});
        m_session.buffer->setText(m_text);
    }
    return *m_session.buffer;
}

void TextField::selectPositions(std::int64_t start, std::int64_t end, bool caretAtStart) {
    text::EditBuffer& b = buffer();
    const std::int64_t size = textBytes(b);
    start = std::clamp<std::int64_t>(start, 1, size + 1);
    end = std::clamp<std::int64_t>(end, start - 1, size);
    // The start down to its character's start, the end up to its character's end: a position inside a character takes
    // it in.
    const std::uint32_t begin = b.snap(static_cast<std::uint32_t>(start - 1));
    std::uint32_t after = begin;
    if (end >= start) {
        const auto last = static_cast<std::uint32_t>(end);
        after = b.snap(last) == last ? last : b.nextCluster(last);
    }
    if (caretAtStart)
        b.select(after, begin);
    else
        b.select(begin, after);
    // Not being edited: its next editing keeps it (not all selected by the keyboard focus).
    if (!m_active) m_session.keepSelection = true;
}

void TextField::checkNotFiltering(std::string_view what) const {
    if (m_inEditor)
        throw std::logic_error{"not from the field's inputFilter (it is in the middle of an edit); " +
                               std::string{what} + "() did nothing"};
}

bool TextField::filterAccepts(const LuaFunction& filter, char32_t c) {
    if (m_filtering) return true; // not re-entered
    std::array<char, 5> utf8{};
    const int n = ImTextCharToUtf8(utf8.data(), static_cast<unsigned int>(c));
    m_filtering = true;
    const std::optional<bool> ok = filter.call<bool>(std::string{utf8.data(), static_cast<std::size_t>(n)});
    m_filtering = false;
    return ok.value_or(true); // an error (reported) lets it in
}

void TextField::publish() {
    if (m_inEditor) return; // after the editor's call
    if (m_publishing) {
        m_republish = true; // a handler of a property it notified changed it again: published right after
        return;
    }
    m_publishing = true;
    m_republish = false;
    bool selectionChanged = publishOnce();
    if (m_republish) selectionChanged = publishOnce() || selectionChanged; // once more: no loop with a handler
    m_publishing = false;
    if (selectionChanged && !m_inSelectionHandler) {
        // A selection the handler makes is published (its props told) without calling it again.
        m_inSelectionHandler = true;
        const struct Leave {
            bool& flag;
            ~Leave() { flag = false; }
        } leave{m_inSelectionHandler};
        emit("onSelectionChanged", m_published.start, m_published.end);
    }
}

bool TextField::publishOnce() {
    m_republish = false;
    Published now;
    if (text::EditBuffer* b = m_session.buffer.get()) {
        followReadOnly(*b);
        const text::EditBuffer::Selection s = b->selection();
        now = {.start = static_cast<std::int64_t>(s.begin()) + 1,
               .end = static_cast<std::int64_t>(s.end()),
               .canUndo = !m_readOnly && b->canUndo(),
               .canRedo = !m_readOnly && b->canRedo()};
    }
    const Published was = std::exchange(m_published, now);
    if (now.start != was.start) notify("selectionStart");
    if (now.end != was.end) notify("selectionEnd");
    if (now.canUndo != was.canUndo) notify("canUndo");
    if (now.canRedo != was.canRedo) notify("canRedo");
    return now.start != was.start || now.end != was.end;
}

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
