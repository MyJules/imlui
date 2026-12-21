// What the rest of imlui may ask about the text input being edited, in place of ImGui::GetInputTextState: whether an
// item is one, its kind, its text and selection, and setting them (the web keyboard's mirror).
//
// Two kinds of text input exist: imlui's own editor (imlui.widgets.text_editor: every text field and TextArea, the
// time picker's boxes) registers the field it edits here (attach() / detach()), and ImGui's InputText (a SpinBox's
// InputScalar, the ImGuiDemo element's, an app's own) keeps its state in ImGui. editing(), activeId(), readOnly(),
// multiline() and password() answer for both; text(), selection(), select() and setText() for imlui's editor only. Main
// thread only, like ImGui.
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

} // namespace imlui::text_edit

module :private;

namespace imlui::text_edit {

namespace {

Editor editorAttached;
std::uint64_t editorAttachedIn = 0; ///< the context's key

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

} // namespace imlui::text_edit
