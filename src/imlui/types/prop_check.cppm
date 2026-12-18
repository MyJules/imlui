// The names an element's constructor table may give, for the check of its props in dev builds and UI tests
// (imlui.types.registry: `types.build` with a reporter set, `types.checkProps`): a key its type doesn't take (a typo, another type's prop, a
// handler the type doesn't have: `Button { onClick = f }`) would do nothing and say nothing, so the DSL reports it
// (src/resources/imlui/_dsl/elements.lua) with the closest name, when one is close.
//
// What a type takes (knownProps): its members (properties, raw properties, signals, methods), the `on<Name>Changed`
// handler of each property, and the props every element takes (commonProps). Positional children, other keys that
// aren't strings and the internal `__*` fields aren't names to look up; the Lua-side containers' own props come from
// the DSL.
//
// Internal to the registry's modules, in namespace imlui::registry_detail; `import imlui;` doesn't export it.
export module imlui.types.prop_check;

import std;

import imlui.lua.listeners;
import imlui.types.type_info;

export namespace imlui::registry_detail {

/// Hashes std::string and std::string_view alike, so a lookup by a view builds no string.
struct PropNameHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view name) const { return std::hash<std::string_view>{}(name); }
};
/// A set of prop names, looked up by std::string_view.
using PropNames = std::unordered_set<std::string, PropNameHash, std::equal_to<>>;

/// The props every element takes, whatever its type: the common props the renderer reads (docs/elements.md, "Common
/// props", `width` and `height`, a child's place in a `Box`) and their handlers, `id` and `keepUiState`, which the
/// DSL reads, and `parent`, which it reports itself. ElementProps in src/resources/definitions/imlui.lua lists the same
/// (a test keeps them in step).
[[nodiscard]] std::span<const std::string_view> commonProps();

/// The names an element of `type` takes: its members, the change handler of each property (`onValueChanged`) and
/// commonProps().
[[nodiscard]] PropNames knownProps(const TypeInfo& type);

/// The name of `names` that `key` is most likely a misspelling of: one that differs only in case, else the one at the
/// smallest edit distance (an insertion, deletion, substitution or swap of two neighbours each, case ignored) when
/// that is small for the key's length: 1 up to 4 characters, 2 up to 8, 3 beyond. Ties go to the first in alphabetical
/// order. Empty when none is that close.
[[nodiscard]] std::string closestProp(const PropNames& names, std::string_view key);

} // namespace imlui::registry_detail

module :private;

namespace imlui::registry_detail {

namespace {

/// commonProps(), by group: what every element is, its size, the pointer's props and their handlers, the visual
/// props and their motion, its place in a `Box`.
constexpr std::string_view commonPropText =
    "id keepUiState parent visible enabled tooltip tooltipAppearance contextMenu "
    "width height "
    "hovered onHoveredChanged pressed onPressedChanged onClicked windowDrag focused onFocusedChanged "
    "dragValue dragPreview dragging onDraggingChanged "
    "onDropped onDragOver dropHovered onDropHoveredChanged "
    "opacity offsetX offsetY scale scaleX scaleY transition enter exit enterOnStart "
    "anchor margin marginLeft marginTop marginRight marginBottom";

char lowered(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

/// The optimal string alignment distance between `a` and `b`, case ignored, or `limit + 1` once it is past `limit`.
std::size_t propDistance(std::string_view a, std::string_view b, std::size_t limit) {
    const std::size_t n = a.size();
    const std::size_t m = b.size();
    if ((n > m ? n - m : m - n) > limit) return limit + 1;
    // Three rows of the table: the one before the last, the last and this one.
    std::vector<std::size_t> before(m + 1), last(m + 1), row(m + 1);
    for (std::size_t j = 0; j <= m; ++j)
        last[j] = j;
    for (std::size_t i = 1; i <= n; ++i) {
        row[0] = i;
        std::size_t best = row[0];
        for (std::size_t j = 1; j <= m; ++j) {
            const bool same = lowered(a[i - 1]) == lowered(b[j - 1]);
            row[j] = std::min({last[j] + 1, row[j - 1] + 1, last[j - 1] + (same ? 0 : 1)});
            if (i > 1 && j > 1 && lowered(a[i - 1]) == lowered(b[j - 2]) && lowered(a[i - 2]) == lowered(b[j - 1]))
                row[j] = std::min(row[j], before[j - 2] + 1);
            best = std::min(best, row[j]);
        }
        if (best > limit) return limit + 1;
        std::swap(before, last);
        std::swap(last, row);
    }
    return std::min(last[m], limit + 1);
}

} // namespace

std::span<const std::string_view> commonProps() {
    static const std::vector<std::string_view> names = [] {
        std::vector<std::string_view> out;
        for (const auto word : std::views::split(commonPropText, ' '))
            out.emplace_back(word.begin(), word.end());
        return out;
    }();
    return names;
}

PropNames knownProps(const TypeInfo& type) {
    PropNames names;
    for (const TypeInfo::Property& p : type.properties()) {
        names.insert(p.name);
        names.insert(luaui::changedSignal(p.name));
    }
    for (const TypeInfo::RawProperty& p : type.rawProperties())
        names.insert(p.name);
    for (const std::string& s : type.signals())
        names.insert(s);
    for (const TypeInfo::Method& m : type.methods())
        names.insert(m.name);
    for (std::string_view name : commonProps())
        names.emplace(name);
    return names;
}

std::string closestProp(const PropNames& names, std::string_view key) {
    const std::size_t limit = key.size() <= 4 ? 1 : key.size() <= 8 ? 2 : 3;
    std::string best;
    std::size_t bestDistance = limit + 1;
    for (const std::string& name : names) {
        const std::size_t d = propDistance(key, name, limit);
        // Case alone (distance 0) wins over any edit; ties go to the first name alphabetically, whatever the set's
        // order.
        if (d < bestDistance || (d == bestDistance && d <= limit && name < best)) {
            best = name;
            bestDistance = d;
        }
    }
    return bestDistance <= limit ? best : std::string{};
}

} // namespace imlui::registry_detail
