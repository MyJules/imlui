// What imlui's own file picker (imlui.features.filedialogs.backends.tui) shows of the disk: a folder's
// contents, the places to start from, and what a typed path means. Paths are absolute, in UTF-8, with the system's
// separators, and only a root's ends in one. Any thread. What reads a folder or follows a path (listFolder(),
// startFolder(), resolvePath()) may take long, tens of seconds for a network share that is gone and forever for a hard
// NFS mount, so the picker calls them on threads of their own only (imlui.features.filedialogs.backends.tui.disk_calls);
// folderPlaces() and parentFolder() ask no drive. startFolder() and resolvePath() take a MayAsk, asked before each path
// they would look at: a drive whose call never returned isn't asked again.
//
// The messages are for the user: the picker shows them as they are.
module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <dirent.h> // readdir: what an entry is, without looking at it
#include <pwd.h>    // getpwuid: the home folder without $HOME
#include <unistd.h> // getuid
#endif

export module imlui.features.filedialogs.backends.tui.folders;

import std;

import imlui.log;
import imlui.platform.utf8;

export namespace imlui::filedialogs {

struct FolderEntry {
    std::string name;
    bool folder = false;               ///< or a link to one
    bool hidden = false;               ///< a dot name; on Windows the hidden or system attribute
    std::optional<std::uint64_t> size; ///< a file's, when it can be looked at
};

struct FolderListing {
    std::string path;                  ///< the folder's
    std::optional<std::string> parent; ///< nullopt for a root
    std::vector<FolderEntry> entries;  ///< folders first, then in compareNames()' order
};

struct FolderPlace {
    std::string name;
    std::string path;
};

/// What a typed path names.
struct ResolvedPath {
    enum class Kind { Nothing, File, Folder };
    std::string path;
    Kind kind = Kind::Nothing; ///< Nothing: nothing is there, or it can't be looked at
};

/// Asked with a path (absolute, normalized) before it is looked at: false when it mustn't be, as its drive isn't
/// answering. An empty one: every path may be.
using MayAsk = std::function<bool(std::string_view path)>;

/// Why a call failed whose drive doesn't answer: one that ran too long, or one on a drive that a call of before still
/// hasn't come back from.
constexpr std::string_view driveNotAnswering = "The drive isn't answering";
/// Why a call failed at once: so many calls haven't come back that no more are started.
constexpr std::string_view tooManyNotAnswering = "Too many drives aren't answering";

/// The contents of the folder `path` (absolute), or why they can't be read. A link counts as what it leads to, a broken
/// one as a file; a name that isn't valid UTF-8 is left out. Ends early, with an error nobody needs, once `stop` is
/// asked to.
///
/// Elsewhere than on Windows, a folder in it isn't looked at (the folder's own list says what it is): a mount in it
/// whose server is gone would hold the listing of the folder it is in. A link is (it may lead anywhere), after
/// `mayAsk` was asked about it: one that leads to a drive that doesn't answer is then that drive's to hold up, not
/// this folder's, and a link `mayAsk` refuses is listed as a file.
[[nodiscard]] std::expected<FolderListing, std::string> listFolder(std::string_view path, const std::stop_token& stop,
                                                                   const MayAsk& mayAsk = {});

/// The order of two names: without their case, the digits by value ("a2" before "a10").
[[nodiscard]] std::strong_ordering compareNames(std::string_view a, std::string_view b);

/// The home folder, then the drives, or "/". Asks no drive anything.
[[nodiscard]] std::vector<FolderPlace> folderPlaces();

/// The folder around `path` (absolute), from its text alone: no drive is asked. nullopt above a root ("C:\", "/") or a
/// network share ("\\server\share"), whose parent is the places, and for what isn't an absolute path. `.` and `..` are
/// resolved and a separator at the end is dropped first ("C:\a\b\..\" is in "C:\").
[[nodiscard]] std::optional<std::string> parentFolder(std::string_view path);

/// The first of these that is a folder: `wanted` (relative to the working directory; "" for none), `last`, the working
/// directory, the home folder; else a root. One that `mayAsk` refuses is passed over.
[[nodiscard]] std::string startFolder(std::string_view wanted, std::string_view last, const MayAsk& mayAsk = {});

/// What `typed` means in the folder `folder` (absolute): an absolute or relative path, `~` or `~/x`, the quotes around
/// it dropped, `..` resolved; or why it can't be a path. A name that is in the folder just as it is typed (" a", `~`,
/// one in quotes) means itself. A path that `mayAsk` refuses fails with driveNotAnswering.
[[nodiscard]] std::expected<ResolvedPath, std::string> resolvePath(std::string_view folder, std::string_view typed,
                                                                   const MayAsk& mayAsk = {});

} // namespace imlui::filedialogs

module :private;

namespace imlui::filedialogs {

namespace fs = std::filesystem;

namespace {

constexpr char nativeSeparator = static_cast<char>(fs::path::preferred_separator);
constexpr std::string_view noFolder = "There is no such folder";
constexpr std::string_view noAccess = "You have no access to this folder";
constexpr std::string_view notFolder = "This is not a folder";
/// The longest name Windows (in UTF-16 units) and the usual file systems elsewhere (in bytes) take.
constexpr std::size_t longestName = 255;

/// nullopt for bytes that are no path.
std::optional<fs::path> toPath(std::string_view text) {
    if (text.contains('\0') || !platform::validUtf8(text)) return std::nullopt;
    return fs::path{std::u8string{text.begin(), text.end()}};
}

/// nullopt for a path with no UTF-8 form.
std::optional<std::string> toText(const fs::path& path) {
    try {
        const std::u8string s = path.u8string();
        std::string text{s.begin(), s.end()};
        if (platform::validUtf8(text)) return text;
    } catch (const std::exception&) { // Windows: an unpaired surrogate
        return std::nullopt;
    }
    return std::nullopt;
}

/// Absolute, with the system's separators, `..` resolved, without a separator at its end but a root's.
fs::path normalized(const fs::path& path) {
    std::error_code ec;
    fs::path p = fs::absolute(path, ec);
    if (ec) p = path;
    p = p.lexically_normal().make_preferred();
    return p.has_filename() || !p.has_relative_path() ? p : p.parent_path();
}

/// Whether there is nothing above `path` (normalized) to list: a root, or a network share.
bool isRoot(const fs::path& path) {
    if (!path.has_relative_path()) return true;
    const bool network = path.root_name().native().size() > 2; // "\\server", not "C:"
    return network && !path.relative_path().has_parent_path();
}

/// What is at a path, a link followed.
struct Look {
    bool folder = false;
    std::optional<std::uint64_t> size;
};

using Entries = std::expected<std::vector<FolderEntry>, std::string>;

#if defined(_WIN32)
constexpr DWORD hiddenAttributes = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM;

/// `path` (normalized) as Windows takes it when it is longer than MAX_PATH too.
std::wstring extended(const fs::path& path) {
    const std::wstring& p = path.native();
    if (p.starts_with(LR"(\\)")) return LR"(\\?\UNC)" + p.substr(1);
    return LR"(\\?\)" + p;
}

std::uint64_t fileSize(DWORD high, DWORD low) { return (std::uint64_t{high} << 32) | low; }

/// Keeps Windows from asking the user for a disk when a drive is empty.
class QuietDrives {
public:
    QuietDrives() { SetThreadErrorMode(SEM_FAILCRITICALERRORS, &m_before); }
    ~QuietDrives() { SetThreadErrorMode(m_before, nullptr); }
    QuietDrives(const QuietDrives&) = delete;
    QuietDrives& operator=(const QuietDrives&) = delete;
    QuietDrives(QuietDrives&&) = delete;
    QuietDrives& operator=(QuietDrives&&) = delete;

private:
    DWORD m_before = 0;
};

/// The error is a Win32 one.
std::expected<Look, DWORD> lookAt(const std::wstring& extendedPath) {
    const QuietDrives quiet;
    const HANDLE file =
        CreateFileW(extendedPath.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::unexpected{GetLastError()};
    BY_HANDLE_FILE_INFORMATION info{};
    const bool known = GetFileInformationByHandle(file, &info) != 0;
    const DWORD error = GetLastError();
    CloseHandle(file);
    if (!known) return std::unexpected{error};
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) return Look{.folder = true, .size = std::nullopt};
    return Look{.folder = false, .size = fileSize(info.nFileSizeHigh, info.nFileSizeLow)};
}

bool isMissing(DWORD error) {
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND || error == ERROR_INVALID_NAME ||
           error == ERROR_INVALID_DRIVE;
}

std::string whyNot(DWORD error) {
    if (isMissing(error)) return std::string{noFolder};
    switch (error) {
    case ERROR_ACCESS_DENIED: return std::string{noAccess};
    case ERROR_DIRECTORY: return std::string{notFolder};
    case ERROR_NOT_READY: return "The drive is empty or not ready";
    case ERROR_BAD_NETPATH:
    case ERROR_BAD_NET_NAME:
    case ERROR_NETNAME_DELETED:
    case ERROR_NETWORK_UNREACHABLE:
    case ERROR_HOST_UNREACHABLE:
    case ERROR_SEM_TIMEOUT: return "The network folder can't be reached";
    default: return std::format("This folder can't be read (Windows error {})", error);
    }
}

struct FindCloser {
    void operator()(HANDLE search) const { FindClose(search); }
};

/// The entries of the folder `path`, in the system's order. Not std::filesystem's iterator: it keeps neither the hidden
/// attribute nor what kind of link an entry is, and asking for them again costs a call for each.
Entries readFolder(const fs::path& path, const std::stop_token& stop) {
    const QuietDrives quiet;
    std::wstring folder = extended(path);
    if (!folder.ends_with(L'\\')) folder += L'\\';
    std::vector<FolderEntry> entries;
    WIN32_FIND_DATAW found{};
    const HANDLE search = FindFirstFileExW((folder + L'*').c_str(), FindExInfoBasic, &found, FindExSearchNameMatch,
                                           nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (search == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND) return entries; // an empty drive: a root has no "." and ".."
        return std::unexpected{whyNot(error)};
    }
    const std::unique_ptr<void, FindCloser> closing{search};
    do {
        const std::wstring name{&found.cFileName[0]};
        if (name == L"." || name == L"..") continue;
        std::optional<std::string> text = toText(fs::path{name});
        if (!text) continue;
        const DWORD attributes = found.dwFileAttributes;
        FolderEntry entry{.name = *std::move(text),
                          .folder = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0,
                          .hidden = (attributes & hiddenAttributes) != 0,
                          .size = std::nullopt};
        // Of the reparse points only these are links: a file in the cloud or a compressed one is what it says it is.
        const bool link =
            (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 &&
            (found.dwReserved0 == IO_REPARSE_TAG_SYMLINK || found.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
        if (!link) {
            if (!entry.folder) entry.size = fileSize(found.nFileSizeHigh, found.nFileSizeLow);
        } else if (const auto target = lookAt(folder + name)) {
            entry.folder = target->folder;
            entry.size = target->size;
        } else if (isMissing(target.error())) {
            entry.folder = false;
        }
        entries.push_back(std::move(entry));
        if (stop.stop_requested()) return entries;
    } while (FindNextFileW(search, &found) != 0);
    // Cut off in the middle (the drive went): what came isn't the folder's contents.
    if (const DWORD error = GetLastError(); error != ERROR_NO_MORE_FILES) return std::unexpected{whyNot(error)};
    return entries;
}

/// nullopt: nothing, or it can't be looked at.
std::optional<Look> whatIsAt(const fs::path& path) {
    const std::wstring at = extended(path);
    const std::expected<Look, DWORD> look = lookAt(at);
    if (look) return *look;
    const DWORD attributes = isMissing(look.error()) ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(at.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return std::nullopt;
    // There, but closed to us.
    return Look{.folder = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0, .size = std::nullopt};
}

fs::path homeFolder() {
    std::wstring home(MAX_PATH, L'\0');
    const auto read = [&] {
        return GetEnvironmentVariableW(L"USERPROFILE", home.data(), static_cast<DWORD>(home.size()));
    };
    DWORD length = read();
    if (length >= home.size()) { // the size it needs
        home.resize(length);
        length = read();
    }
    home.resize(std::min<std::size_t>(length, home.size()));
    return home;
}
#else
std::string whyNot(const std::error_code& error) {
    if (error == std::errc::no_such_file_or_directory) return std::string{noFolder};
    if (error == std::errc::permission_denied || error == std::errc::operation_not_permitted)
        return std::string{noAccess};
    if (error == std::errc::not_a_directory) return std::string{notFolder};
    return std::format("This folder can't be read: {}", error.message());
}

/// nullopt: nothing, or it can't be looked at.
std::optional<Look> whatIsAt(const fs::path& path) {
    std::error_code ec;
    const fs::file_status status = fs::status(path, ec);
    if (!fs::exists(status)) return std::nullopt;
    Look look{.folder = fs::is_directory(status), .size = std::nullopt};
    if (fs::is_regular_file(status))
        if (const std::uintmax_t size = fs::file_size(path, ec); !ec) look.size = size;
    return look;
}

/// The entries of the folder `path`, in the system's order. readdir() rather than std::filesystem's iterator: it says
/// what an entry is (d_type) without a look at the entry, so a folder in `path` is never looked at: a mount whose
/// server is gone (a hard NFS mount) would hold the listing of the folder it is in. A file is looked at for its size
/// (it is on `path`'s drive); a link, or an entry the file system doesn't tell the type of, after `mayAsk` was asked
/// about it (see listFolder()).
Entries readFolder(const fs::path& path, const std::stop_token& stop, const MayAsk& mayAsk) {
    struct Closing {
        void operator()(DIR* dir) const { ::closedir(dir); }
    };
    const std::unique_ptr<DIR, Closing> dir{::opendir(path.c_str())};
    if (!dir) return std::unexpected{whyNot(std::error_code{errno, std::generic_category()})};
    const auto asked = [&](const fs::path& about) {
        return !mayAsk || mayAsk(toText(about).value_or(std::string{}));
    };
    std::vector<FolderEntry> entries;
    for (;;) {
        if (stop.stop_requested()) return entries;
        errno = 0;
        const dirent* entry = ::readdir(dir.get());
        if (!entry) {
            if (errno != 0) return std::unexpected{whyNot(std::error_code{errno, std::generic_category()})};
            return entries;
        }
        const std::string_view raw{entry->d_name};
        if (raw == "." || raw == "..") continue;
        const fs::path at = path / raw;
        std::optional<std::string> name = toText(at.filename());
        if (!name) continue;
        Look look;
        if (entry->d_type == DT_DIR) {
            look.folder = true;
        } else if (entry->d_type == DT_REG) {
            look = whatIsAt(at).value_or(Look{});
        } else if (asked(at)) {
            look = whatIsAt(at).value_or(Look{});
            (void)asked(path); // the listing is this folder's again
        }
        const bool hidden = name->starts_with('.');
        entries.push_back({.name = *std::move(name), .folder = look.folder, .hidden = hidden, .size = look.size});
    }
}

fs::path homeFolder() {
    if (const char* home = std::getenv("HOME"); home && *home) return home;
    const passwd* user = getpwuid(getuid());
    return user && user->pw_dir ? fs::path{user->pw_dir} : fs::path{};
}
#endif

bool isDigit(char c) { return c >= '0' && c <= '9'; }

/// Takes the digits at the start of `s`; returns them without the zeros before them.
std::string_view takeNumber(std::string_view& s) {
    std::size_t digits = 0;
    while (digits < s.size() && isDigit(s[digits]))
        ++digits;
    std::string_view number = s.substr(0, digits);
    s.remove_prefix(digits);
    number.remove_prefix(std::min(number.find_first_not_of('0'), number.size()));
    return number;
}

/// compareNames() of names in lower case.
std::strong_ordering compareFolded(std::string_view a, std::string_view b) {
    while (!a.empty() && !b.empty()) {
        if (isDigit(a.front()) && isDigit(b.front())) {
            const std::string_view x = takeNumber(a);
            const std::string_view y = takeNumber(b);
            if (const auto order = x.size() <=> y.size(); order != 0) return order;
            if (const auto order = x <=> y; order != 0) return order;
            continue;
        }
        // Bytes are enough: UTF-8's are in the order of its characters.
        if (const auto order = static_cast<unsigned char>(a.front()) <=> static_cast<unsigned char>(b.front());
            order != 0)
            return order;
        a.remove_prefix(1);
        b.remove_prefix(1);
    }
    return a.size() <=> b.size();
}

std::string_view trimmed(std::string_view s) {
    constexpr std::string_view blank = " \t\r\n";
    s.remove_prefix(std::min(s.find_first_not_of(blank), s.size()));
    return s.substr(0, s.find_last_not_of(blank) + 1);
}

bool isSeparator(char c) { return c == '/' || c == nativeSeparator; }

/// The path `typed` stands for, without what a shell or a file manager puts around it; or why there is none.
std::expected<fs::path, std::string> expanded(const fs::path& folder, std::string_view typed) {
    typed = trimmed(typed);
    if (typed.size() >= 2 && (typed.front() == '"' || typed.front() == '\'') && typed.back() == typed.front())
        typed = typed.substr(1, typed.size() - 2);
#if defined(_WIN32)
    std::string plain; // without the prefix of a long path
    if (typed.starts_with(R"(\\?\UNC\)")) {
        plain = R"(\\)" + std::string{typed.substr(8)};
        typed = plain;
    } else if (typed.starts_with(R"(\\?\)")) {
        typed.remove_prefix(4);
    }
#endif
    if (typed.empty()) return std::unexpected{std::string{"Type a name or a path"}};
    if (typed == "~" || (typed.front() == '~' && isSeparator(typed[1]))) {
        const fs::path home = homeFolder();
        if (home.empty()) return std::unexpected{std::string{"There is no home folder"}};
        std::string_view rest = typed.substr(1);
        while (!rest.empty() && isSeparator(rest.front())) // "~//x" too: a path that starts with one isn't in the home
            rest.remove_prefix(1);
        return home / toPath(rest).value_or(fs::path{});
    }
#if defined(_WIN32)
    const bool drive = typed.size() >= 2 && typed[1] == ':' &&
                       ((typed[0] >= 'A' && typed[0] <= 'Z') || (typed[0] >= 'a' && typed[0] <= 'z'));
    // To Windows "D:x" is in the folder a command line last had on D:, which nobody sees here: from the drive's root.
    // In one piece, as `/` would take the rest of "D:\\x" (a path from source code) for a network one.
    if (drive) return toPath(std::format(R"({}\{})", typed.substr(0, 2), typed.substr(2))).value_or(fs::path{});
#endif
    return folder / toPath(typed).value_or(fs::path{});
}

/// What keeps `path` (normalized) from being a path, "" for nothing.
std::string problemWith(const fs::path& path) {
#if defined(_WIN32)
    if (path.native().starts_with(LR"(\\.\)")) return "This is a device's name";
    for (const wchar_t c : path.relative_path().native()) {
        if (c < 32) return "A name can't have a line break or a tab in it";
        if (std::wstring_view{L"<>:\"|?*"}.contains(c))
            return std::format("A name can't have {} in it", static_cast<char>(c));
    }
#endif
    for (const fs::path& name : path.relative_path())
        if (name.native().size() > longestName) return "The name is too long";
    return {};
}

ResolvedPath resolved(const fs::path& path) {
    using Kind = ResolvedPath::Kind;
    const std::optional<Look> look = whatIsAt(path);
    return {.path = toText(path).value_or(std::string{}),
            .kind = !look          ? Kind::Nothing
                    : look->folder ? Kind::Folder
                                   : Kind::File};
}

/// Whether `path` (normalized) may be looked at: `mayAsk`'s answer, yes without one.
bool mayLookAt(const fs::path& path, const MayAsk& mayAsk) {
    return !mayAsk || mayAsk(toText(path).value_or(std::string{}));
}

/// `folder` (normalized), when it is a folder with a path in UTF-8.
std::optional<std::string> usableFolder(const fs::path& folder) {
    if (folder.empty()) return std::nullopt;
    ResolvedPath at = resolved(folder);
    if (at.kind != ResolvedPath::Kind::Folder || at.path.empty()) return std::nullopt;
    return std::move(at.path);
}

} // namespace

std::strong_ordering compareNames(std::string_view a, std::string_view b) {
    std::string x;
    std::string y;
    platform::foldCase(a, x);
    platform::foldCase(b, y);
    if (const auto order = compareFolded(x, y); order != 0) return order;
    return a <=> b;
}

std::expected<FolderListing, std::string> listFolder(std::string_view path, const std::stop_token& stop,
                                                     const MayAsk& mayAsk) {
    const std::optional<fs::path> given = toPath(path);
    if (!given || !given->is_absolute()) return std::unexpected{std::string{noFolder}};
    const fs::path folder = normalized(*given);
#if defined(_WIN32)
    (void)mayAsk; // FindFirstFileEx gives each entry's attributes and size: none is looked at
    Entries entries = readFolder(folder, stop);
#else
    Entries entries = readFolder(folder, stop, mayAsk);
#endif
    if (!entries) return std::unexpected{std::move(entries).error()};
    if (stop.stop_requested()) return std::unexpected{std::string{"cancelled"}};

    struct Row {
        std::string key; ///< the name in lower case, made once rather than at every comparison
        FolderEntry entry;
    };
    std::vector<Row> rows;
    rows.reserve(entries->size());
    for (FolderEntry& entry : *entries) {
        std::string key;
        platform::foldCase(entry.name, key);
        rows.push_back({.key = std::move(key), .entry = std::move(entry)});
    }
    std::vector<Row*> order; // sorted rather than the rows: less to move, and a sort of pointers is small code
    order.reserve(rows.size());
    for (Row& row : rows)
        order.push_back(&row);
    std::ranges::sort(order, [](const Row* a, const Row* b) {
        if (a->entry.folder != b->entry.folder) return a->entry.folder;
        if (const auto names = compareFolded(a->key, b->key); names != 0) return names < 0;
        return a->entry.name < b->entry.name;
    });
    FolderListing listing;
    listing.path = toText(folder).value_or(std::string{path});
    if (!isRoot(folder)) listing.parent = toText(folder.parent_path());
    listing.entries.reserve(rows.size());
    for (Row* row : order)
        listing.entries.push_back(std::move(row->entry));
    return listing;
}

std::vector<FolderPlace> folderPlaces() {
    std::vector<FolderPlace> places;
    if (const fs::path home = homeFolder(); home.is_absolute())
        if (std::optional<std::string> path = toText(normalized(home)))
            places.push_back({.name = "Home", .path = *std::move(path)});
#if defined(_WIN32)
    const DWORD drives = GetLogicalDrives(); // a bit each, from what Windows knows: no drive is asked
    for (int i = 0; i < 26; ++i) {
        if ((drives & (DWORD{1} << i)) == 0) continue;
        const std::string name{static_cast<char>('A' + i), ':'};
        places.push_back({.name = name, .path = name + '\\'});
    }
#else
    places.push_back({.name = "/", .path = "/"});
#endif
    return places;
}

std::optional<std::string> parentFolder(std::string_view path) {
    const std::optional<fs::path> given = toPath(path);
    if (!given || !given->is_absolute()) return std::nullopt;
    const fs::path folder = normalized(*given);
    if (isRoot(folder)) return std::nullopt;
    return toText(folder.parent_path());
}

std::string startFolder(std::string_view wanted, std::string_view last, const MayAsk& mayAsk) {
    if (!wanted.empty()) {
        const std::optional<fs::path> path = toPath(wanted);
        const fs::path folder = path && !path->empty() ? normalized(*path) : fs::path{};
        if (!folder.empty() && !mayLookAt(folder, mayAsk)) {
            log::warn("file dialog: '{}' is on a drive that isn't answering: it opens elsewhere", wanted);
        } else {
            if (std::optional<std::string> usable = usableFolder(folder)) return *std::move(usable);
            log::warn("file dialog: '{}' isn't a folder: it opens elsewhere", wanted);
        }
    }
    std::error_code ec;
    for (const fs::path& path : {toPath(last).value_or(fs::path{}), fs::current_path(ec), homeFolder()}) {
        if (path.empty()) continue;
        const fs::path folder = normalized(path);
        if (!mayLookAt(folder, mayAsk)) continue;
        if (std::optional<std::string> usable = usableFolder(folder)) return *std::move(usable);
    }
    const std::vector<FolderPlace> places = folderPlaces();
    return places.empty() ? std::string{} : places.back().path;
}

std::expected<ResolvedPath, std::string> resolvePath(std::string_view folder, std::string_view typed,
                                                     const MayAsk& mayAsk) {
    const std::optional<fs::path> base = toPath(folder);
    if (!base || !base->is_absolute()) return std::unexpected{std::string{noFolder}};
    const std::optional<fs::path> name = toPath(typed);
    if (!name) return std::unexpected{std::string{"This is not a path"}};
    // Nothing is above a root, also a network share's.
    if (typed == ".." && isRoot(normalized(*base)))
        return ResolvedPath{.path = toText(normalized(*base)).value_or(std::string{}),
                            .kind = ResolvedPath::Kind::Folder};
    // A name from the folder's list, whatever it looks like.
    if (!typed.empty() && typed != "." && typed != ".." && std::ranges::none_of(typed, isSeparator)) {
        const fs::path itself = normalized(*base / *name);
        if (itself.filename() == *name && problemWith(itself).empty() && mayLookAt(itself, mayAsk))
            if (ResolvedPath at = resolved(itself); at.kind != ResolvedPath::Kind::Nothing) return at;
    }
    const std::expected<fs::path, std::string> path = expanded(*base, typed);
    if (!path) return std::unexpected{path.error()};
    const fs::path full = normalized(*path);
    if (std::string problem = problemWith(full); !problem.empty()) return std::unexpected{std::move(problem)};
    if (!mayLookAt(full, mayAsk)) return std::unexpected{std::string{driveNotAnswering}};
    return resolved(full);
}

} // namespace imlui::filedialogs
