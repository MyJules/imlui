// Module wrapper around SDL's file dialogs (SDL_ShowFileDialogWithProperties): the system's own dialogs to open, save
// and choose a folder, modal to the app's main window. Used by imlui.app.file_dialogs only.
//
// SDL calls back from where the platform answers: another thread (Windows, zenity on Linux, Android's UI thread), the
// main thread while it pumps events (macOS, the Linux portal), or at once, inside the call (a failure). It may do so
// long after the app stopped caring, after the window went too, and never when the process ends first. So SDL is given
// a number, not a pointer: the requests live here, by number, in a store that is never destroyed, with the filter
// strings SDL points into until it calls back; abandonFileDialogs() drops their handlers, and a late answer then
// reaches nobody.
//
// SDL has no dialogs in a browser, so there this module shows the browser's own (web/imlui.lib.js). A page gets files,
// not paths: those chosen are copied into the file system, which is in memory, each dialog's in a folder of its own.
// Not every browser has a dialog to name a file to write: SaveFile answers at once with a path that ends in the name
// suggested, and writing that file downloads it (imlui.platform.user_file).
module;

#include <SDL3/SDL.h>

#include <stdint.h>

#include "imgui.h"

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
// web/imlui.lib.js
extern "C" bool imlui_web_pick_files(int dialog, const char* folder, const char* accept, bool many);
#endif

export module imlui.platform.file_dialogs;

import std;

import imlui.log;
import imlui.platform.leak_report;

export namespace imlui::platform {

/// What a dialog asks for.
enum class FileDialogKind { OpenFile, OpenFiles, SaveFile, OpenFolder };

/// One entry of a dialog's file type list.
struct FileDialogFilter {
    std::string name;                    ///< what the user reads ("Images")
    std::vector<std::string> extensions; ///< without the dot; "*" for every file
};

struct FileDialogRequest {
    FileDialogKind kind = FileDialogKind::OpenFile;
    std::vector<FileDialogFilter> filters; ///< empty: every file. Not for OpenFolder
    std::string folder;                    ///< where it starts (UTF-8); empty, or no folder there: the system decides
    std::string name;                      ///< SaveFile: the name suggested
    std::string title;                     ///< empty: the system's
};

/// The paths chosen (UTF-8; content:// URIs on Android, copies in memory in a browser), none when the user cancelled;
/// or why there was no dialog.
using FileDialogResult = std::expected<std::vector<std::string>, std::string>;

/// Shows the dialog over the main window. `done` is called once, on any thread, maybe before this returns; not at all
/// after abandonFileDialogs(). Without an SDL window (the test harness) it fails. Main thread.
void showFileDialog(const FileDialogRequest& request, std::function<void(FileDialogResult)> done);
/// Drops the handlers of the dialogs still open: their answers are ignored (the dialogs stay up; nothing closes them).
/// Once it returns, none is running or will run. Main thread.
void abandonFileDialogs();

/// The default location SDL takes for `folder` and `name`, "" for none: `folder` made absolute, with the system's
/// separators, and a separator after it. A folder that isn't there is left out (Windows would show its old dialog).
[[nodiscard]] std::string fileDialogLocation(std::string_view folder, std::string_view name);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace fs = std::filesystem;

namespace {

/// A dialog SDL hasn't called back for.
struct OpenDialog {
    std::function<void(FileDialogResult)> done; ///< empty: abandoned
    /// What SDL reads until it calls back (it copies neither the list nor its strings on every platform).
    std::vector<std::pair<std::string, std::string>> strings;
    std::vector<SDL_DialogFileFilter> filters;
};

struct OpenDialogs {
    std::mutex mutex; ///< held while a handler runs: abandonFileDialogs() waits for it
    std::map<std::uintptr_t, std::unique_ptr<OpenDialog>> byNumber;
    std::uintptr_t next = 1;
};

OpenDialogs& openDialogs() {
    // Never deleted: a dialog's thread may answer while the process exits. What an open dialog uses stays.
    static OpenDialogs* const instance = newUntilExit<OpenDialogs>([](OpenDialogs&) {});
    return *instance;
}

std::uintptr_t addDialog(std::unique_ptr<OpenDialog> dialog) {
    OpenDialogs& open = openDialogs();
    const std::scoped_lock lock{open.mutex};
    const std::uintptr_t number = open.next++;
    open.byNumber.emplace(number, std::move(dialog));
    return number;
}

/// The dialog `number` closed.
void finish(std::uintptr_t number, FileDialogResult result) {
    OpenDialogs& open = openDialogs();
    const std::scoped_lock lock{open.mutex};
    const auto it = open.byNumber.find(number);
    if (it == open.byNumber.end()) return;
    const std::unique_ptr<OpenDialog> dialog = std::move(it->second);
    open.byNumber.erase(it);
    if (dialog->done) dialog->done(std::move(result));
}

#if !defined(__EMSCRIPTEN__)
/// SDL's callback. `userdata`: the dialog's number.
void SDLCALL dialogDone(void* userdata, const char* const* files, int /*filter*/) {
    FileDialogResult result;
    if (files) {
        // zenity's cancel is one empty path, the others' no path.
        for (; *files; ++files)
            if (**files) result->emplace_back(*files);
    } else {
        const char* error = SDL_GetError();
        result = std::unexpected{std::string{error && *error ? error : "the system gave no reason"}};
    }
    finish(reinterpret_cast<std::uintptr_t>(userdata), std::move(result));
}
#endif

SDL_Window* mainWindow() {
    if (!SDL_WasInit(SDL_INIT_VIDEO) || !ImGui::GetCurrentContext()) return nullptr;
    const void* handle = ImGui::GetMainViewport()->PlatformHandle;
    return SDL_GetWindowFromID(static_cast<SDL_WindowID>(reinterpret_cast<intptr_t>(handle)));
}

/// A path the OS can't spell in UTF-8 gives "".
std::string utf8(const fs::path& p) {
    try {
        const std::u8string s = p.u8string();
        return std::string{s.begin(), s.end()};
    } catch (const std::exception&) {
        return {};
    }
}

#if defined(__EMSCRIPTEN__)
/// Holds a folder for each dialog, named by its number, with the files chosen there or written to its path.
constexpr std::string_view filesFolder = "/files";

/// Frees the files of the oldest dialogs, so that an app that opens file after file doesn't keep them all in memory. A
/// script may have kept their paths, so only past 256 MB, and never the newest dialog's.
void freeOldFiles() {
    constexpr std::uintmax_t budget = std::uintmax_t{256} << 20;
    std::error_code ec;
    std::map<std::uintptr_t, fs::path, std::greater<>> newestFirst;
    for (fs::directory_iterator it{filesFolder, ec}, end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        std::uintptr_t number = 0;
        if (std::from_chars(name.data(), name.data() + name.size(), number).ec == std::errc{})
            newestFirst.emplace(number, it->path());
    }
    std::uintmax_t total = 0;
    for (bool newest = true; const fs::path& folder : newestFirst | std::views::values) {
        for (fs::recursive_directory_iterator it{folder, ec}, end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec)) total += it->file_size(ec);
        if (!newest && (total > budget || fs::is_empty(folder, ec))) fs::remove_all(folder, ec);
        newest = false;
    }
}

/// The name of a file to save that got none, or no plain one: "untitled", with the first extension there is.
std::string nameToSave(const FileDialogRequest& request) {
    const std::string name = request.name.substr(request.name.find_last_of('/') + 1); // npos + 1 is 0
    if (!name.empty() && name != "." && name != "..") return name;
    for (const FileDialogFilter& f : request.filters)
        for (const std::string& extension : f.extensions)
            if (extension != "*") return "untitled." + extension;
    return "untitled";
}

/// The filters as an <input>'s `accept`, "" for every file. A browser has one list, not one to choose from.
std::string acceptList(const std::vector<FileDialogFilter>& filters) {
    std::string accept;
    for (const FileDialogFilter& f : filters)
        for (const std::string& extension : f.extensions) {
            if (extension == "*") return {};
            if (!accept.empty()) accept += ',';
            // Of "tar.gz" the last part: not every browser matches more than that.
            accept += '.' + extension.substr(extension.find_last_of('.') + 1);
        }
    return accept;
}

/// showFileDialog() in a browser.
void showInBrowser(const FileDialogRequest& request, std::uintptr_t number) {
    if (request.kind == FileDialogKind::OpenFolder) {
        finish(number, std::unexpected{std::string{"a browser gives an app files, not folders"}});
        return;
    }
    freeOldFiles();
    const std::string folder = std::format("{}/{}", filesFolder, number);
    std::error_code ec;
    if (!fs::create_directories(folder, ec)) {
        finish(number, std::unexpected{std::format("can't make the folder '{}': {}", folder, ec.message())});
        return;
    }
    if (request.kind == FileDialogKind::SaveFile) {
        finish(number, std::vector{folder + '/' + nameToSave(request)});
        return;
    }
    if (!imlui_web_pick_files(static_cast<int>(number), folder.c_str(), acceptList(request.filters).c_str(),
                              request.kind == FileDialogKind::OpenFiles))
        finish(number, std::unexpected{std::string{"a browser shows one only right after a click or a key"}});
}
#endif

} // namespace

std::string fileDialogLocation(std::string_view folder, std::string_view name) {
    if (folder.empty()) return std::string{name};
    std::error_code ec;
    fs::path path;
    try {
        path = fs::absolute(fs::path{std::u8string{folder.begin(), folder.end()}}, ec);
    } catch (const std::exception&) {
        path.clear(); // not valid UTF-8
    }
    if (path.empty() || ec || !fs::is_directory(path, ec)) {
        log::warn("file dialog: '{}' isn't a folder: the system decides where it opens", folder);
        return std::string{name};
    }
    std::string location = utf8(path.make_preferred());
    if (location.empty()) return std::string{name};
    const char separator = static_cast<char>(fs::path::preferred_separator);
#if defined(_WIN32)
    // SDL cuts the location at its last separator: a drive's own ("C:\") needs another after it.
    if (!location.ends_with(separator) || fs::path{path}.relative_path().empty()) location += separator;
#else
    if (!location.ends_with(separator)) location += separator;
#endif
    return location + std::string{name};
}

void showFileDialog(const FileDialogRequest& request, std::function<void(FileDialogResult)> done) {
    SDL_Window* window = mainWindow();
    if (!window) {
        done(std::unexpected{std::string{"there is no window to show it over"}});
        return;
    }

    auto dialog = std::make_unique<OpenDialog>();
    dialog->done = std::move(done);
#if defined(__EMSCRIPTEN__)
    showInBrowser(request, addDialog(std::move(dialog)));
#else
    for (const FileDialogFilter& f : request.filters) {
        std::string pattern;
        for (const std::string& extension : f.extensions) {
            if (!pattern.empty()) pattern += ';';
            pattern += extension;
        }
        dialog->strings.emplace_back(f.name, std::move(pattern));
    }
    for (const auto& [name, pattern] : dialog->strings) // after the last one moved
        dialog->filters.push_back({.name = name.c_str(), .pattern = pattern.c_str()});

    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, window);
    if (!dialog->filters.empty()) {
        SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, dialog->filters.data());
        SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, std::ssize(dialog->filters));
    }
    if (const std::string at = fileDialogLocation(request.folder, request.name); !at.empty())
        SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, at.c_str());
    if (!request.title.empty())
        SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, request.title.c_str());
    SDL_SetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, request.kind == FileDialogKind::OpenFiles);

    const std::uintptr_t number = addDialog(std::move(dialog));
    const SDL_FileDialogType type = request.kind == FileDialogKind::SaveFile     ? SDL_FILEDIALOG_SAVEFILE
                                    : request.kind == FileDialogKind::OpenFolder ? SDL_FILEDIALOG_OPENFOLDER
                                                                                 : SDL_FILEDIALOG_OPENFILE;
    // May call back before it returns: no lock held.
    SDL_ShowFileDialogWithProperties(type, &dialogDone, reinterpret_cast<void*>(number), props);
    SDL_DestroyProperties(props);
#endif
}

void abandonFileDialogs() {
    OpenDialogs& open = openDialogs();
    const std::scoped_lock lock{open.mutex};
    for (auto& [number, dialog] : open.byNumber)
        dialog->done = nullptr;
}

} // namespace imlui::platform

#if defined(__EMSCRIPTEN__)
/// Called by web/imlui.lib.js: `dialog` closed. `paths`: those of the files chosen, each on a line (no name has a line
/// break there), "" for a cancel. `error`: "", or what went wrong.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_files_picked(int dialog, const char* paths, const char* error) {
    imlui::platform::FileDialogResult result;
    if (*error)
        result = std::unexpected{std::string{error}};
    else if (*paths)
        for (const auto path : std::views::split(std::string_view{paths}, '\n'))
            result->emplace_back(std::string_view{path});
    imlui::platform::finish(static_cast<std::uintptr_t>(dialog), std::move(result));
}
#endif
