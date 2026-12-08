// OS paths as UTF-8 text: resource names, log lines and error messages. On Windows a name may hold an unpaired
// surrogate, which the file system allows and std::filesystem's own conversions throw on (string() does for every
// character the ANSI code page lacks, too), so code that may meet any path converts it here.
export module imlui.resources.path_text;

import std;

export namespace imlui {

/// `path` in UTF-8, `/`-separated; nullopt when it has no such form (an unpaired surrogate).
[[nodiscard]] std::optional<std::string> pathToUtf8(const std::filesystem::path& path);

/// pathToUtf8() with U+FFFD for each unpaired surrogate, to show the path.
[[nodiscard]] std::string pathToUtf8Lossy(const std::filesystem::path& path);

} // namespace imlui

module :private;

namespace imlui {

namespace fs = std::filesystem;

std::optional<std::string> pathToUtf8(const fs::path& path) {
    try {
        const std::u8string s = path.generic_u8string();
        return std::string{s.begin(), s.end()};
    } catch (const std::system_error&) {
        return std::nullopt;
    }
}

std::string pathToUtf8Lossy(const fs::path& path) {
    if (std::optional<std::string> s = pathToUtf8(path)) return *std::move(s);
    std::u16string units;
    for (const auto c : path.generic_string<wchar_t>())
        units.push_back(static_cast<char16_t>(c));
    for (std::size_t i = 0; i < units.size(); ++i) {
        const bool high = units[i] >= 0xD800 && units[i] <= 0xDBFF;
        const bool low = units[i] >= 0xDC00 && units[i] <= 0xDFFF;
        if (high && i + 1 < units.size() && units[i + 1] >= 0xDC00 && units[i + 1] <= 0xDFFF)
            ++i; // a pair
        else if (high || low)
            units[i] = u'�';
    }
    return pathToUtf8(fs::path{units}).value_or("?");
}

} // namespace imlui
