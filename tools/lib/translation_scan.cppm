// The texts of an app its translations lack (imlui_rc --translations): what its scripts give tr(), against the keys of its
// translations/<language>.lua files. Both are read as Lua tokens, not run: a tr() of something else than a text written
// in place (`tr(title)`, `tr("a" .. b)`) can't be checked, and is reported as that.
export module imlui.tools.translation_scan;

import std;

import imlui.tools.lua_tokens;

export namespace imlui::tools {

struct TranslationUse {
    std::string text; ///< "": not a text written in place
    int line = 0;     ///< 1-based
};

/// Every `tr("text")`, `tr "text"` and `ui.tr(...)` in Lua `source`, in order. None in a script with a `tr` of its own
/// (`local tr`, `function tr`).
[[nodiscard]] std::vector<TranslationUse> translationUses(std::string_view source);

/// The texts a translation file's `source` translates: the keys of the table it returns, but those whose value is "".
[[nodiscard]] std::set<std::string, std::less<>> translatedTexts(std::string_view source);

} // namespace imlui::tools

module :private;

namespace imlui::tools {

namespace {

bool isString(const std::vector<Token>& t, std::size_t i) { return i < t.size() && t[i].kind == Token::Kind::String; }

} // namespace

std::vector<TranslationUse> translationUses(std::string_view source) {
    const std::vector<Token> t = tokenize(source);
    std::vector<TranslationUse> uses;
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (!is(t, i, "tr")) continue;
        if (i > 0 && (is(t, i - 1, "function") || is(t, i - 1, "local"))) {
            // `local tr = ui.tr` is imlui's still.
            if (is(t, i + 1, "=") && is(t, i + 2, "ui") && is(t, i + 3, ".") && is(t, i + 4, "tr")) {
                i += 4;
                continue;
            }
            return {};
        }
        if (i > 0 && is(t, i - 1, ":")) continue;
        if (i > 0 && is(t, i - 1, ".") && !(i > 1 && is(t, i - 2, "ui") && !(i > 2 && is(t, i - 3, ".")))) continue;
        if (isString(t, i + 1)) {
            uses.push_back({stringValue(t[i + 1].text), t[i].line});
        } else if (is(t, i + 1, "(")) {
            const bool literal = isString(t, i + 2) && (is(t, i + 3, ")") || is(t, i + 3, ","));
            uses.push_back({literal ? stringValue(t[i + 2].text) : std::string{}, t[i].line});
        }
    }
    return uses;
}

std::set<std::string, std::less<>> translatedTexts(std::string_view source) {
    const std::vector<Token> t = tokenize(source);
    std::set<std::string, std::less<>> texts;
    int depth = 0;
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (is(t, i, "{")) ++depth;
        if (is(t, i, "}")) --depth;
        if (depth != 1) continue; // deeper: plural forms
        std::string key;
        std::size_t value = 0;
        if (is(t, i, "[") && isString(t, i + 1) && is(t, i + 2, "]") && is(t, i + 3, "=")) {
            key = stringValue(t[i + 1].text);
            value = i + 4;
        } else if (isName(t, i) && is(t, i + 1, "=")) {
            key = t[i].text;
            value = i + 2;
        } else {
            continue;
        }
        if (!(isString(t, value) && stringValue(t[value].text).empty())) texts.insert(std::move(key));
        i = value - 1;
    }
    return texts;
}

} // namespace imlui::tools
