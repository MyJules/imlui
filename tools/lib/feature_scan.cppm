// The build's check that an app's scripts use no optional feature its program doesn't link (imlui_rc
// --check-features, which imlui_add_resources runs for a program's own manifests: cmake/ImluiFeatures.cmake). It reads
// a script as Lua tokens, so a name in a comment or a string is no use of it, and reports the first use of each name of
// a feature the program doesn't link, with its line. A script that makes the name its own (`local audio`, a parameter,
// `audio = ...`, a `for` variable, `function audio()`) uses its own, not the feature's: no use is reported for that
// name anywhere in the file. A use is the bare name (`DatePicker { }`, `audio:play()`) or a field of `ui`
// (`ui.DatePicker`); another table's field of the same name (`settings.audio`) is the script's own data. A miss is
// better than a wrong warning: the check knows no scope. Nor C++: a program's own singleton or element type of a
// feature's name comes from the program itself, which the build runs for it (its own_names.txt).
export module imlui.tools.feature_scan;

import std;

export namespace imlui::tools {

/// The first use in a script of one name of a feature the program doesn't link.
struct FeatureNameUse {
    std::string name;
    int line = 0;      ///< 1-based
    int laterUses = 0; ///< the uses after it, in the same script
};

/// The uses in Lua `source` of `names` (as above): one per name, at its first use, in the order of their lines.
/// Lexes what it can't parse as best it can: an unfinished string or comment ends the script.
[[nodiscard]] std::vector<FeatureNameUse> featureNameUses(std::string_view source,
                                                          const std::set<std::string, std::less<>>& names);

} // namespace imlui::tools

module :private;

namespace imlui::tools {

namespace {

struct Token {
    enum class Kind { Name, Symbol, Other };
    Kind kind = Kind::Other;
    std::string_view text;
    int line = 1;
};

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

/// Lua's tokens of `s`: names, symbols (`.`, `:`, `=`, `==`, `,`, ...) and the rest (numbers, strings) as Other;
/// comments are skipped.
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
            tokens.push_back({Token::Kind::Other, {}, at});
        } else if (const int level = longBracketLevel(s, i); level >= 0) {
            const int at = line;
            i = skipLong(i, level);
            tokens.push_back({Token::Kind::Other, {}, at});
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
    return i < t.size() && t[i].kind != Token::Kind::Other && t[i].text == symbol;
}
bool isName(const std::vector<Token>& t, std::size_t i) { return i < t.size() && t[i].kind == Token::Kind::Name; }

/// Lua's keywords: never a variable.
bool keyword(std::string_view s) {
    static constexpr std::array<std::string_view, 22> words{
        "and",   "break", "do",  "else", "elseif", "end",    "false", "for",  "function", "goto",  "if",
        "in",    "local", "nil", "not",  "or",     "repeat", "return", "then", "true",     "until", "while"};
    return std::ranges::find(words, s) != words.end();
}

} // namespace

std::vector<FeatureNameUse> featureNameUses(std::string_view source, const std::set<std::string, std::less<>>& names) {
    const std::vector<Token> t = tokenize(source);
    // The names the script makes its own, anywhere in it.
    std::set<std::string_view> own;
    const auto ownNames = [&](std::size_t from, std::size_t to) {
        for (std::size_t k = from; k < to; ++k)
            if (isName(t, k) && !keyword(t[k].text)) own.insert(t[k].text);
    };
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (!isName(t, i)) continue;
        const std::string_view word = t[i].text;
        if (word == "local") {
            // `local function f`, or `local a <const>, b`: the names up to the first thing that is neither.
            std::size_t j = i + 1;
            if (is(t, j, "function")) {
                if (isName(t, j + 1)) own.insert(t[j + 1].text);
                continue;
            }
            while (isName(t, j) && !keyword(t[j].text)) {
                own.insert(t[j].text);
                ++j;
                if (is(t, j, "<") && isName(t, j + 1) && is(t, j + 2, ">")) j += 3; // an attribute
                if (!is(t, j, ",")) break;
                ++j;
            }
        } else if (word == "function") {
            // `function f(...)`: f is the script's; `function a.b()` / `function a:b()` only adds to a. The
            // parameters are the function's.
            std::size_t j = i + 1;
            if (isName(t, j) && is(t, j + 1, "(")) own.insert(t[j].text);
            while (j < t.size() && !is(t, j, "(")) ++j;
            const std::size_t open = j;
            while (j < t.size() && !is(t, j, ")")) ++j;
            ownNames(open + 1, j);
        } else if (word == "for") {
            std::size_t j = i + 1;
            while (j < t.size() && !is(t, j, "=") && !is(t, j, "in") && !is(t, j, "do")) ++j;
            ownNames(i + 1, j);
        } else if (!keyword(word) && !is(t, i - 1, ".") && !is(t, i - 1, ":") && !(i > 0 && is(t, i - 1, "::"))) {
            // `a, b = ...`, a table's `name = ...`: assigned names are the script's.
            std::size_t j = i + 1;
            while (is(t, j, ",") && isName(t, j + 1)) j += 2;
            if (is(t, j, "=")) ownNames(i, j);
        }
    }

    std::map<std::string_view, FeatureNameUse> uses;
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (!isName(t, i)) continue;
        const std::string_view word = t[i].text;
        const auto found = names.find(word);
        if (found == names.end() || own.contains(word)) continue;
        bool use = false;
        if (i == 0 || (!is(t, i - 1, ".") && !is(t, i - 1, ":") && !is(t, i - 1, "::") && !is(t, i - 1, "goto"))) {
            use = !is(t, i + 1, "=") && !is(t, i + 1, "::");
        } else if (is(t, i - 1, ".") && i >= 2 && isName(t, i - 2) && t[i - 2].text == "ui") {
            // ui.<name>, unless ui is itself a field (`app.ui.<name>`) or the script sets it (`ui.<name> = ...`)
            use = (i < 3 || (!is(t, i - 3, ".") && !is(t, i - 3, ":"))) && !is(t, i + 1, "=");
        }
        if (!use) continue;
        if (const auto it = uses.find(word); it != uses.end()) {
            ++it->second.laterUses;
        } else {
            uses.emplace(word, FeatureNameUse{std::string{word}, t[i].line, 0});
        }
    }
    std::vector<FeatureNameUse> out;
    out.reserve(uses.size());
    for (auto& [name, use] : uses) out.push_back(std::move(use));
    std::ranges::sort(out, [](const FeatureNameUse& a, const FeatureNameUse& b) {
        return a.line != b.line ? a.line < b.line : a.name < b.name;
    });
    return out;
}

} // namespace imlui::tools
