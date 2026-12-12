// What a Table sorts its rows by: one value of a row, made comparable. Numbers (and booleans, false first) come before
// text; text is compared without its case, code point by code point; a row without a value comes last, in both
// directions.
export module imlui.features.table.sort_key;

import std;

import lua;

export namespace imlui {

struct SortKey {
    enum class Kind : std::uint8_t { Number, Text, None };
    Kind kind = Kind::None;
    double number = 0.0;
    std::string text; ///< lower case (Latin, Greek and Cyrillic letters)

    /// Makes it the key of the Lua value at `idx` (nil and NaN: None; a table or userdata: its tostring). Keeps the
    /// text's buffer, so reading the keys of many rows into one allocates nothing.
    void assign(lua::State* state, int idx);
};

/// The order of two rows with these keys: negative when `a` comes first, 0 when they are equal.
[[nodiscard]] int compareKeys(const SortKey& a, const SortKey& b, bool descending);

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// Puts `s` in lower case into `out`. UTF-8 sequences of two bytes hold every letter handled here but ASCII's, and
/// their lower case takes two bytes too.
void foldCase(std::string_view s, std::string& out) {
    out.assign(s);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const auto byte = static_cast<unsigned char>(out[i]);
        if (byte >= 'A' && byte <= 'Z') {
            out[i] = static_cast<char>(byte + ('a' - 'A'));
            continue;
        }
        if ((byte & 0xE0) != 0xC0 || i + 1 >= out.size()) continue;
        const auto next = static_cast<unsigned char>(out[i + 1]);
        if ((next & 0xC0) != 0x80) continue;
        unsigned cp = ((byte & 0x1Fu) << 6) | (next & 0x3Fu);
        if ((cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) || (cp >= 0x391 && cp <= 0x3A9) || (cp >= 0x410 && cp <= 0x42F))
            cp += 0x20; // Latin-1, Greek, Cyrillic
        else if (cp >= 0x400 && cp <= 0x40F)
            cp += 0x50; // Cyrillic's letters outside the Russian alphabet's run
        else if (cp == 0x490)
            cp = 0x491; // Cyrillic's ghe with upturn
        else if (cp >= 0x100 && cp <= 0x137 && cp % 2 == 0 && cp != 0x130)
            cp += 1; // Latin Extended-A, which pairs its letters
        out[i] = static_cast<char>(0xC0u | (cp >> 6));
        out[i + 1] = static_cast<char>(0x80u | (cp & 0x3Fu));
        ++i;
    }
}

} // namespace

void SortKey::assign(lua::State* state, int idx) {
    switch (lua::type(state, idx)) {
    case lua::Type::Nil:
    case lua::Type::None: kind = Kind::None; return;
    case lua::Type::Boolean:
        kind = Kind::Number;
        number = lua::toboolean(state, idx) ? 1.0 : 0.0;
        return;
    case lua::Type::Number:
        number = lua::tonumber(state, idx);
        kind = std::isnan(number) ? Kind::None : Kind::Number;
        return;
    default:
        kind = Kind::Text;
        foldCase(lua::pushToString(state, idx), text);
        lua::pop(state);
        return;
    }
}

int compareKeys(const SortKey& a, const SortKey& b, bool descending) {
    if (a.kind != b.kind) {
        if (a.kind == SortKey::Kind::None) return 1;
        if (b.kind == SortKey::Kind::None) return -1;
        const int order = a.kind < b.kind ? -1 : 1;
        return descending ? -order : order;
    }
    int order = 0;
    if (a.kind == SortKey::Kind::Number)
        order = a.number < b.number ? -1 : a.number > b.number ? 1 : 0;
    else if (a.kind == SortKey::Kind::Text)
        order = a.text < b.text ? -1 : a.text > b.text ? 1 : 0;
    return descending ? -order : order;
}

} // namespace imlui
