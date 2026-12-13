// The languages the user prefers.
export module imlui.platform.system_languages;

import std;

import imlui.platform.os_services;

export namespace imlui::platform {

/// The user's languages, best first, as tags: "uk-UA", "en" without a country. Empty when the OS doesn't say. It may be
/// slow: call it when they may have changed, not every frame.
[[nodiscard]] std::vector<std::string> readSystemLanguages();

} // namespace imlui::platform

module :private;

namespace imlui::platform {

std::vector<std::string> readSystemLanguages() { return osLanguages(); }

} // namespace imlui::platform
