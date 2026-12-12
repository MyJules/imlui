// Inline Markdown as text spans: the markdown feature (imlui_add_app's FEATURES markdown), which a Text's
// `format = "markdown"` reads through the core's hook (imlui.text.markdown_format; linked.cppm sets it).
//
// A small subset, and nothing else: what isn't below stays as it is typed.
//
//   **bold** __bold__   a pair of markers with no blank inside next to them; `__` not in the middle of a word
//   ~~struck~~          likewise
//   `code`              as many backticks on both ends; nothing inside is markup; one space on each side is dropped
//   [text](target)      the text may hold the above; the target has no blanks and balanced parentheses, or is <in
//   these>
//   \*                  a backslash before ASCII punctuation: that character
//
// No italics (there is no face for them): `*` and `_` alone are text. No blocks (headings, lists, quotes, fences), no
// HTML, no bare URLs, no link titles. A line break is a line break, and a blank line ends what is open, as it ends a
// paragraph in Markdown.
//
// Any input is valid, and takes time in proportion to its length (a link's target is at most maxLinkTarget bytes).
export module imlui.features.markdown;

import std;

import imlui.text.text_span;

export namespace imlui::markdown {

using text::TextSpan;

/// The longest link target read (bytes); a longer one leaves the link as typed.
inline constexpr std::size_t maxLinkTarget = 2048;

/// `text` as spans: adjacent parts that look the same are one, none is empty.
[[nodiscard]] std::vector<TextSpan> toSpans(std::string_view text);

} // namespace imlui::markdown

module :private;

namespace imlui::markdown {

namespace {

bool isBlank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
bool isPunctuation(char c) { return c > ' ' && c < 127 && !std::isalnum(static_cast<unsigned char>(c)); }
bool isWord(char c) { return static_cast<unsigned char>(c) >= 0x80 || std::isalnum(static_cast<unsigned char>(c)); }

/// A piece of a paragraph: text, or a marker that is text until it finds its partner.
struct Piece {
    enum class Kind { Text, Code, Bold, Strike, LinkStart, LinkEnd };
    Kind kind = Kind::Text;
    std::string_view text;   ///< what it shows as text
    std::string_view target; ///< a LinkEnd's
    bool paired = false;
    bool closes = false; ///< a paired marker: the second one
};

class Paragraph {
public:
    Paragraph(std::string_view text, std::vector<TextSpan>& out) : m_text{text} {
        findCode();
        findParentheses();
        split();
        write(out);
    }

private:
    /// The length of the run of `c` at `at`.
    [[nodiscard]] std::size_t runAt(std::size_t at, char c) const {
        const std::size_t end = m_text.find_first_not_of(c, at);
        return (end == std::string_view::npos ? m_text.size() : end) - at;
    }

    /// Where the next run of as many backticks as the one at each position starts: in one pass from the end, so a
    /// text of nothing but backticks doesn't search it all for each.
    void findCode() {
        std::unordered_map<std::size_t, std::size_t> next; // the length of a run -> its start
        for (std::size_t end = m_text.size(); end > 0;) {
            if (m_text[end - 1] != '`') {
                --end;
                continue;
            }
            std::size_t start = end - 1;
            while (start > 0 && m_text[start - 1] == '`')
                --start;
            const auto [it, added] = next.try_emplace(end - start, start);
            if (!added) m_codeEnd.emplace(start, std::exchange(it->second, start));
            end = start;
        }
    }

    /// Where each parenthesis closes, with no blank on the way: also in one pass.
    void findParentheses() {
        std::vector<std::size_t> open;
        for (std::size_t i = 0; i < m_text.size(); ++i) {
            const char c = m_text[i];
            if (static_cast<unsigned char>(c) <= ' ') {
                open.clear();
            } else if (c == '(') {
                open.push_back(i);
            } else if (c == ')' && !open.empty()) {
                m_parenEnd.emplace(open.back(), i);
                open.pop_back();
            }
        }
    }

    /// The target in the `](target)` at `at`, and the bytes of it all.
    [[nodiscard]] std::optional<std::pair<std::string_view, std::size_t>> linkTarget(std::size_t at) const {
        const std::string_view s = m_text.substr(at, maxLinkTarget + 5);
        if (s.starts_with("](<")) {
            const std::size_t end = s.find_first_of(">\n", 3);
            if (end == std::string_view::npos || end == 3 || !s.substr(end).starts_with(">)")) return std::nullopt;
            return std::pair{s.substr(3, end - 3), end + 2};
        }
        if (!s.starts_with("](")) return std::nullopt;
        const auto close = m_parenEnd.find(at + 1);
        if (close == m_parenEnd.end()) return std::nullopt;
        const std::size_t size = close->second - at - 2;
        if (size == 0 || size > maxLinkTarget) return std::nullopt;
        return std::pair{s.substr(2, size), size + 3};
    }

    void add(Piece::Kind kind, std::size_t at, std::size_t size) {
        if (size == 0) return;
        if (kind == Piece::Kind::Text && !m_pieces.empty() && m_pieces.back().kind == kind &&
            m_pieces.back().text.data() + m_pieces.back().text.size() == m_text.data() + at) {
            m_pieces.back().text = {m_pieces.back().text.data(), m_pieces.back().text.size() + size};
            return;
        }
        m_pieces.emplace_back(kind, m_text.substr(at, size));
    }

    /// A run of `c` (`*`, `_` or `~`) at `at`: the pair of them that may open or close, and the rest as text.
    std::size_t marker(std::size_t at) {
        const char c = m_text[at];
        const std::size_t run = runAt(at, c), end = at + run;
        const bool before = at > 0, after = end < m_text.size();
        bool opens = after && !isBlank(m_text[end]), closes = before && !isBlank(m_text[at - 1]);
        if (c == '_') {
            opens = opens && !(before && isWord(m_text[at - 1]));
            closes = closes && !(after && isWord(m_text[end]));
        }
        if (run < 2 || run > (c == '~' ? 2u : 3u) || (!opens && !closes)) {
            add(Piece::Kind::Text, at, run);
            return end;
        }
        const Piece::Kind kind = c == '~' ? Piece::Kind::Strike : Piece::Kind::Bold;
        // The partner: the last marker of this kind still open, with something in between.
        std::size_t& open = m_open[c == '~' ? 0 : c == '*' ? 1 : 2];
        const bool pairs = closes && open != none && open + 1 < m_pieces.size();
        const std::size_t extra = run - 2; // of `***`: text, on the inner side
        if (pairs) add(Piece::Kind::Text, at, extra);
        const std::size_t own = m_pieces.size();
        add(kind, pairs ? at + extra : at, 2);
        if (pairs) {
            m_pieces[open].paired = m_pieces[own].paired = m_pieces[own].closes = true;
            open = none;
        } else {
            add(Piece::Kind::Text, at + 2, extra);
            if (opens) open = own;
        }
        return end;
    }

    void split() {
        std::size_t i = 0;
        while (i < m_text.size()) {
            const char c = m_text[i];
            if (c == '\\' && i + 1 < m_text.size() && isPunctuation(m_text[i + 1])) {
                add(Piece::Kind::Text, i + 1, 1); // apart from the text before it: the backslash is between them
                i += 2;
            } else if (c == '`') {
                const std::size_t run = runAt(i, c);
                const auto end = m_codeEnd.find(i);
                if (end == m_codeEnd.end()) {
                    add(Piece::Kind::Text, i, run);
                    i += run;
                    continue;
                }
                std::size_t a = i + run, b = end->second;
                if (b - a > 2 && m_text[a] == ' ' && m_text[b - 1] == ' ' &&
                    m_text.substr(a, b - a).find_first_not_of(' ') != std::string_view::npos) {
                    ++a;
                    --b;
                }
                add(Piece::Kind::Code, a, b - a);
                i = end->second + run;
            } else if (c == '*' || c == '_' || c == '~') {
                i = marker(i);
            } else if (c == '[') {
                m_brackets.push_back(m_pieces.size());
                add(Piece::Kind::LinkStart, i++, 1);
            } else if (c == ']' && !m_brackets.empty()) {
                const std::size_t start = m_brackets.back();
                m_brackets.pop_back();
                const auto target = start + 1 < m_pieces.size() ? linkTarget(i) : std::nullopt;
                if (!target) {
                    add(Piece::Kind::Text, i++, 1);
                    continue;
                }
                m_pieces[start].paired = true;
                m_pieces[start].target = target->first;
                m_pieces.emplace_back(Piece::Kind::LinkEnd).paired = true;
                m_brackets.clear(); // a link holds no link: the brackets around it are text
                i += target->second;
            } else {
                const std::size_t next = m_text.find_first_of("\\`*_~[]", i + 1);
                const std::size_t end = next == std::string_view::npos ? m_text.size() : next;
                add(Piece::Kind::Text, i, end - i);
                i = end;
            }
        }
    }

    void write(std::vector<TextSpan>& out) const {
        TextSpan look;            // without its text
        int bold = 0, struck = 0; // how many pairs are open around here
        for (const Piece& p : m_pieces) {
            if (p.paired) {
                switch (p.kind) {
                case Piece::Kind::Bold: look.bold = (bold += p.closes ? -1 : 1) > 0; break;
                case Piece::Kind::Strike: look.strikethrough = (struck += p.closes ? -1 : 1) > 0; break;
                case Piece::Kind::LinkStart: look.link = p.target; break;
                case Piece::Kind::LinkEnd: look.link.clear(); break;
                default: break;
                }
                continue;
            }
            look.code = p.kind == Piece::Kind::Code;
            if (!out.empty()) {
                std::string last = std::exchange(out.back().text, {});
                const bool same = look == out.back();
                out.back().text = std::move(last);
                if (same) {
                    out.back().text += p.text;
                    continue;
                }
            }
            out.push_back(look);
            out.back().text = p.text;
        }
    }

    static constexpr std::size_t none = std::numeric_limits<std::size_t>::max();
    std::string_view m_text;
    std::unordered_map<std::size_t, std::size_t> m_codeEnd;  ///< a run of backticks -> the run that closes it
    std::unordered_map<std::size_t, std::size_t> m_parenEnd; ///< a `(` -> its `)`
    std::vector<Piece> m_pieces;
    std::array<std::size_t, 3> m_open{none, none, none}; ///< the last piece that opened a ~~, **, __ and is alone
    std::vector<std::size_t> m_brackets;                 ///< the open `[`, innermost last
};

} // namespace

std::vector<TextSpan> toSpans(std::string_view text) {
    std::vector<TextSpan> spans;
    // Paragraph by paragraph, each with the blank line that ends it.
    std::size_t start = 0;
    for (std::size_t line = 0; line < text.size();) {
        const std::size_t eol = text.find('\n', line);
        const std::size_t next = eol == std::string_view::npos ? text.size() : eol + 1;
        if (next == text.size() ||
            text.substr(line, next - line).find_first_not_of(" \t\r\n") == std::string_view::npos) {
            Paragraph{text.substr(start, next - start), spans};
            start = next;
        }
        line = next;
    }
    return spans;
}

} // namespace imlui::markdown
