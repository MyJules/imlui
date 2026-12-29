// The folders a desktop's user has for pictures and videos: Windows' known folders, wherever the user moved them (OneDrive
// does), and elsewhere those of XDG's user-dirs.dirs. Asked for, never made here. IMLUI_GALLERY_DIR (tests, CI) puts
// both, `Pictures` and `Videos`, in a folder of its own instead.
module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h> // CoTaskMemFree
#include <shlobj.h>  // SHGetKnownFolderPath
#include <stdlib.h>  // _wgetenv: the environment in UTF-16
#endif

export module imlui.features.gallery.user_folders;

import std;

import imlui.features.gallery.platform;

export namespace imlui::gallery {

/// Full; nullopt when the system knows none.
[[nodiscard]] std::optional<std::filesystem::path> userFolder(Kind kind);

/// The folder that the text of a user-dirs.dirs gives `variable` (XDG_PICTURES_DIR), as the shell that reads it would:
/// `"$HOME/..."` or a full path. nullopt when it gives none, or one that isn't valid. All in UTF-8.
[[nodiscard]] std::optional<std::string> xdgUserFolder(std::string_view userDirs, std::string_view variable,
                                                       std::string_view home);

} // namespace imlui::gallery

module :private;

namespace imlui::gallery {

namespace {

namespace fs = std::filesystem;

/// "" when it isn't set.
fs::path environmentFolder(const char* name) {
#if defined(_WIN32)
    const std::string_view narrow{name};
    const std::wstring wide{narrow.begin(), narrow.end()};
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations" // MSVC's CRT prefers its own; nothing changes the environment
    const wchar_t* const value = _wgetenv(wide.c_str());
#pragma clang diagnostic pop
    return value ? fs::path{value} : fs::path{};
#else
    const char* const value = std::getenv(name);
    return value ? fs::path{value} : fs::path{};
#endif
}

} // namespace

std::optional<std::string> xdgUserFolder(std::string_view userDirs, std::string_view variable, std::string_view home) {
    constexpr std::string_view blanks = " \t\r";
    std::optional<std::string> found; // the last one counts, as in a shell
    for (const auto part : std::views::split(userDirs, '\n')) {
        std::string_view line{part};
        const auto skipBlanks = [&] { line.remove_prefix(std::min(line.find_first_not_of(blanks), line.size())); };
        skipBlanks();
        if (!line.starts_with(variable)) continue;
        line.remove_prefix(variable.size());
        skipBlanks();
        if (!line.starts_with('=')) continue;
        line.remove_prefix(1);
        skipBlanks();
        if (!line.starts_with('"')) continue;
        line.remove_prefix(1);
        std::string folder;
        if (constexpr std::string_view inHome = "$HOME"; line.starts_with(inHome)) {
            line.remove_prefix(inHome.size());
            if (home.empty() || (!line.starts_with('/') && !line.starts_with('"'))) continue;
            folder = home;
        } else if (!line.starts_with('/')) {
            continue;
        }
        bool closed = false;
        for (std::size_t i = 0; i < line.size() && !closed; ++i) {
            if (line[i] == '"') {
                closed = true;
            } else {
                if (line[i] == '\\' && i + 1 < line.size()) ++i;
                folder += line[i];
            }
        }
        if (closed) found = std::move(folder);
    }
    return found;
}

std::optional<fs::path> userFolder(Kind kind) {
    const bool pictures = kind == Kind::Picture;
    if (const fs::path all = environmentFolder("IMLUI_GALLERY_DIR"); !all.empty()) {
        std::error_code ec;
        return fs::absolute(all, ec) / (pictures ? "Pictures" : "Videos");
    }
#if defined(_WIN32)
    PWSTR path = nullptr;
    // Unverified: one that isn't there (a drive that is off) fails where the item is made, with its name.
    const HRESULT result =
        SHGetKnownFolderPath(pictures ? FOLDERID_Pictures : FOLDERID_Videos, KF_FLAG_DONT_VERIFY, nullptr, &path);
    std::optional<fs::path> folder;
    if (SUCCEEDED(result)) folder = path;
    CoTaskMemFree(path);
    return folder;
#else
    const fs::path home = environmentFolder("HOME");
    fs::path config = environmentFolder("XDG_CONFIG_HOME");
    if (!config.is_absolute()) config = home / ".config";
    if (std::ifstream in{config / "user-dirs.dirs", std::ios::binary}; in) {
        const std::string text{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
        if (auto folder = xdgUserFolder(text, pictures ? "XDG_PICTURES_DIR" : "XDG_VIDEOS_DIR", home.native());
            folder && fs::path{*folder} != home) // which is how that file says: none
            return fs::path{std::move(*folder)};
    }
    if (!home.is_absolute()) return std::nullopt;
    return home / (pictures ? "Pictures" : "Videos");
#endif
}

} // namespace imlui::gallery
