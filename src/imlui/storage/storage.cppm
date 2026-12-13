// Storage: the app's own files that persist between runs (settings, dock layouts, recent files), in one per-user folder
// the OS gives the app (SDL_GetPrefPath, through imlui.platform.pref_path), named by
// `ui.app { org, app }` (or its shorthand, the root `ApplicationWindow { org, app }`). Scripts reach it as `ui.storage`
// (imlui.lua.storage); `DockSpace { persist }` too.
//
// Names are plain file names inside that folder: no folders, nothing that leaves it, nothing a file system on one of
// the target OSes refuses or reads differently (see nameProblem). Writes replace a file atomically
// (imlui.platform.atomic_file), so a crash leaves the old contents or the new ones, and the temporary file it was
// writing, which a later run deletes once it is abandonedAfter old. Bytes go in and out unchanged.
// Main thread only (one Lua state's).
export module imlui.storage;

import std;

import imlui.platform.atomic_file;
import imlui.platform.pref_path;
import imlui.platform.utf8;

export namespace imlui {

class Storage {
public:
    /// The suffix of the temporary files writes go through: not a valid name, and left out of list().
    static constexpr std::string_view tempSuffix = ".imlui-tmp";
    /// How old a temporary file is when it can only be one a crash left: a write takes far less, so another instance of
    /// the app that is writing now keeps its own. folder() deletes those when it resolves the folder.
    static constexpr std::chrono::hours abandonedAfter{1};
    /// The longest name, in bytes (UTF-8): far below every file system's limit for one name, with room for the
    /// temporary name's suffix.
    static constexpr std::size_t maxNameBytes = 200;

    /// Storage in the OS's per-user folder for the app named with setApp().
    Storage() = default;
    /// With `folder` set, storage in that folder (created when missing) instead of the OS's, whatever setApp() names:
    /// EngineConfig::storageDir, for tests and CI. setApp() is still needed.
    explicit Storage(std::filesystem::path folder);

    /// Names the app (and its organisation, "" for none) whose folder this is: `%APPDATA%\org\app\` on Windows,
    /// `~/Library/Application Support/org/app/` on macOS, `~/.local/share/org/app/` elsewhere. Returns "" when set,
    /// else what's wrong with a name (and nothing changes). A new name resolves the folder again on the next use.
    [[nodiscard]] std::string setApp(std::string_view org, std::string_view app);
    [[nodiscard]] bool hasApp() const { return !m_app.empty(); }
    [[nodiscard]] const std::string& org() const { return m_org; }
    [[nodiscard]] const std::string& app() const { return m_app; }

    /// What's wrong with `name` as a storage name, "" when it is one: a plain file name (UTF-8, at most maxNameBytes),
    /// not "." or "..", without `/`, `\`, `:`, `*`, `?`, `"`, `<`, `>`, `|` or control characters, not starting with a
    /// space nor ending with a space or a dot, not a reserved device name of Windows (`CON`, `nul.txt`, `COM1`, ...),
    /// not ending with tempSuffix.
    [[nodiscard]] static std::string nameProblem(std::string_view name);
    /// "" once setApp() named the app, else the message that says to.
    [[nodiscard]] std::string appProblem() const;
    /// Why `name` can't be used now, "" when it can: appProblem(), or nameProblem(name).
    [[nodiscard]] std::string problem(std::string_view name) const;

    /// The folder, created when missing; nullopt with the reason in `error` when the OS can't give one. Throws
    /// std::invalid_argument without an app.
    [[nodiscard]] std::optional<std::filesystem::path> folder(std::string* error = nullptr);

    /// The contents of `name`; nullopt when there is no such file (`error` left empty) or it can't be read (`error`
    /// says why). The functions taking a name throw std::invalid_argument with problem(name) when it isn't "".
    [[nodiscard]] std::optional<std::string> read(std::string_view name, std::string* error = nullptr);
    /// Replaces the contents of `name` with `bytes`, atomically (a temporary file renamed over it). "" when written,
    /// else why not (and the old contents stay).
    [[nodiscard]] std::string write(std::string_view name, std::string_view bytes);
    /// Deletes `name`. "" when it's gone (also when there was none), else why not.
    [[nodiscard]] std::string remove(std::string_view name);
    /// Whether `name` is a file in the folder (false when the folder can't be had).
    [[nodiscard]] bool exists(std::string_view name);
    /// The names of the files in the folder, sorted (bytewise); those that aren't valid names (another program's, a
    /// temporary file a crash left) aren't listed. nullopt with the reason in `error` when the folder can't be read.
    [[nodiscard]] std::optional<std::vector<std::string>> list(std::string* error = nullptr);

private:
    /// folder() / name, or nullopt with the reason in `error`. Throws std::invalid_argument for problem(name).
    std::optional<std::filesystem::path> pathOf(std::string_view name, std::string* error);

    std::filesystem::path m_override;
    std::string m_org;
    std::string m_app;
    std::optional<std::filesystem::path> m_folder; ///< resolved and created by the first use since setApp()
};

} // namespace imlui

module :private;

namespace imlui {

namespace fs = std::filesystem;

namespace {

char asciiUpper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; }

/// Whether `name` is one of the device names Windows reserves in every folder, with or without an extension
/// (`CON`, `nul.txt`, `COM1.log`): such a file can't be made there.
bool reservedOnWindows(std::string_view name) {
    std::string base{name.substr(0, name.find('.'))};
    while (!base.empty() && base.back() == ' ')
        base.pop_back();
    std::ranges::transform(base, base.begin(), asciiUpper);
    if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL" || base == "CONIN$" || base == "CONOUT$")
        return true;
    return base.size() == 4 && (base.starts_with("COM") || base.starts_with("LPT")) && base[3] >= '0' && base[3] <= '9';
}

/// What's wrong with `name` as one plain file or folder name, "" when nothing. `what` names it in the message.
std::string componentProblem(std::string_view name, std::string_view what) {
    const auto quoted = [&] { return std::format("\"{}\"", name); };
    if (name.empty()) return std::format("{} is empty", what);
    if (name.size() > Storage::maxNameBytes)
        return std::format("{} is longer than {} bytes", what, Storage::maxNameBytes);
    if (!platform::validUtf8(name)) return std::format("{} isn't valid UTF-8", what);
    if (name == "." || name == "..") return std::format("{} {} would leave the folder", what, quoted());
    for (const char c : name) {
        if (c == '/' || c == '\\')
            return std::format("{} {} has a '{}': it must be a plain file name, without folders", what, quoted(), c);
        if (c == ':')
            return std::format("{} {} has a ':' (a drive or an alternate stream on Windows): it must be a plain file "
                               "name",
                               what, quoted());
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) return std::format("{} has a control character", what);
        if (std::string_view{"*?\"<>|"}.find(c) != std::string_view::npos)
            return std::format("{} {} has a '{}', which Windows doesn't allow in a file name", what, quoted(), c);
    }
    if (name.front() == ' ' || name.back() == ' ')
        return std::format("{} {} starts or ends with a space", what, quoted());
    if (name.back() == '.') return std::format("{} {} ends with a '.', which Windows drops", what, quoted());
    if (reservedOnWindows(name)) return std::format("{} {} is a device name on Windows", what, quoted());
    return {};
}

fs::path storagePathFromUtf8(std::string_view s) { return fs::path{std::u8string{s.begin(), s.end()}}; }

/// `p` in UTF-8, nullopt when it has none (an unpaired surrogate on Windows).
std::optional<std::string> storageUtf8(const fs::path& p) {
    try {
        const std::u8string s = p.u8string();
        return std::string{s.begin(), s.end()};
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::string shown(const fs::path& p) { return storageUtf8(p).value_or("?"); }

/// A name for a temporary file next to `name`: unique enough that two writers (two instances of the app) don't meet.
std::string tempName(std::string_view name) {
    static std::mt19937_64 random{
        std::random_device{}() ^
        static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count())};
    return std::format("{}.{:016x}{}", name, random(), Storage::tempSuffix);
}

/// Deletes the temporary files in `folder` that a crash left (Storage::abandonedAfter). One that can't be deleted, or
/// whose age isn't known, stays: it takes disk space and nothing else.
void removeAbandoned(const fs::path& folder) {
    const fs::path suffix = storagePathFromUtf8(Storage::tempSuffix); // the part after the last dot: an extension
    const auto oldest = fs::file_time_type::clock::now() - Storage::abandonedAfter;
    std::vector<fs::path> abandoned; // deleted after the walk: a folder that changes under an iterator is unspecified
    std::error_code ec;
    for (auto it = fs::directory_iterator(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code entryEc;
        if (it->path().extension() != suffix || !it->is_regular_file(entryEc) || entryEc) continue;
        const fs::file_time_type written = it->last_write_time(entryEc);
        if (!entryEc && written < oldest) abandoned.push_back(it->path());
    }
    for (const fs::path& file : abandoned)
        fs::remove(file, ec);
}

} // namespace

Storage::Storage(fs::path folder) : m_override{std::move(folder)} {}

std::string Storage::setApp(std::string_view org, std::string_view app) {
    if (app.empty()) return "the app name is empty";
    if (std::string p = componentProblem(app, "the app name"); !p.empty()) return p;
    if (!org.empty())
        if (std::string p = componentProblem(org, "the org name"); !p.empty()) return p;
    if (org != m_org || app != m_app) m_folder.reset();
    m_org = org;
    m_app = app;
    return {};
}

std::string Storage::nameProblem(std::string_view name) {
    if (std::string p = componentProblem(name, "the name"); !p.empty()) return p;
    if (name.ends_with(tempSuffix))
        return std::format("the name \"{}\" ends with {}, kept for imlui's own", name, tempSuffix);
    return {};
}

std::string Storage::appProblem() const {
    if (hasApp()) return {};
    return "the app has no storage folder yet: name it first, with ui.app { app = \"MyApp\" } at the top of the "
           "entry script (or ApplicationWindow { app = \"MyApp\" }, which names it only when the window is made)";
}

std::string Storage::problem(std::string_view name) const {
    if (std::string p = appProblem(); !p.empty()) return p;
    return nameProblem(name);
}

std::optional<fs::path> Storage::folder(std::string* error) {
    if (!hasApp()) throw std::invalid_argument{appProblem()};
    if (m_folder) return m_folder;
    std::string why;
    if (!m_override.empty()) {
        std::error_code ec;
        fs::create_directories(m_override, ec);
        if (!ec && fs::is_directory(m_override, ec))
            m_folder = m_override;
        else
            why = std::format("can't create the storage folder '{}': {}", shown(m_override),
                              ec ? ec.message() : "a file has its name");
    } else if (std::optional<fs::path> found = platform::prefPath(m_org, m_app, &why)) {
        m_folder = std::move(found);
    } else {
        why = "the OS gives no storage folder: " + why;
    }
    if (m_folder)
        removeAbandoned(*m_folder);
    else if (error)
        *error = std::move(why);
    return m_folder;
}

std::optional<fs::path> Storage::pathOf(std::string_view name, std::string* error) {
    if (std::string p = problem(name); !p.empty()) throw std::invalid_argument{p};
    std::optional<fs::path> dir = folder(error);
    if (!dir) return std::nullopt;
    return *dir / storagePathFromUtf8(name);
}

std::optional<std::string> Storage::read(std::string_view name, std::string* error) {
    if (error) error->clear();
    const std::optional<fs::path> file = pathOf(name, error);
    if (!file) return std::nullopt;
    std::error_code ec;
    const fs::file_status status = fs::status(*file, ec);
    if (status.type() == fs::file_type::not_found) return std::nullopt;
    if (ec || !fs::is_regular_file(status)) {
        if (error) *error = std::format("can't read '{}': {}", shown(*file), ec ? ec.message() : "not a file");
        return std::nullopt;
    }
    std::ifstream in{*file, std::ios::binary};
    std::string bytes;
    if (in) {
        bytes.assign(std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{});
        if (!in.bad()) return bytes;
    }
    if (error) *error = std::format("can't read '{}'", shown(*file));
    return std::nullopt;
}

std::string Storage::write(std::string_view name, std::string_view bytes) {
    std::string error;
    const std::optional<fs::path> file = pathOf(name, &error);
    if (!file) return error;
    error = platform::replaceFileAtomically(*file, file->parent_path() / storagePathFromUtf8(tempName(name)), bytes);
    if (error.empty()) platform::persistPrefFile(*file);
    return error;
}

std::string Storage::remove(std::string_view name) {
    std::string error;
    const std::optional<fs::path> file = pathOf(name, &error);
    if (!file) return error;
    std::error_code ec;
    if (fs::is_directory(*file, ec)) return std::format("can't remove '{}': it is a folder", shown(*file));
    fs::remove(*file, ec);
    if (ec) return std::format("can't remove '{}': {}", shown(*file), ec.message());
    platform::persistPrefFile(*file);
    return {};
}

bool Storage::exists(std::string_view name) {
    const std::optional<fs::path> file = pathOf(name, nullptr);
    std::error_code ec;
    return file && fs::is_regular_file(*file, ec);
}

std::optional<std::vector<std::string>> Storage::list(std::string* error) {
    std::optional<fs::path> dir = folder(error);
    if (!dir) return std::nullopt;
    std::vector<std::string> names;
    std::error_code ec;
    for (auto it = fs::directory_iterator(*dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code entryEc;
        if (!it->is_regular_file(entryEc)) continue;
        std::optional<std::string> name = storageUtf8(it->path().filename());
        if (name && nameProblem(*name).empty()) names.push_back(*std::move(name));
    }
    if (ec) {
        if (error) *error = std::format("can't list '{}': {}", shown(*dir), ec.message());
        return std::nullopt;
    }
    std::ranges::sort(names);
    return names;
}

} // namespace imlui
