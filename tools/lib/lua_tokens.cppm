// A Lua script as tokens, for the build's and the command line's checks of an app's scripts (imlui.tools.feature_scan,
// imlui.tools.translation_scan). It parses nothing: an unfinished string or comment ends the script.
export module imlui.tools.lua_tokens;

import std;

export namespace imlui::tools {

struct Token {
    enum class Kind { Name, Symbol, String, Other };
    Kind kind = Kind::Other;
    std::string_view text; ///< as written, a string with its quotes; "" for Other
    int line = 1;          ///< 1-based, where it starts
};

/// Lua's tokens of `s`: names (keywords too), symbols (`.`, `:`, `=`, `==`, `,`, ...), strings, and the numbers as Other;
/// comments are skipped.
[[nodiscard]] std::vector<Token> tokenize(std::string_view s);
/// Whether token `i` is the name or symbol `symbol`, and whether it is a name.
[[nodiscard]] bool is(const std::vector<Token>& t, std::size_t i, std::string_view symbol);
[[nodiscard]] bool isName(const std::vector<Token>& t, std::size_t i);
/// Lua's keywords: never a variable.
[[nodiscard]] bool keyword(std::string_view s);
/// The value of a String token's text: without its quotes, its escapes replaced.
[[nodiscard]] std::string stringValue(std::string_view literal);

} // namespace imlui::tools

module :private;

namespace imlui::tools {

namespace {

bool nameStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool nameChar(char c) { return nameStart(c) || (c >= '0' && c <= '9'); }
bool digit(char c) { return c >= '0' && c <= '9'; }

/// The level of a long bracket opening at `s[i]` (`[[` 0, `[==[` 2), or -1 when there is none.
int longBracketLevel(std::string_view s, std::size_t i) {
    if (i >= s.size() || s[i] != '[') return -1;
    std::size_t j = i + 1;
    while (j < s.size() && s[j] == '=') ++j;
    if (j < s.size() && s[j] == '[') return static_cast<int>(j - i - 1);
    return -1;
}

} // namespace

std::vector<Token> tokenize(std::string_view s) {
    std::vector<Token> tokens;
    int line = 1;
    std::size_t i = 0;
    const auto countLines = [&](std::size_t from, std::size_t to) {
        for (std::size_t k = from; k < to && k < s.size(); ++k)
            if (s[k] == '\n') ++line;
    };
    // Skips a long bracket of `level` opening at `i`: the index after its close, or s.size().
    const auto skipLong = [&](std::size_t at, int level) {
        const std::string close = "]" + std::string(static_cast<std::size_t>(level), '=') + "]";
        const std::size_t end = s.find(close, at + static_cast<std::size_t>(level) + 2);
        const std::size_t after = end == std::string_view::npos ? s.size() : end + close.size();
        countLines(at, after);
        return after;
    };
    while (i < s.size()) {
        const char c = s[i];
        if (c == '\n') {
            ++line;
            ++i;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
            ++i;
        } else if (c == '-' && i + 1 < s.size() && s[i + 1] == '-') {
            if (const int level = longBracketLevel(s, i + 2); level >= 0) {
                i = skipLong(i + 2, level);
            } else {
                const std::size_t end = s.find('\n', i);
                i = end == std::string_view::npos ? s.size() : end;
            }
        } else if (nameStart(c)) {
            const std::size_t start = i;
            while (i < s.size() && nameChar(s[i])) ++i;
            tokens.push_back({Token::Kind::Name, s.substr(start, i - start), line});
        } else if (digit(c) || (c == '.' && i + 1 < s.size() && digit(s[i + 1]))) {
            const int at = line;
            while (i < s.size()) {
                const char d = s[i];
                if (nameChar(d) || d == '.') {
                    ++i;
                } else if ((d == '+' || d == '-') && (s[i - 1] == 'e' || s[i - 1] == 'E' || s[i - 1] == 'p' ||
                                                      s[i - 1] == 'P')) {
                    ++i;
                } else {
                    break;
                }
            }
            tokens.push_back({Token::Kind::Other, {}, at});
        } else if (c == '"' || c == '\'') {
            const int at = line;
            const std::size_t start = i;
            ++i;
            while (i < s.size() && s[i] != c && s[i] != '\n') {
                if (s[i] == '\\' && i + 1 < s.size()) {
                    ++i;
                    if (s[i] == '\n') {
                        ++line;
                    } else if (s[i] == 'z') { // \z skips the white space after it, newlines included
                        while (i + 1 < s.size() && std::isspace(static_cast<unsigned char>(s[i + 1]))) {
                            if (s[i + 1] == '\n') ++line;
                            ++i;
                        }
                    }
                }
                ++i;
            }
            if (i < s.size() && s[i] == c) ++i;
            tokens.push_back({Token::Kind::String, s.substr(start, i - start), at});
        } else if (const int level = longBracketLevel(s, i); level >= 0) {
            const int at = line;
            const std::size_t start = i;
            i = skipLong(i, level);
            tokens.push_back({Token::Kind::String, s.substr(start, i - start), at});
        } else {
            // A symbol: the two- and three-character ones the check tells apart from their first character.
            std::size_t length = 1;
            const std::string_view rest = s.substr(i);
            for (const std::string_view two : {"...", "..", "==", "~=", "<=", ">=", "::", "//", "<<", ">>"}) {
                if (rest.starts_with(two)) {
                    length = two.size();
                    break;
                }
            }
            tokens.push_back({Token::Kind::Symbol, s.substr(i, length), line});
            i += length;
        }
    }
    return tokens;
}

bool is(const std::vector<Token>& t, std::size_t i, std::string_view symbol) {
    return i < t.size() && (t[i].kind == Token::Kind::Name || t[i].kind == Token::Kind::Symbol) && t[i].text == symbol;
}
bool isName(const std::vector<Token>& t, std::size_t i) { return i < t.size() && t[i].kind == Token::Kind::Name; }

bool keyword(std::string_view s) {
    static constexpr std::array<std::string_view, 22> words{
        "and",   "break", "do",  "else", "elseif", "end",    "false", "for",  "function", "goto",  "if",
        "in",    "local", "nil", "not",  "or",     "repeat", "return", "then", "true",     "until", "while"};
    return std::ranges::find(words, s) != words.end();
}

std::string stringValue(std::string_view s) {
    if (const int level = longBracketLevel(s, 0); level >= 0) {
        const auto edge = static_cast<std::size_t>(level) + 2;
        s = s.size() >= 2 * edge ? s.substr(edge, s.size() - 2 * edge) : std::string_view{};
        if (s.starts_with("\r\n")) return std::string{s.substr(2)};
        return std::string{s.starts_with('\n') ? s.substr(1) : s};
    }
    if (s.size() < 2) return {};
    s = s.substr(1, s.size() - 2);
    std::string out;
    const auto utf8 = [&](std::uint32_t c) {
        if (c < 0x80) {
            out += static_cast<char>(c);
            return;
        }
        const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
        out += static_cast<char>((more == 1 ? 0xC0U : more == 2 ? 0xE0U : 0xF0U) | (c >> (6 * more)));
        for (int k = more - 1; k >= 0; --k)
            out += static_cast<char>(0x80U | ((c >> (6 * k)) & 0x3FU));
    };
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 >= s.size()) {
            out += s[i];
            continue;
        }
        const char c = s[++i];
        // `\a` to `\v` as their characters; `\"`, `\'`, `\\` and a line break stand for themselves.
        constexpr std::string_view names = "abfnrtv";
        constexpr std::string_view values = "\a\b\f\n\r\t\v";
        std::uint32_t code = 0;
        if (const auto at = names.find(c); at != std::string_view::npos) {
            out += values[at];
        } else if (c == 'z') {
            while (i + 1 < s.size() && std::isspace(static_cast<unsigned char>(s[i + 1])))
                ++i;
        } else if (c == 'x') {
            const auto digits = s.substr(i + 1, 2);
            std::from_chars(digits.data(), digits.data() + digits.size(), code, 16);
            out += static_cast<char>(code);
            i += digits.size();
        } else if (digit(c)) {
            std::size_t n = 1;
            while (n < 3 && i + n < s.size() && digit(s[i + n]))
                ++n;
            std::from_chars(s.data() + i, s.data() + i + n, code);
            out += static_cast<char>(code);
            i += n - 1;
        } else if (c == 'u' && i + 1 < s.size() && s[i + 1] == '{') {
            const std::size_t end = std::min(s.find('}', i), s.size());
            std::from_chars(s.data() + i + 2, s.data() + end, code, 16);
            utf8(std::min(code, std::uint32_t{0x10FFFF}));
            i = end;
        } else {
            out += c;
        }
    }
    return out;
}

} // namespace imlui::tools
