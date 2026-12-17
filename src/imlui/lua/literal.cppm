// Lua literals as text: a value written as a Lua table constructor of literals (tables, strings, numbers, booleans,
// nil), read back without running Lua. The form the app's saved files take (`savedState`, a DockSpace's saved
// arrangement, ApplicationWindow { persist }): `{ dark = false, size = 14, tabs = { "a", "b" } }`. A file can't run
// code, however it was changed.
export module imlui.lua.literal;

import std;

import lua;

export namespace imlui::luaui {

/// Tables nested deeper than this are malformed.
inline constexpr int literalMaxDepth = 32;

/// Pushes the value `text` writes: a table constructor of literals, a string, a number (an integer when written without
/// a point or an exponent and in range), `true`, `false` or `nil`, optionally after `return`. Keys are names
/// (`dark = ...`), `[literal] = ...` (a string, number or boolean) or positions; `--` comments are skipped. Strings take
/// the escapes `\n`, `\t`, `\r`, `\\`, `\"`, `\'` and `\ddd`. False (nothing pushed, `error` says where) when it is
/// malformed.
[[nodiscard]] bool pushLiteral(lua::State* state, std::string_view text, std::string& error);

} // namespace imlui::luaui

module :private;

namespace imlui::luaui {

namespace {

class LiteralParser {
public:
    LiteralParser(lua::State* state, std::string_view text) : m_state{state}, m_text{text} {}

    bool parse(std::string& error) {
        const int top = lua::gettop(m_state);
        skipSpace();
        if (m_text.substr(m_pos, 6) == "return" && (m_pos + 6 == m_text.size() || !nameChar(m_text[m_pos + 6])))
            m_pos += 6;
        if (value(0)) {
            skipSpace();
            if (m_pos == m_text.size()) return true;
            fail("unexpected text after the value");
        }
        lua::settop(m_state, top);
        error = std::move(m_error);
        return false;
    }

private:
    void fail(std::string_view what) {
        if (m_error.empty()) m_error = std::format("{} at character {}", what, m_pos + 1);
    }

    void skipSpace() {
        while (m_pos < m_text.size()) {
            const char c = m_text[m_pos];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++m_pos;
            } else if (m_text.substr(m_pos, 2) == "--") {
                while (m_pos < m_text.size() && m_text[m_pos] != '\n')
                    ++m_pos;
            } else {
                return;
            }
        }
    }

    [[nodiscard]] static bool nameStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
    [[nodiscard]] static bool nameChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

    std::string_view name() {
        const std::size_t start = m_pos;
        while (m_pos < m_text.size() && nameChar(m_text[m_pos]))
            ++m_pos;
        return m_text.substr(start, m_pos - start);
    }

    /// Pushes one value. False on an error.
    bool value(int depth) {
        skipSpace();
        if (m_pos >= m_text.size()) {
            fail("a value is missing");
            return false;
        }
        const char c = m_text[m_pos];
        if (c == '{') return table(depth);
        if (c == '"' || c == '\'') return string();
        if (c == '-' || c == '.' || std::isdigit(static_cast<unsigned char>(c))) return number();
        if (nameStart(c)) {
            const std::size_t at = m_pos;
            const std::string_view word = name();
            if (word == "nil") {
                lua::pushnil(m_state);
            } else if (word == "true" || word == "false") {
                lua::pushboolean(m_state, word == "true");
            } else {
                m_pos = at;
                fail("a value (a table, string, number, boolean or nil) expected");
                return false;
            }
            return true;
        }
        fail("a value (a table, string, number, boolean or nil) expected");
        return false;
    }

    bool number() {
        const char* first = m_text.data() + m_pos;
        const char* last = m_text.data() + m_text.size();
        double d = 0.0;
        const auto [end, ec] = std::from_chars(first, last, d);
        if (ec != std::errc{} || !std::isfinite(d)) {
            fail("a malformed number");
            return false;
        }
        // Written without a point or an exponent: an integer, as Lua reads it (a float when out of range).
        const std::string_view token{first, end};
        lua::Integer i = 0;
        const auto [intEnd, intEc] = std::from_chars(first, end, i);
        if (token.find_first_of(".eE") == std::string_view::npos && intEc == std::errc{} && intEnd == end)
            lua::pushinteger(m_state, i);
        else
            lua::pushnumber(m_state, d);
        m_pos += token.size();
        return true;
    }

    bool string() {
        const char quote = m_text[m_pos++];
        std::string s;
        while (true) {
            if (m_pos >= m_text.size() || m_text[m_pos] == '\n') {
                fail("an unfinished string");
                return false;
            }
            const char c = m_text[m_pos++];
            if (c == quote) break;
            if (c != '\\') {
                s += c;
                continue;
            }
            if (m_pos >= m_text.size()) {
                fail("an unfinished string");
                return false;
            }
            const char e = m_text[m_pos++];
            switch (e) {
            case 'n': s += '\n'; break;
            case 't': s += '\t'; break;
            case 'r': s += '\r'; break;
            case '\\':
            case '"':
            case '\'': s += e; break;
            default:
                if (std::isdigit(static_cast<unsigned char>(e))) {
                    // \ddd: up to three decimal digits, a byte
                    int code = e - '0';
                    for (int i = 0;
                         i < 2 && m_pos < m_text.size() && std::isdigit(static_cast<unsigned char>(m_text[m_pos])); ++i)
                        code = code * 10 + (m_text[m_pos++] - '0');
                    if (code > 255) {
                        fail("an escape past 255 in a string");
                        return false;
                    }
                    s += static_cast<char>(code);
                } else {
                    fail("an unknown escape in a string");
                    return false;
                }
            }
        }
        lua::pushstring(m_state, s);
        return true;
    }

    /// `[literal] =`: pushes the key. False on an error.
    bool bracketKey(int depth) {
        ++m_pos; // '['
        skipSpace();
        if (m_pos < m_text.size() && m_text[m_pos] == '{') {
            fail("a key must be a string, number or boolean");
            return false;
        }
        if (!value(depth)) return false;
        if (lua::type(m_state, -1) == lua::Type::Nil) {
            fail("a key can't be nil");
            return false;
        }
        skipSpace();
        if (m_text.substr(m_pos, 1) != "]") {
            fail("']' expected");
            return false;
        }
        ++m_pos;
        skipSpace();
        if (m_text.substr(m_pos, 1) != "=") {
            fail("'=' expected");
            return false;
        }
        ++m_pos;
        return true;
    }

    bool table(int depth) {
        if (depth >= literalMaxDepth) {
            fail("tables nested too deep");
            return false;
        }
        ++m_pos; // '{'
        lua::checkstack(m_state, 4);
        lua::newtable(m_state);
        const int t = lua::gettop(m_state);
        lua::Integer n = 0;
        while (true) {
            skipSpace();
            if (m_pos >= m_text.size()) {
                fail("an unfinished table ('}' missing)");
                return false;
            }
            if (m_text[m_pos] == '}') {
                ++m_pos;
                return true;
            }
            // `name = value`, `[key] = value` or a positional value
            const std::size_t at = m_pos;
            bool keyed = false;
            if (nameStart(m_text[m_pos])) {
                const std::string_view key = name();
                skipSpace();
                if (m_pos < m_text.size() && m_text[m_pos] == '=' && m_text.substr(m_pos, 2) != "==") {
                    ++m_pos;
                    lua::pushstring(m_state, key);
                    keyed = true;
                } else {
                    m_pos = at;
                }
            } else if (m_text[m_pos] == '[') {
                if (!bracketKey(depth + 1)) return false;
                keyed = true;
            }
            if (!value(depth + 1)) return false;
            if (keyed) {
                lua::rawset(m_state, t);
            } else {
                ++n;
                lua::rawseti(m_state, t, n);
            }
            skipSpace();
            if (m_pos < m_text.size() && (m_text[m_pos] == ',' || m_text[m_pos] == ';')) {
                ++m_pos;
            } else if (m_pos >= m_text.size() || m_text[m_pos] != '}') {
                fail("',' or '}' expected");
                return false;
            }
        }
    }

    lua::State* m_state;
    std::string_view m_text;
    std::size_t m_pos = 0;
    std::string m_error;
};

} // namespace

bool pushLiteral(lua::State* state, std::string_view text, std::string& error) {
    lua::checkstack(state, 8);
    LiteralParser parser{state, text};
    return parser.parse(error);
}

} // namespace imlui::luaui
