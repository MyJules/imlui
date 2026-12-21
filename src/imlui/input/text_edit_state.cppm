// What the rest of imlui may ask about the text input being edited, in place of ImGui::GetInputTextState: whether an
// item is one, its kind, its text and selection, and setting them (the web keyboard's mirror).
//
// Two kinds of text input exist: imlui's own editor (imlui.widgets.text_editor: every text field and TextArea, a
// SpinBox's number, the time picker's boxes) registers the field it edits here (attach() / detach()), and ImGui's
// InputText (the ImGuiDemo element's, an app's own) keeps its state in ImGui. editing(), activeId(), readOnly(),
// multiline() and password() answer for both; text(), selection(), select() and setText() for imlui's editor only.
//
// An input method's composition (the text a Japanese, Chinese or Korean IME, or a dead key, composes before it commits
// it) passes through here too: the platform reports it (setComposition(), endComposition(): imlui.platform.text_input,
// from SDL's text editing events), imlui's editor being edited shows it inline, and the committed text comes as typed
// text. The editor dropping it (a click, Escape, the field ending) cancels it (cancelComposition()), and the platform
// cancels the input method's in turn (takeCompositionCancel(), before each frame). Main thread only, like ImGui.
export module imlui.input.text_edit_state;

import std;

import imgui;
import imlui.runtime.context_key;
import imlui.text.edit_buffer;

export namespace imlui::text_edit {

/// The field imlui's editor edits: its item, its text and what kind of field it is.
struct Editor {
    ImGuiID id = 0;
    text::EditBuffer* buffer = nullptr; ///< the editor's, valid until detach()
    bool multiline = false;
};

/// imlui.widgets.text_editor's: `editor` is the field being edited (or kept a few frames after), in the current
/// context, from now until detach().
void attach(const Editor& editor);
/// The editor of `id` is gone.
void detach(ImGuiID id);

/// Whether `id` is a text input being edited (or the last one, kept for a few frames after it was): imlui's editor's
/// field, or ImGui's InputText's (ImGui::GetInputTextState). Ask with the active item's ID for "being edited now".
[[nodiscard]] bool editing(ImGuiID id);
/// The active item when it is a text input (editing() of it); 0 when none is.
[[nodiscard]] ImGuiID activeId();
/// Of the text input being edited (activeId()), false without one: its text can't be changed, it spans lines, it hides
/// its text.
[[nodiscard]] bool readOnly();
[[nodiscard]] bool multiline();
[[nodiscard]] bool password();
/// The text of imlui's editor being edited, as it is now (a composition left out); nullopt when the text input being
/// edited isn't imlui's.
[[nodiscard]] std::optional<std::string_view> text();
/// Its selection (bytes of text()); the caret alone when nothing is selected.
[[nodiscard]] std::optional<text::EditBuffer::Selection> selection();
/// Selects [anchor, caret) (bytes, snapped to clusters) in imlui's editor being edited; the view follows the caret on
/// its next frame. False when the text input being edited isn't imlui's.
bool select(std::uint32_t anchor, std::uint32_t caret);
/// Sets the text of imlui's editor being edited and selects [anchor, caret) in it (bytes, snapped to clusters). The
/// field reports the text as an edit on its next frame. Clears the undo history (EditBuffer::setText). False when the
/// text input being edited isn't imlui's.
bool setText(std::string_view text, std::uint32_t anchor, std::uint32_t caret);

/// What an input method composes: its text, the caret in it and the part it converts (bytes of `text`; targetBegin ==
/// targetEnd: none). An empty text: no composition.
struct Composition {
    std::string text;
    std::uint32_t caret = 0;
    std::uint32_t targetBegin = 0, targetEnd = 0;
    bool operator==(const Composition&) const = default;
};
/// The platform's: the input method composes `text` (UTF-8: the editor makes it valid), its caret `cursor` characters
/// (code points) into it (< 0 or past its end: at its end), `length` characters from there being converted (<= 0:
/// none), for the text input being edited now. An empty text ends it, as endComposition() does.
void setComposition(std::string_view text, int cursor, int length);
/// The platform's: the input method ended its composition (committed, the text coming as typed text; or canceled).
void endComposition();
/// The composition now; one with an empty text when there is none.
[[nodiscard]] const Composition& composition();
/// Counts the changes of composition(): an editor takes each change once.
[[nodiscard]] std::uint64_t compositionRevision();
/// imlui's editor's: it dropped the composition (a click, Escape, the field ending), which ends it here and has the
/// platform cancel the input method's (takeCompositionCancel()).
void cancelComposition();
/// The platform's, before each frame: whether the input method's composition is to be canceled: the editor dropped it,
/// or the text input it was for isn't the one being edited any more (it ended, another one took over). Ends it here.
[[nodiscard]] bool takeCompositionCancel();

} // namespace imlui::text_edit

module :private;

namespace imlui::text_edit {

namespace {

Editor editorAttached;
std::uint64_t editorAttachedIn = 0; ///< the context's key

Composition composed;
std::uint64_t composedRevision = 0;
ImGuiID composedFor = 0;          ///< the text input being edited when it began (activeId())
std::uint64_t composedIn = 0;     ///< the context's key
bool composedCancelAsked = false; ///< the editor dropped it: the platform cancels the input method's

/// The byte of `s` where character (code point) `n` starts; its size past its end.
std::uint32_t composedByte(std::string_view s, int n) {
    std::uint32_t at = 0;
    for (int seen = 0; at < s.size(); ++at) {
        if ((static_cast<unsigned char>(s[at]) & 0xC0) == 0x80) continue; // a continuation byte
        if (seen++ == n) return at;
    }
    return static_cast<std::uint32_t>(s.size());
}

/// imlui's editor of the active item, null when the active item isn't one.
text::EditBuffer* editedBuffer() {
    if (!ImGui::GetCurrentContext()) return nullptr;
    const ImGuiID id = ImGui::GetActiveID();
    return id != 0 && editorAttached.id == id && editorAttachedIn == contextKey() ? editorAttached.buffer : nullptr;
}

/// ImGui's InputText state of the active item, null when it isn't one.
const ImGuiInputTextState* editedImGuiInput() {
    if (!ImGui::GetCurrentContext()) return nullptr;
    return ImGui::GetInputTextState(ImGui::GetActiveID());
}

} // namespace

void attach(const Editor& editor) {
    editorAttached = editor;
    editorAttachedIn = contextKey();
}

void detach(ImGuiID id) {
    if (editorAttached.id != id) return;
    editorAttached = {};
    editorAttachedIn = 0;
}

bool editing(ImGuiID id) {
    if (id == 0 || !ImGui::GetCurrentContext()) return false;
    if (editorAttached.id == id && editorAttachedIn == contextKey()) return true;
    return ImGui::GetInputTextState(id) != nullptr;
}

ImGuiID activeId() {
    if (!ImGui::GetCurrentContext()) return 0;
    const ImGuiID id = ImGui::GetActiveID();
    return editing(id) ? id : 0;
}

bool readOnly() {
    if (const text::EditBuffer* b = editedBuffer()) return b->options().readOnly;
    const ImGuiInputTextState* s = editedImGuiInput();
    return s && (s->Flags & ImGuiInputTextFlags_ReadOnly) != 0;
}

bool multiline() {
    if (editedBuffer()) return editorAttached.multiline;
    const ImGuiInputTextState* s = editedImGuiInput();
    return s && (s->Flags & ImGuiInputTextFlags_Multiline) != 0;
}

bool password() {
    if (const text::EditBuffer* b = editedBuffer()) return b->options().password;
    const ImGuiInputTextState* s = editedImGuiInput();
    return s && (s->Flags & ImGuiInputTextFlags_Password) != 0;
}

std::optional<std::string_view> text() {
    if (const text::EditBuffer* b = editedBuffer()) return std::string_view{b->text()};
    return std::nullopt;
}

std::optional<text::EditBuffer::Selection> selection() {
    if (const text::EditBuffer* b = editedBuffer()) return b->selection();
    return std::nullopt;
}

bool select(std::uint32_t anchor, std::uint32_t caret) {
    text::EditBuffer* b = editedBuffer();
    if (!b) return false;
    b->select(anchor, caret);
    return true;
}

bool setText(std::string_view text, std::uint32_t anchor, std::uint32_t caret) {
    text::EditBuffer* b = editedBuffer();
    if (!b) return false;
    b->setText(text);
    b->select(anchor, caret);
    return true;
}

void setComposition(std::string_view text, int cursor, int length) {
    if (text.empty()) return endComposition();
    Composition c;
    c.text = text;
    const auto size = static_cast<std::uint32_t>(c.text.size());
    c.caret = cursor < 0 ? size : composedByte(c.text, cursor);
    if (length > 0) {
        c.targetBegin = c.caret;
        c.targetEnd = cursor > std::numeric_limits<int>::max() - length ? size : composedByte(c.text, cursor + length);
    }
    if (c == composed) return;
    if (composed.text.empty()) {
        composedFor = activeId();
        composedIn = ImGui::GetCurrentContext() ? contextKey() : 0;
    }
    composed = std::move(c);
    ++composedRevision;
}

void endComposition() {
    if (composed.text.empty()) return;
    composed = {};
    ++composedRevision;
}

const Composition& composition() { return composed; }

std::uint64_t compositionRevision() { return composedRevision; }

void cancelComposition() {
    if (composed.text.empty()) return;
    endComposition();
    composedCancelAsked = true;
}

bool takeCompositionCancel() {
    bool cancel = std::exchange(composedCancelAsked, false);
    if (!composed.text.empty()) {
        const bool here = ImGui::GetCurrentContext() && composedIn == contextKey();
        if (!here || composedFor == 0 || activeId() != composedFor) {
            endComposition();
            cancel = true;
        }
    }
    return cancel;
}

} // namespace imlui::text_edit
