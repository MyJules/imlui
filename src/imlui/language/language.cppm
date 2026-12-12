// The app's language, the C++ side: what the OS prefers, the language the app chose (setLanguage), and the
// translations of imlui's own texts ("Copy", "January") from the app's translation file. The rest is Lua
// (imlui:/imlui/_dsl/language.lua): it finds the file (translations/<language>.lua next to the entry script), keeps the
// app's texts and answers tr(). Main thread only.
export module imlui.language;

import std;

export namespace imlui::language {

/// The languages the user prefers, best first, as tags ("uk-UA", "en"), read by the platform; kept but not used while
/// injected ones are. True when systemLanguages() changed.
bool setSystemLanguages(std::vector<std::string> tags);
/// Replaces them, for tests; nullopt: the platform's again. True when systemLanguages() changed.
bool injectSystemLanguages(std::optional<std::vector<std::string>> tags);
[[nodiscard]] const std::vector<std::string>& systemLanguages();

/// What the app asked for (setLanguage). Kept over a reload, which is how a change takes effect.
struct Choice {
    std::string tag; ///< "": the system's
    /// Asked for while the app runs (the user picked it), not by a script as it loads: the script that runs again for it
    /// doesn't replace it, or a saved language it starts with would undo the change.
    bool running = false;
};
void setChoice(Choice c);
[[nodiscard]] const Choice& choice();

/// imlui's own texts by their English: those the current Lua state's translation file has.
using OwnTranslations = std::map<std::string, std::string, std::less<>>;
/// Replaces them ({}: English). Follow with calendar::languageChanged().
void setOwnTranslations(OwnTranslations texts);
[[nodiscard]] const OwnTranslations& ownTranslations();
/// `english`, one of ownTexts(), translated; itself when it isn't. Valid until the translations change (a load).
[[nodiscard]] std::string_view text(std::string_view english);

} // namespace imlui::language

module :private;

namespace imlui::language {

namespace {

std::vector<std::string> platform;
std::optional<std::vector<std::string>> injected;
Choice chosen;
OwnTranslations translations;

} // namespace

const std::vector<std::string>& systemLanguages() { return injected ? *injected : platform; }

bool setSystemLanguages(std::vector<std::string> tags) {
    const bool changed = !injected && platform != tags;
    platform = std::move(tags);
    return changed;
}

bool injectSystemLanguages(std::optional<std::vector<std::string>> tags) {
    const std::vector<std::string> before = systemLanguages();
    injected = std::move(tags);
    return systemLanguages() != before;
}

void setChoice(Choice c) { chosen = std::move(c); }
const Choice& choice() { return chosen; }

void setOwnTranslations(OwnTranslations texts) { translations = std::move(texts); }
const OwnTranslations& ownTranslations() { return translations; }

std::string_view text(std::string_view english) {
    const auto it = translations.find(english);
    return it == translations.end() ? english : std::string_view{it->second};
}

} // namespace imlui::language
