// Module wrapper around SDL's per-user preferences folder (SDL_GetPrefPath): where an app keeps its settings and saved
// state. SDL only in this file (and imlui.platform.window).
module;

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_stdinc.h>

#if defined(__EMSCRIPTEN__)
extern "C" void imlui_web_persist(const char* path); // web/imlui.lib.js
#endif

export module imlui.platform.pref_path;

import std;

export namespace imlui::platform {

/// The folder the OS gives user `app` of organisation `org` ("" for none) for its own files, created when missing:
/// `%APPDATA%\org\app\` on Windows, `~/Library/Application Support/org/app/` on macOS,
/// `$XDG_DATA_HOME/org/app/` (`~/.local/share/org/app/`) elsewhere. Without `org`, that level is left out. Both are
/// UTF-8 and should be plain folder names: SDL uses them as they are. nullopt, with the reason in `error`, when the OS
/// can't tell or the folder can't be created.
[[nodiscard]] std::optional<std::filesystem::path> prefPath(const std::string& org, const std::string& app,
                                                            std::string* error = nullptr);

/// To call after `file` in that folder was written or removed. In a browser, whose file system is in memory, this is
/// what keeps it (in IndexedDB, a moment later); nothing elsewhere.
void persistPrefFile(const std::filesystem::path& file);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

std::optional<std::filesystem::path> prefPath(const std::string& org, const std::string& app, std::string* error) {
    // Needs no SDL_Init: the filesystem functions work on their own (the tests call this without a window).
    char* path = SDL_GetPrefPath(org.c_str(), app.c_str());
    if (!path) {
        if (error) *error = SDL_GetError();
        return std::nullopt;
    }
    const std::string_view utf8{path};
    std::filesystem::path folder{std::u8string{utf8.begin(), utf8.end()}};
    SDL_free(path);
    if (!folder.has_filename()) folder = folder.parent_path(); // SDL ends it with a separator
    return folder;
}

void persistPrefFile([[maybe_unused]] const std::filesystem::path& file) {
#if defined(__EMSCRIPTEN__)
    imlui_web_persist(file.c_str());
#endif
}

} // namespace imlui::platform
