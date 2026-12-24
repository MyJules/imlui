// EditBuffer: the text of an editable field and what editing does to it, without drawing: the selection, typing,
// pasting and erasing, moving by characters, words and paragraphs, its own undo history and an input method's
// composition. What depends on where the text is drawn (a line up or down, a visual line's ends, a click) the widget
// finds with the text's layout and hands over as a byte offset (moveTo).
//
// The text is valid UTF-8 without NUL, its line breaks "\n": what comes in is made so (an invalid sequence becomes
// U+FFFD, a NUL ends the text, "\r\n" and a lone "\r" become "\n"). Offsets are bytes of it, always at the start of a
// cluster (text::clusterStart: a code point, or with the textshaping feature's shaper a grapheme cluster). Main thread
// only, as the shaper's clusters are.
export module imlui.text.edit_buffer;

import std;

import imlui.text.shaping;

export namespace imlui::text {

class EditBuffer {
public:
    struct Options {
        /// One line: a line break typed is refused and one pasted becomes a space, as in ImGui's InputText. setText()
        /// keeps the line breaks it is given.
        bool singleLine = false;
        /// Edits are refused (undo too); moving, selecting and copying still work.
        bool readOnly = false;
        /// Word movement takes the whole text as one word, so it tells nothing of the hidden characters (as ImGui).
        bool password = false;
        /// Moving to the next word stops at the end of this one (macOS), not at the start of the next one.
        bool wordEnds = false;
        /// At most this many characters (code points) by typing or pasting: an insert is cut where it would pass it,
        /// at a cluster's start. setText() isn't held to it.
        std::optional<std::uint32_t> maxLength = std::nullopt;
        /// Whether a character typed or pasted may go in; empty: all may.
        std::function<bool(char32_t)> filter = nullptr;
        /// The undo history's bounds: the steps it keeps, and the bytes they hold, the oldest dropped first (the newest
        /// step stays whatever its size). 0 steps: no history.
        std::size_t historySteps = 500;
        std::size_t historyBytes = std::size_t{1} << 20;
    };
    struct Selection {
        std::uint32_t anchor = 0; ///< where it was started: extending keeps it
        std::uint32_t caret = 0;  ///< the end that moves: the caret
        [[nodiscard]] std::uint32_t begin() const { return std::min(anchor, caret); }
        [[nodiscard]] std::uint32_t end() const { return std::max(anchor, caret); }
        [[nodiscard]] bool empty() const { return anchor == caret; }
        bool operator==(const Selection&) const = default;
    };
    struct Range {
        std::uint32_t begin = 0, end = 0;
        bool operator==(const Range&) const = default;
    };
    /// How an insert came: typing coalesces into one undo step, a paste is a step of its own.
    enum class Input { Typed, Pasted };

    EditBuffer() = default;
    explicit EditBuffer(Options options);
    /// New options; the history is trimmed to its new bounds. The text isn't changed by a new maxLength or filter.
    void setOptions(Options options);
    [[nodiscard]] const Options& options() const { return m_options; }

    /// The text without a composition in progress: the field's value.
    [[nodiscard]] const std::string& text() const { return m_text; }
    /// The text as it is shown: with a composition in progress in place of the selection. Lay out and draw this one,
    /// with displaySelection() and compositionRange().
    [[nodiscard]] std::string_view displayText() const;
    /// Characters (code points) in text().
    [[nodiscard]] std::uint32_t length() const { return m_length; }
    /// Counts the changes of displayText(): a layout built for another revision is stale.
    [[nodiscard]] std::uint64_t revision() const { return m_revision; }
    /// Counts the changes of text(): the revision() without the compositions'.
    [[nodiscard]] std::uint64_t textRevision() const { return m_textRevision; }

    /// The text from outside (the app's value). The caret and the anchor stay where they were, at most at the end;
    /// the undo history is cleared. False, and nothing done, when the text is the same.
    bool setText(std::string_view text);
    /// setText(), then everything selected.
    bool setTextSelectAll(std::string_view text);

    [[nodiscard]] Selection selection() const { return m_selection; }
    [[nodiscard]] std::uint32_t caret() const { return m_selection.caret; }
    [[nodiscard]] bool hasSelection() const { return !m_selection.empty(); }
    [[nodiscard]] std::string_view selectedText() const;

    // Edits. Each returns whether the text changed; each is refused in a read-only buffer and ends a composition.

    /// Types or pastes `s` in place of the selection, filtered (line breaks in one line, control characters but tab
    /// and line break, Options::filter) and cut to maxLength. Nothing happens when nothing of it is left.
    bool insert(std::string_view s, Input how = Input::Typed);
    bool eraseSelection();
    /// Backspace: the selection, or the cluster before the caret.
    bool eraseBackward();
    /// Delete: the selection, or the cluster after the caret.
    bool eraseForward();
    /// Ctrl + Backspace: the selection, or back to previousWord().
    bool eraseWordBackward();
    /// Ctrl + Delete: the selection, or on to nextWord().
    bool eraseWordForward();

    // Moving. `extend` (Shift) keeps the anchor; without it a selection is collapsed: back to its start, on to its end.

    void moveToPreviousCluster(bool extend = false);
    void moveToNextCluster(bool extend = false);
    void moveToPreviousWord(bool extend = false);
    void moveToNextWord(bool extend = false);
    /// The start of the paragraph (the line between line breaks).
    void moveToParagraphStart(bool extend = false);
    void moveToParagraphEnd(bool extend = false);
    void moveToTextStart(bool extend = false);
    void moveToTextEnd(bool extend = false);
    /// The caret to `offset` (a target the widget found: a click, a line up), snapped to a cluster's start.
    void moveTo(std::uint32_t offset, bool extend = false);
    /// From `from` (the anchor) to `to` (the caret), snapped.
    void select(std::uint32_t from, std::uint32_t to);
    void selectAll();
    /// The run of word characters, blanks or separators at `offset` (a double click); in a password, everything.
    void selectWordAt(std::uint32_t offset);
    /// The paragraph at `offset` with its line break (a triple click).
    void selectParagraphAt(std::uint32_t offset);

    // Offsets in text().

    /// The start of the cluster at or before `offset`, at most the end.
    [[nodiscard]] std::uint32_t snap(std::uint32_t offset) const;
    /// The start of the cluster before `offset`; of the one `offset` is inside (the caret after typing what joins the
    /// character after it).
    [[nodiscard]] std::uint32_t previousCluster(std::uint32_t offset) const;
    [[nodiscard]] std::uint32_t nextCluster(std::uint32_t offset) const;
    /// Where Ctrl + Left goes from `offset`: the start of a word, by ImGui's InputText rules.
    [[nodiscard]] std::uint32_t previousWord(std::uint32_t offset) const;
    /// Where Ctrl + Right goes: the start of the next word, or with Options::wordEnds the end of this one.
    [[nodiscard]] std::uint32_t nextWord(std::uint32_t offset) const;

    // The undo history.

    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] bool canRedo() const;
    bool undo();
    bool redo();
    /// Typing or erasing after this starts an undo step of its own (the widget calls it after a pause).
    void breakUndo();
    void clearHistory();
    /// The steps kept, to undo and to redo.
    [[nodiscard]] std::size_t historySteps() const { return m_undo.size() + m_redo.size(); }
    /// The bytes they hold, as Options::historyBytes counts them.
    [[nodiscard]] std::size_t historyBytes() const { return m_historyBytes; }

    // An input method's composition (preedit): text shown in place of the selection that isn't in text(), isn't an
    // edit and isn't in the history until it is committed.

    /// Shows `s` (empty: none) with the caret `caretAt` bytes into it. Refused in a read-only buffer.
    void setComposition(std::string_view s, std::uint32_t caretAt);
    /// Ends the composition and types `s` in place of the selection, as insert() does.
    bool commitComposition(std::string_view s);
    void cancelComposition();
    [[nodiscard]] bool composing() const { return !m_composition.empty(); }
    /// The composition in displayText() (to underline); empty at the caret when there is none.
    [[nodiscard]] Range compositionRange() const;
    /// The offset in text() of `offset` in displayText() (a click on the text as it is shown): in the composition,
    /// where it is typed.
    [[nodiscard]] std::uint32_t fromDisplay(std::uint32_t offset) const;
    /// The selection in displayText(): while composing, no selection, the caret in the composition.
    [[nodiscard]] Selection displaySelection() const;

private:
    enum class EditKind { Typing, Backspace, Delete, Other };
    /// An undo step: at `at`, `removed` was replaced by `inserted`.
    struct Edit {
        std::uint32_t at = 0;
        std::string removed, inserted;
        Selection before, after;
        EditKind kind = EditKind::Other;
    };

    /// `s` as it may go in: filtered, line breaks made a space or dropped.
    [[nodiscard]] std::string insertable(std::string_view s, Input how) const;
    /// Replaces `count` bytes at `at` with `with`, the caret after it, and keeps the step.
    void edit(std::uint32_t at, std::uint32_t count, std::string_view with, EditKind kind);
    void splice(std::uint32_t at, std::uint32_t count, std::string_view with);
    void keep(Edit e);
    void trimHistory();
    /// Sets the selection after a move: it ends a composition and the undo step being typed.
    void place(Selection s);
    void moveCaret(std::uint32_t to, bool extend);
    [[nodiscard]] bool boundaryFromRight(std::uint32_t at) const;
    [[nodiscard]] bool boundaryFromLeft(std::uint32_t at) const;
    [[nodiscard]] std::uint32_t paragraphStart(std::uint32_t at) const;
    [[nodiscard]] std::uint32_t paragraphEnd(std::uint32_t at) const;
    [[nodiscard]] std::uint32_t size() const { return static_cast<std::uint32_t>(m_text.size()); }

    Options m_options;
    std::string m_text;
    std::uint32_t m_length = 0;
    std::uint64_t m_revision = 0;
    std::uint64_t m_textRevision = 0;
    Selection m_selection;
    std::deque<Edit> m_undo;  ///< the newest last
    std::vector<Edit> m_redo; ///< the next to redo last
    std::size_t m_historyBytes = 0;
    bool m_open = false; ///< the newest step may take more typing or erasing
    std::string m_composition;
    std::uint32_t m_compositionCaret = 0;
    std::string m_display; ///< the text with the composition, while there is one
};

} // namespace imlui::text

module :private;

namespace imlui::text {

namespace {

constexpr char32_t editReplacement = 0xFFFD;

/// A code point read from bytes that may not be valid UTF-8: `size` bytes, `valid` false for an invalid sequence (its
/// maximal subpart, at least one byte, as Unicode's U+FFFD substitution counts it).
struct EditDecoded {
    char32_t c = 0;
    std::uint32_t size = 0;
    bool valid = false;
};

EditDecoded editDecode(std::string_view s, std::size_t at) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(s[at + i]); };
    const unsigned char lead = byte(0);
    if (lead < 0x80) return {lead, 1, true};
    const std::uint32_t need = lead < 0xC2 ? 0 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : lead < 0xF5 ? 4 : 0;
    if (need == 0) return {editReplacement, 1, false};
    char32_t c = lead & (need == 2 ? 0x1Fu : need == 3 ? 0x0Fu : 0x07u);
    std::uint32_t i = 1;
    for (; i < need && at + i < s.size(); ++i) {
        unsigned char lo = 0x80, hi = 0xBF;
        if (i == 1) { // too long a form, a surrogate, past U+10FFFF
            if (lead == 0xE0) lo = 0xA0;
            if (lead == 0xED) hi = 0x9F;
            if (lead == 0xF0) lo = 0x90;
            if (lead == 0xF4) hi = 0x8F;
        }
        const unsigned char b = byte(i);
        if (b < lo || b > hi) break;
        c = (c << 6) | (b & 0x3Fu);
    }
    if (i < need) return {editReplacement, i, false};
    return {c, need, true};
}

void editAppend(std::string& out, char32_t c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

/// `s` made valid: up to a NUL, U+FFFD for each invalid sequence, "\r\n" and "\r" as "\n".
std::string editValid(std::string_view s) {
    if (const std::size_t nul = s.find('\0'); nul != std::string_view::npos) s = s.substr(0, nul);
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        const EditDecoded d = editDecode(s, i);
        if (!d.valid) {
            editAppend(out, editReplacement);
        } else if (d.c == '\r') {
            out += '\n';
            if (i + 1 < s.size() && s[i + 1] == '\n') ++i;
        } else {
            out.append(s.substr(i, d.size));
        }
        i += d.size;
    }
    return out;
}

/// The code points of valid UTF-8.
std::uint32_t editCount(std::string_view s) {
    return static_cast<std::uint32_t>(
        std::ranges::count_if(s, [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

std::uint32_t editNextPoint(std::string_view s, std::uint32_t at) {
    if (at < s.size()) ++at;
    while (at < s.size() && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80)
        ++at;
    return at;
}

std::uint32_t editPreviousPoint(std::string_view s, std::uint32_t at) {
    if (at > 0) --at;
    while (at > 0 && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80)
        --at;
    return at;
}

/// The code point at `at` of valid UTF-8; 0 at the end.
char32_t editPointAt(std::string_view s, std::uint32_t at) { return at < s.size() ? editDecode(s, at).c : 0; }

/// ImGui's ImCharIsBlankW.
bool editIsBlank(char32_t c) { return c == ' ' || c == '\t' || c == 0x3000; }

/// ImGui's ImCharIsSeparatorW.
bool editIsSeparator(char32_t c) {
    static constexpr auto separators = std::to_array<char32_t>(
        {',', 0x3001, '.', 0x3002, ';', 0xFF1B, '(',  0xFF08, ')', 0xFF09, '{',    0xFF5B, '}', 0xFF5D, '[', 0x300C,
         ']', 0x300D, '|', 0xFF5C, '!', 0xFF01, '\\', 0xFFE5, '/', 0x30FB, 0xFF0F, '\n',   '\r'});
    return std::ranges::find(separators, c) != separators.end();
}

/// What a double click selects a run of.
enum class EditWordClass { Word, Blank, Separator };

EditWordClass editClassOf(char32_t c) {
    return editIsBlank(c) ? EditWordClass::Blank : editIsSeparator(c) ? EditWordClass::Separator : EditWordClass::Word;
}

/// What an undo step holding these counts against Options::historyBytes.
std::size_t editStepBytes(std::string_view removed, std::string_view inserted) {
    constexpr std::size_t stepOverhead = 64; // the step's own fields
    return stepOverhead + removed.size() + inserted.size();
}

/// Whether typing `next` after `last` starts a word: blanks after what isn't a blank.
bool editStartsWord(std::string_view last, std::string_view next) {
    const auto white = [](char32_t c) { return editIsBlank(c) || c == '\n'; };
    if (last.empty() || next.empty()) return false;
    const char32_t before = editPointAt(last, editPreviousPoint(last, static_cast<std::uint32_t>(last.size())));
    return white(editPointAt(next, 0)) && !white(before);
}

} // namespace

EditBuffer::EditBuffer(Options options) : m_options{std::move(options)} {}

void EditBuffer::setOptions(Options options) {
    m_options = std::move(options);
    trimHistory();
}

std::string_view EditBuffer::displayText() const { return composing() ? m_display : m_text; }

bool EditBuffer::setText(std::string_view text) {
    std::string valid = editValid(text);
    if (valid == m_text) return false;
    cancelComposition();
    m_text = std::move(valid);
    m_length = editCount(m_text);
    ++m_revision;
    ++m_textRevision;
    m_selection = {snap(m_selection.anchor), snap(m_selection.caret)};
    clearHistory();
    return true;
}

bool EditBuffer::setTextSelectAll(std::string_view text) {
    const bool changed = setText(text);
    selectAll();
    return changed;
}

std::string_view EditBuffer::selectedText() const {
    return std::string_view{m_text}.substr(m_selection.begin(), m_selection.end() - m_selection.begin());
}

std::string EditBuffer::insertable(std::string_view s, Input how) const {
    const std::string valid = editValid(s);
    std::string out;
    out.reserve(valid.size());
    for (std::uint32_t i = 0; i < valid.size();) {
        const EditDecoded d = editDecode(valid, i);
        const std::uint32_t at = i;
        i += d.size;
        char32_t c = d.c;
        // Enter typed in one line is the widget's (it submits), never a character; a pasted line break is a space.
        if (c == '\n' && m_options.singleLine) {
            if (how == Input::Typed) continue;
            c = ' ';
        }
        if ((c < 0x20 && c != '\t' && c != '\n') || c == 0x7F) continue; // other control characters, as ImGui
        if (m_options.filter && !m_options.filter(c)) continue;
        if (c == d.c)
            out.append(valid, at, d.size);
        else
            editAppend(out, c);
    }
    return out;
}

bool EditBuffer::insert(std::string_view s, Input how) {
    if (m_options.readOnly) return false;
    cancelComposition();
    std::string in = insertable(s, how);
    if (in.empty()) return false;
    if (m_options.maxLength) {
        const std::uint32_t others = m_length - editCount(selectedText());
        const std::uint32_t room = *m_options.maxLength > others ? *m_options.maxLength - others : 0;
        if (editCount(in) > room) {
            std::uint32_t cut = 0;
            for (std::uint32_t n = 0; n < room; ++n)
                cut = editNextPoint(in, cut);
            in.resize(clusterStart(in, cut));
            if (in.empty()) return false;
        }
    }
    edit(m_selection.begin(), m_selection.end() - m_selection.begin(), in,
         how == Input::Typed ? EditKind::Typing : EditKind::Other);
    return true;
}

bool EditBuffer::eraseSelection() {
    if (m_options.readOnly || !hasSelection()) return false;
    cancelComposition();
    edit(m_selection.begin(), m_selection.end() - m_selection.begin(), {}, EditKind::Other);
    return true;
}

bool EditBuffer::eraseBackward() {
    if (hasSelection()) return eraseSelection();
    if (m_options.readOnly || m_selection.caret == 0) return false;
    cancelComposition();
    const std::uint32_t from = previousCluster(m_selection.caret);
    edit(from, m_selection.caret - from, {}, EditKind::Backspace);
    return true;
}

bool EditBuffer::eraseForward() {
    if (hasSelection()) return eraseSelection();
    if (m_options.readOnly || m_selection.caret >= size()) return false;
    cancelComposition();
    edit(m_selection.caret, nextCluster(m_selection.caret) - m_selection.caret, {}, EditKind::Delete);
    return true;
}

bool EditBuffer::eraseWordBackward() {
    if (hasSelection()) return eraseSelection();
    if (m_options.readOnly || m_selection.caret == 0) return false;
    cancelComposition();
    const std::uint32_t from = previousWord(m_selection.caret);
    edit(from, m_selection.caret - from, {}, EditKind::Other);
    return true;
}

bool EditBuffer::eraseWordForward() {
    if (hasSelection()) return eraseSelection();
    if (m_options.readOnly || m_selection.caret >= size()) return false;
    cancelComposition();
    edit(m_selection.caret, nextWord(m_selection.caret) - m_selection.caret, {}, EditKind::Other);
    return true;
}

void EditBuffer::edit(std::uint32_t at, std::uint32_t count, std::string_view with, EditKind kind) {
    const auto caret = at + static_cast<std::uint32_t>(with.size());
    Edit e{.at = at,
           .removed = m_text.substr(at, count),
           .inserted = std::string{with},
           .before = m_selection,
           .after = {caret, caret},
           .kind = kind};
    splice(at, count, with);
    m_selection = e.after;
    keep(std::move(e));
}

void EditBuffer::splice(std::uint32_t at, std::uint32_t count, std::string_view with) {
    m_length = m_length - editCount(std::string_view{m_text}.substr(at, count)) + editCount(with);
    m_text.replace(at, count, with);
    ++m_revision;
    ++m_textRevision;
}

void EditBuffer::keep(Edit e) {
    for (const Edit& r : m_redo)
        m_historyBytes -= editStepBytes(r.removed, r.inserted);
    m_redo.clear();
    const bool open = m_open;
    m_open = e.kind != EditKind::Other;
    if (m_options.historySteps == 0) {
        clearHistory();
        return;
    }
    if (open && !m_undo.empty()) {
        Edit& last = m_undo.back();
        const std::size_t added = e.removed.size() + e.inserted.size();
        bool merged = false;
        if (e.kind == EditKind::Typing && last.kind == EditKind::Typing && e.removed.empty() &&
            e.at == last.at + last.inserted.size() && !editStartsWord(last.inserted, e.inserted)) {
            last.inserted += e.inserted;
            merged = true;
        } else if (e.kind == EditKind::Backspace && last.kind == EditKind::Backspace &&
                   e.at + e.removed.size() == last.at) {
            last.removed.insert(0, e.removed);
            last.at = e.at;
            merged = true;
        } else if (e.kind == EditKind::Delete && last.kind == EditKind::Delete && e.at == last.at) {
            last.removed += e.removed;
            merged = true;
        }
        if (merged) {
            last.after = e.after;
            m_historyBytes += added;
            trimHistory();
            return;
        }
    }
    m_historyBytes += editStepBytes(e.removed, e.inserted);
    m_undo.push_back(std::move(e));
    trimHistory();
}

void EditBuffer::trimHistory() {
    if (m_options.historySteps == 0) {
        clearHistory();
        return;
    }
    const auto bytesOf = [](const Edit& e) { return editStepBytes(e.removed, e.inserted); };
    while (historySteps() > 1 && (historySteps() > m_options.historySteps || m_historyBytes > m_options.historyBytes)) {
        if (m_redo.empty()) {
            m_historyBytes -= bytesOf(m_undo.front());
            m_undo.pop_front();
        } else {
            m_historyBytes -= bytesOf(m_redo.front()); // the furthest to redo
            m_redo.erase(m_redo.begin());
        }
    }
}

bool EditBuffer::canUndo() const { return !m_options.readOnly && !m_undo.empty(); }

bool EditBuffer::canRedo() const { return !m_options.readOnly && !m_redo.empty(); }

bool EditBuffer::undo() {
    if (!canUndo()) return false;
    cancelComposition();
    Edit e = std::move(m_undo.back());
    m_undo.pop_back();
    splice(e.at, static_cast<std::uint32_t>(e.inserted.size()), e.removed);
    m_selection = e.before;
    m_redo.push_back(std::move(e));
    m_open = false;
    return true;
}

bool EditBuffer::redo() {
    if (!canRedo()) return false;
    cancelComposition();
    Edit e = std::move(m_redo.back());
    m_redo.pop_back();
    splice(e.at, static_cast<std::uint32_t>(e.removed.size()), e.inserted);
    m_selection = e.after;
    m_undo.push_back(std::move(e));
    m_open = false;
    return true;
}

void EditBuffer::breakUndo() { m_open = false; }

void EditBuffer::clearHistory() {
    m_undo.clear();
    m_redo.clear();
    m_historyBytes = 0;
    m_open = false;
}

void EditBuffer::place(Selection s) {
    cancelComposition();
    m_open = false;
    m_selection = s;
}

void EditBuffer::moveCaret(std::uint32_t to, bool extend) { place({extend ? m_selection.anchor : to, to}); }

void EditBuffer::moveToPreviousCluster(bool extend) {
    if (!extend && hasSelection()) return moveCaret(m_selection.begin(), false);
    moveCaret(previousCluster(m_selection.caret), extend);
}

void EditBuffer::moveToNextCluster(bool extend) {
    if (!extend && hasSelection()) return moveCaret(m_selection.end(), false);
    moveCaret(nextCluster(m_selection.caret), extend);
}

void EditBuffer::moveToPreviousWord(bool extend) {
    if (!extend && hasSelection()) return moveCaret(m_selection.begin(), false);
    moveCaret(previousWord(m_selection.caret), extend);
}

void EditBuffer::moveToNextWord(bool extend) {
    if (!extend && hasSelection()) return moveCaret(m_selection.end(), false);
    moveCaret(nextWord(m_selection.caret), extend);
}

void EditBuffer::moveToParagraphStart(bool extend) {
    moveCaret(paragraphStart(extend ? m_selection.caret : m_selection.begin()), extend);
}

void EditBuffer::moveToParagraphEnd(bool extend) {
    moveCaret(paragraphEnd(extend ? m_selection.caret : m_selection.end()), extend);
}

void EditBuffer::moveToTextStart(bool extend) { moveCaret(0, extend); }

void EditBuffer::moveToTextEnd(bool extend) { moveCaret(size(), extend); }

void EditBuffer::moveTo(std::uint32_t offset, bool extend) { moveCaret(snap(offset), extend); }

void EditBuffer::select(std::uint32_t from, std::uint32_t to) { place({snap(from), snap(to)}); }

void EditBuffer::selectAll() { place({0, size()}); }

void EditBuffer::selectWordAt(std::uint32_t offset) {
    if (m_options.password) return selectAll();
    const std::uint32_t at = snap(offset);
    std::uint32_t probe = at;
    if (probe == size() || m_text[probe] == '\n') {
        if (probe == 0 || m_text[previousCluster(probe)] == '\n') return place({at, at});
        probe = previousCluster(probe);
    }
    const auto classAt = [&](std::uint32_t i) { return editClassOf(editPointAt(m_text, i)); };
    const EditWordClass c = classAt(probe);
    std::uint32_t begin = probe, end = nextCluster(probe);
    while (begin > 0) {
        const std::uint32_t before = previousCluster(begin);
        if (m_text[before] == '\n' || classAt(before) != c) break;
        begin = before;
    }
    while (end < size() && m_text[end] != '\n' && classAt(end) == c)
        end = nextCluster(end);
    place({begin, end});
}

void EditBuffer::selectParagraphAt(std::uint32_t offset) {
    const std::uint32_t at = std::min(offset, size());
    const std::uint32_t end = paragraphEnd(at);
    place({paragraphStart(at), end < size() ? end + 1 : end});
}

std::uint32_t EditBuffer::paragraphStart(std::uint32_t at) const {
    if (at == 0) return 0;
    const std::size_t eol = m_text.rfind('\n', at - 1);
    return eol == std::string::npos ? 0 : static_cast<std::uint32_t>(eol + 1);
}

std::uint32_t EditBuffer::paragraphEnd(std::uint32_t at) const {
    const std::size_t eol = m_text.find('\n', at);
    return eol == std::string::npos ? size() : static_cast<std::uint32_t>(eol);
}

std::uint32_t EditBuffer::snap(std::uint32_t offset) const {
    return static_cast<std::uint32_t>(clusterStart(m_text, std::min(offset, size())));
}

std::uint32_t EditBuffer::previousCluster(std::uint32_t offset) const {
    offset = std::min(offset, size());
    const std::uint32_t at = snap(offset);
    return at == 0 || at < offset ? at : snap(editPreviousPoint(m_text, at));
}

std::uint32_t EditBuffer::nextCluster(std::uint32_t offset) const {
    std::uint32_t at = editNextPoint(m_text, snap(offset));
    while (at < size() && clusterStart(m_text, at) != at)
        at = editNextPoint(m_text, at);
    return at;
}

bool EditBuffer::boundaryFromRight(std::uint32_t at) const {
    // ImGui's is_word_boundary_from_right: a word starts after blanks or separators, and a separator after anything
    // else. In a password nothing is.
    if (m_options.password || at == 0) return false;
    if (at >= size()) return true;
    const char32_t before = editPointAt(m_text, editPreviousPoint(m_text, at)), here = editPointAt(m_text, at);
    const bool beforeBlank = editIsBlank(before), beforeSeparator = editIsSeparator(before);
    const bool hereBlank = editIsBlank(here), hereSeparator = editIsSeparator(here);
    return ((beforeBlank || beforeSeparator) && !(hereSeparator || hereBlank)) || (hereSeparator && !beforeSeparator);
}

bool EditBuffer::boundaryFromLeft(std::uint32_t at) const {
    // ImGui's is_word_boundary_from_left (macOS's next word): a word ends before blanks, and before a separator.
    if (m_options.password || at == 0) return false;
    if (at >= size()) return true;
    const char32_t before = editPointAt(m_text, editPreviousPoint(m_text, at)), here = editPointAt(m_text, at);
    return (editIsBlank(here) && !(editIsSeparator(before) || editIsBlank(before))) ||
           (editIsSeparator(before) && !editIsSeparator(here));
}

std::uint32_t EditBuffer::previousWord(std::uint32_t offset) const {
    std::uint32_t at = previousCluster(offset);
    while (at > 0 && !boundaryFromRight(at))
        at = previousCluster(at);
    return at;
}

std::uint32_t EditBuffer::nextWord(std::uint32_t offset) const {
    std::uint32_t at = nextCluster(offset);
    while (at < size() && !(m_options.wordEnds ? boundaryFromLeft(at) : boundaryFromRight(at)))
        at = nextCluster(at);
    return at;
}

void EditBuffer::setComposition(std::string_view s, std::uint32_t caretAt) {
    if (m_options.readOnly) return;
    std::string shown;
    for (const char c : editValid(s))
        shown += c == '\n' || c == '\t' ? ' ' : c; // a composition is shown on one line
    if (shown.empty()) return cancelComposition();
    const auto at = static_cast<std::uint32_t>(clusterStart(shown, std::min<std::size_t>(caretAt, shown.size())));
    if (shown == m_composition && at == m_compositionCaret) return;
    m_composition = std::move(shown);
    m_compositionCaret = at;
    const std::string_view committed = m_text;
    m_display.assign(committed.substr(0, m_selection.begin()));
    m_display += m_composition;
    m_display += committed.substr(m_selection.end());
    ++m_revision;
}

bool EditBuffer::commitComposition(std::string_view s) {
    if (m_options.readOnly) return false;
    cancelComposition();
    return insert(s, Input::Typed);
}

void EditBuffer::cancelComposition() {
    if (!composing()) return;
    m_composition.clear();
    m_display.clear();
    m_compositionCaret = 0;
    ++m_revision;
}

EditBuffer::Range EditBuffer::compositionRange() const {
    if (!composing()) return {m_selection.caret, m_selection.caret};
    const std::uint32_t at = m_selection.begin();
    return {at, at + static_cast<std::uint32_t>(m_composition.size())};
}

std::uint32_t EditBuffer::fromDisplay(std::uint32_t offset) const {
    const Range shown = compositionRange();
    if (!composing() || offset <= shown.begin) return offset;
    return offset < shown.end ? shown.begin : m_selection.end() + (offset - shown.end);
}

EditBuffer::Selection EditBuffer::displaySelection() const {
    if (!composing()) return m_selection;
    const std::uint32_t at = m_selection.begin() + m_compositionCaret;
    return {at, at};
}

} // namespace imlui::text
