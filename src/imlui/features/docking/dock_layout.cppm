// DockLayout: a DockSpace's arrangement as data, the form of its `layout` prop and of a saved layout.
//
// A layout is a tree: an area (a leaf: its name, the Windows docked there as tabs in order, the selected one) or a
// split of an area in two along a side, at a ratio. In Lua it is the `layout` prop's form, extended:
//
//   "name"                                                 an area with a name (no windows)
//   { area = "name", windows = { "A", "B" }, selected = "B" }  an area with tabs (each field optional)
//   { split = "left"|"right"|"up"|"down", ratio = 0.5, first, second }
//
// and the root may also have `floating = { "C" }`: Windows the layout leaves floating. A saved layout's text form is
// the same value written as a Lua table constructor; readDockLayoutText reads it back without running Lua (a small
// parser of literals: tables, strings, numbers, booleans, nil).
export module imlui.features.docking.dock_layout;

import std;

import lua;
import imlui.types.lua_convert;
import imlui.types.lua_types;

export namespace imlui {

/// A DockSpace layout read from Lua (the `layout` prop, loadLayout's argument). Reading never fails: what's wrong is
/// collected in `errors` and left out (a bad ratio is 0.5, a bad part an area without a name). A layout nested too deep
/// (one that contains itself) or of too many parts is one area without a name, and that error.
struct DockLayout {
    enum class Split { None, Left, Right, Up, Down };

    struct Node {
        Split split = Split::None;        ///< None: an area (a leaf)
        double ratio = 0.5;               ///< a split's: the share of the `split` side (`children[0]`)
        std::vector<Node> children;       ///< a split's two parts: the one on the `split` side, then the rest
        std::string area;                 ///< an area's name ("": none)
        std::vector<std::string> windows; ///< an area's Windows (layoutName, else title), in tab order
        std::string selected;             ///< an area's selected Window ("": unset)
    };

    Node root;
    std::vector<std::string> floating; ///< Windows the layout leaves floating
    std::vector<std::string> errors;   ///< what couldn't be read, each naming where ("layout[2].ratio ...")
};

/// Reads the layout value at `idx` (nil: one area without a name). `path` names it in errors ("layout").
[[nodiscard]] DockLayout readDockLayout(lua::State* state, int idx, std::string_view path);

/// Reads a layout's text form (a Lua table constructor, as writeDockLayout writes). Malformed text gives a layout whose
/// `errors` say where.
[[nodiscard]] DockLayout readDockLayoutText(lua::State* state, std::string_view text, std::string_view path);

/// Pushes the value of a layout's text form (well-formed: one writeDockLayout wrote) as a Lua table; nil if it isn't.
void pushDockLayoutText(lua::State* state, std::string_view text);

/// Appends the text form of `layout` (its errors left out) to `out`: a Lua table constructor, always a table.
void writeDockLayout(const DockLayout& layout, std::string& out);

/// Appends a split's ratio as the text form writes it (4 significant digits).
void appendDockRatio(std::string& out, double ratio);

/// Appends `s` to `out` as a Lua string literal ("..." with the quotes, backslashes and control bytes escaped).
void appendLuaString(std::string& out, std::string_view s);

/// The side name of a split ("left", ...); "" for Split::None.
[[nodiscard]] std::string_view splitName(DockLayout::Split split);

/// A saved layout handed to Lua: its text form, pushed as the table it describes (DockSpace:saveLayout(),
/// onLayoutChanged).
struct DockLayoutText {
    std::string text;
};

/// A layout from Lua: a table, or the text form (a string). An area name alone is not text: give `{ area = "name" }`.
template <>
struct LuaConvert<DockLayout> {
    static constexpr std::string_view name = "DockLayout";
    static std::string luaType(LuaTypes& types);
    static bool check(lua::State* s, int idx);
    static DockLayout get(lua::State* s, int idx);
    /// As its text form's table.
    static void push(lua::State* s, const DockLayout& layout);
};

template <>
struct LuaConvert<DockLayoutText> {
    static constexpr std::string_view name = "DockLayout";
    static std::string luaType(LuaTypes& types) { return LuaConvert<DockLayout>::luaType(types); }
    static void push(lua::State* s, const DockLayoutText& layout);
};

} // namespace imlui

module :private;

namespace imlui {
namespace {

/// Splits and tables nested deeper than this are reported (a layout that refers to itself, ...).
constexpr int maxDepth = 32;
/// And so are more areas and splits than this: the depth alone allows 2^32 (tables shared between parts).
constexpr int maxParts = 1024;

std::optional<DockLayout::Split> parseSplit(std::string_view s) {
    if (s == "left") return DockLayout::Split::Left;
    if (s == "right") return DockLayout::Split::Right;
    if (s == "up") return DockLayout::Split::Up;
    if (s == "down") return DockLayout::Split::Down;
    return std::nullopt;
}

/// Reads `t[key]` (raw) of the table at `table` as a list of strings into `out`; reports anything else.
void readNames(lua::State* state, int table, const char* key, const std::string& path, std::vector<std::string>& out,
               std::vector<std::string>& errors) {
    const lua::Type t = lua::rawgetfield(state, table, key);
    if (t == lua::Type::Table) {
        const int list = lua::gettop(state);
        const lua::Integer n = lua::lastIndex(state, list); // a nil entry is reported, the names after it kept
        for (lua::Integer i = 1; i <= n && i <= 4096; ++i) {
            if (lua::rawgeti(state, list, i) == lua::Type::String)
                out.emplace_back(lua::tostring(state, -1));
            else
                errors.push_back(std::format("{}.{}[{}] must be a window name (a string)", path, key, i));
            lua::pop(state, 1);
        }
    } else if (t != lua::Type::Nil) {
        errors.push_back(std::format("{}.{} must be a list of window names", path, key));
    }
    lua::pop(state, 1);
}

/// Reads `t[key]` (raw) of the table at `table` as a string into `out` (nil leaves it); reports anything else.
void readString(lua::State* state, int table, const char* key, const std::string& path, std::string& out,
                std::vector<std::string>& errors) {
    const lua::Type t = lua::rawgetfield(state, table, key);
    if (t == lua::Type::String)
        out = lua::tostring(state, -1);
    else if (t != lua::Type::Nil)
        errors.push_back(std::format("{}.{} must be a string", path, key));
    lua::pop(state, 1);
}

/// One read of a layout: what went wrong, and how much of it was read.
struct Reading {
    std::string_view root; ///< the layout's path
    std::vector<std::string>& errors;
    int parts = 0;      ///< areas and splits read
    bool ended = false; ///< too deep or too many: reported, the rest isn't read
};

DockLayout::Node readNode(lua::State* state, int idx, const std::string& path, int depth, Reading& reading) {
    std::vector<std::string>& errors = reading.errors;
    DockLayout::Node node;
    if (reading.ended) return node;
    if (++reading.parts > maxParts) {
        errors.push_back(std::format("{} has more than {} parts", reading.root, maxParts));
        reading.ended = true;
        return node;
    }
    const lua::Type t = lua::type(state, idx);
    if (t == lua::Type::String) {
        node.area = lua::tostring(state, idx);
        return node;
    }
    if (t == lua::Type::Nil || t == lua::Type::None) return node; // an area without a name
    if (t != lua::Type::Table) {
        errors.push_back(std::format("{} must be an area name, an area or a split table", path));
        return node;
    }
    if (depth >= maxDepth) {
        errors.push_back(std::format("{} nests deeper than {} splits", path, maxDepth));
        reading.ended = true;
        return node;
    }
    if (!lua::checkstack(state, 8)) { // per level: each keeps the part it reads on the stack
        errors.push_back(std::format("{}: out of Lua stack", path));
        reading.ended = true;
        return node;
    }
    const int table = lua::absindex(state, idx);
    if (lua::rawgetfield(state, table, "split") == lua::Type::Nil) {
        lua::pop(state, 1);
        // An area: its name, its windows, the selected one. Parts without a split are a mistake: reported.
        readString(state, table, "area", path, node.area, errors);
        readNames(state, table, "windows", path, node.windows, errors);
        readString(state, table, "selected", path, node.selected, errors);
        if (lua::rawgeti(state, table, 1) != lua::Type::Nil)
            errors.push_back(std::format("{}.split is missing (a table with parts splits its area)", path));
        lua::pop(state, 1);
        return node;
    }
    const std::string splitText = lua::isstring(state, -1) ? std::string{lua::tostring(state, -1)} : std::string{};
    lua::pop(state, 1);
    const std::optional<DockLayout::Split> split = parseSplit(splitText);
    if (!split) {
        errors.push_back(
            std::format("{}.split must be \"left\", \"right\", \"up\" or \"down\" (got \"{}\")", path, splitText));
        return node;
    }
    node.split = *split;
    const lua::Type ratioType = lua::rawgetfield(state, table, "ratio");
    if (ratioType != lua::Type::Nil) {
        const double ratio = lua::isnumber(state, -1) ? static_cast<double>(lua::tonumber(state, -1)) : -1.0;
        if (ratio > 0.0 && ratio < 1.0)
            node.ratio = ratio;
        else
            errors.push_back(std::format("{}.ratio must be between 0 and 1 (got {})", path,
                                         lua::isnumber(state, -1) ? std::format("{}", ratio)
                                                                  : std::string{lua::typeName(state, -1)}));
    }
    lua::pop(state, 1);
    node.children.reserve(2);
    for (int i = 1; i <= 2; ++i) {
        lua::rawgeti(state, table, i);
        node.children.push_back(readNode(state, -1, std::format("{}[{}]", path, i), depth + 1, reading));
        lua::pop(state, 1);
    }
    return node;
}

/// The text form's parser: a Lua table constructor of literals, pushed as the Lua value it describes.
class TextParser {
public:
    TextParser(lua::State* state, std::string_view text) : m_state{state}, m_text{text} {}

    /// Pushes the value the whole text is. False (nothing pushed, `error` set) when it is malformed.
    bool parse(std::string& error) {
        const int top = lua::gettop(m_state);
        if (value(0)) {
            skipSpace();
            if (m_pos == m_text.size()) return true;
            fail("unexpected text after the layout");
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
        m_pos += static_cast<std::size_t>(end - first);
        lua::pushnumber(m_state, d);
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

    bool table(int depth) {
        if (depth >= maxDepth) {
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
            // `name = value`, `["key"] = value` or a positional value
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
                ++m_pos;
                skipSpace();
                if (m_pos >= m_text.size() || (m_text[m_pos] != '"' && m_text[m_pos] != '\'')) {
                    fail("a string key expected after '['");
                    return false;
                }
                if (!string()) return false;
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

DockLayout readDockLayout(lua::State* state, int idx, std::string_view path) {
    DockLayout layout;
    lua::checkstack(state, 8);
    const std::string where{path};
    Reading reading{.root = path, .errors = layout.errors};
    layout.root = readNode(state, idx, where, 0, reading);
    if (reading.ended) layout.root = {}; // what was read of it is no arrangement anyone meant
    if (lua::type(state, idx) == lua::Type::Table)
        readNames(state, lua::absindex(state, idx), "floating", where, layout.floating, layout.errors);
    return layout;
}

DockLayout readDockLayoutText(lua::State* state, std::string_view text, std::string_view path) {
    lua::checkstack(state, 8);
    std::string error;
    TextParser parser{state, text};
    if (!parser.parse(error)) {
        DockLayout layout;
        layout.errors.push_back(std::format("{}: malformed layout text: {}", path, error));
        return layout;
    }
    if (lua::type(state, -1) != lua::Type::Table) {
        lua::pop(state, 1);
        DockLayout layout;
        layout.errors.push_back(std::format("{}: the layout text must be a table", path));
        return layout;
    }
    DockLayout layout = readDockLayout(state, -1, path);
    lua::pop(state, 1);
    return layout;
}

void pushDockLayoutText(lua::State* state, std::string_view text) {
    lua::checkstack(state, 8);
    std::string error;
    TextParser parser{state, text};
    if (!parser.parse(error)) lua::pushnil(state);
}

void appendLuaString(std::string& out, std::string_view s) {
    out += '"';
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (c == '\n') {
            out += "\\n";
        } else if (u < 0x20 || u == 0x7F) {
            std::format_to(std::back_inserter(out), "\\{:03}", u);
        } else {
            out += c;
        }
    }
    out += '"';
}

namespace {

void appendNames(std::string& out, const std::vector<std::string>& names) {
    out += '{';
    for (std::size_t i = 0; i < names.size(); ++i) {
        out += i ? ", " : " ";
        appendLuaString(out, names[i]);
    }
    out += names.empty() ? "}" : " }";
}

/// `root`: the layout's root, always a table (an area name alone would read as the text of a string).
void writeNode(const DockLayout::Node& node, std::string& out, bool root, const std::vector<std::string>& floating) {
    std::string_view sep = " ";
    if (node.split != DockLayout::Split::None && node.children.size() == 2) {
        out += "{ split = ";
        appendLuaString(out, splitName(node.split));
        out += ", ratio = ";
        appendDockRatio(out, node.ratio);
        out += ", ";
        writeNode(node.children[0], out, false, floating);
        out += ", ";
        writeNode(node.children[1], out, false, floating);
        sep = ", ";
    } else if (!root && node.windows.empty() && node.selected.empty() && !node.area.empty()) {
        appendLuaString(out, node.area);
        return;
    } else {
        out += '{';
        if (!node.area.empty()) {
            out += std::exchange(sep, ", ");
            out += "area = ";
            appendLuaString(out, node.area);
        }
        if (!node.windows.empty()) {
            out += std::exchange(sep, ", ");
            out += "windows = ";
            appendNames(out, node.windows);
        }
        if (!node.selected.empty()) {
            out += std::exchange(sep, ", ");
            out += "selected = ";
            appendLuaString(out, node.selected);
        }
    }
    if (root && !floating.empty()) {
        out += std::exchange(sep, ", ");
        out += "floating = ";
        appendNames(out, floating);
    }
    out += sep == " " ? "}" : " }";
}

} // namespace

void writeDockLayout(const DockLayout& layout, std::string& out) { writeNode(layout.root, out, true, layout.floating); }

void appendDockRatio(std::string& out, double ratio) { std::format_to(std::back_inserter(out), "{:.4g}", ratio); }

std::string_view splitName(DockLayout::Split split) {
    switch (split) {
    case DockLayout::Split::Left: return "left";
    case DockLayout::Split::Right: return "right";
    case DockLayout::Split::Up: return "up";
    case DockLayout::Split::Down: return "down";
    case DockLayout::Split::None: break;
    }
    return "";
}

std::string LuaConvert<DockLayout>::luaType(LuaTypes& types) {
    constexpr std::string_view alias = "DockLayout";
    if (types.claim(alias)) {
        types.define(alias, "---A `DockSpace` layout: an area name, an area (`DockArea`) or a split (`DockSplit`). "
                            "`DockSpace:loadLayout` also takes the text `DockSpace:saveLayoutText()` returns.\n"
                            "---@alias DockLayout string|DockArea|DockSplit\n");
        types.define("DockArea",
                     "---An area of a `DockSpace` layout.\n"
                     "---@class DockArea\n"
                     "---@field area? string Its name, what `Window { dock }` names.\n"
                     "---@field windows? string[] The `Window`s docked there as tabs (each its `layoutName`, else its "
                     "`title`), in tab order.\n"
                     "---@field selected? string The selected tab's window (its `layoutName`, else its `title`).\n"
                     "---@field floating? string[] On the root only: the `Window`s the layout leaves floating.\n");
        types.define("DockSplit",
                     "---A split of a `DockSpace` area in two: `[1]` on the `split` side, taking `ratio` of it, "
                     "`[2]` the rest.\n"
                     "---@class DockSplit\n"
                     "---@field split \"left\"|\"right\"|\"up\"|\"down\" The side `[1]` goes to.\n"
                     "---@field ratio? number `[1]`'s share, between 0 and 1 (0.5).\n"
                     "---@field [1] DockLayout? The part on the `split` side.\n"
                     "---@field [2] DockLayout? The rest.\n"
                     "---@field floating? string[] On the root only: the `Window`s the layout leaves floating.\n");
    }
    return std::string{alias};
}

bool LuaConvert<DockLayout>::check(lua::State* s, int idx) {
    const lua::Type t = lua::type(s, idx);
    return t == lua::Type::Table || t == lua::Type::String;
}

DockLayout LuaConvert<DockLayout>::get(lua::State* s, int idx) {
    if (lua::type(s, idx) == lua::Type::String) return readDockLayoutText(s, lua::tostring(s, idx), "loadLayout");
    return readDockLayout(s, idx, "loadLayout");
}

void LuaConvert<DockLayout>::push(lua::State* s, const DockLayout& layout) {
    std::string text;
    writeDockLayout(layout, text);
    pushDockLayoutText(s, text);
}

void LuaConvert<DockLayoutText>::push(lua::State* s, const DockLayoutText& layout) {
    pushDockLayoutText(s, layout.text);
}

} // namespace imlui
