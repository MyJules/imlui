// Module wrapper around the languages the user prefers (SDL_GetPreferredLocales).
module;

#include <SDL3/SDL.h>

export module imlui.platform.system_languages;

import std;

export namespace imlui::platform {

/// The user's languages, best first, as tags: "uk-UA", "en" without a country. Empty when the OS doesn't say. SDL says
/// it may be slow: call it when they may have changed, not every frame.
[[nodiscard]] std::vector<std::string> readSystemLanguages();

} // namespace imlui::platform

module :private;

namespace imlui::platform {

std::vector<std::string> readSystemLanguages() {
    std::vector<std::string> tags;
    int count = 0;
    SDL_Locale** locales = SDL_GetPreferredLocales(&count);
    if (!locales) return tags;
    for (int i = 0; i < count; ++i) {
        std::string tag = locales[i]->language;
        if (locales[i]->country) tag += "-" + std::string{locales[i]->country};
        tags.push_back(std::move(tag));
    }
    SDL_free(locales);
    return tags;
}

} // namespace imlui::platform
