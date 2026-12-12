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

import imlui.tools.lua_tokens;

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
