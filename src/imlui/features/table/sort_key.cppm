// What a Table sorts its rows by: one value of a row, made comparable. Numbers (and booleans, false first) come before
// text; text is compared without its case, code point by code point; a row without a value comes last, in both
// directions.
export module imlui.features.table.sort_key;

import std;

import lua;
import imlui.platform.utf8;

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
        platform::foldCase(lua::pushToString(state, idx), text);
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
