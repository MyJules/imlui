// The files an app names by their full path (one its user picked, not a resource): what tells such a path from a
// resource's name, for AudioPlayer, playSound and the video feature's Video alike, and the reading of a sound's.
export module imlui.features.audio.files;

import std;

import imlui.features.audio.decoders;

export namespace imlui::audio {

/// Whether `source` is a file's full path (`C:/music/a.ogg`, `/home/me/a.ogg`, `\\server\a.ogg`), which no resource
/// name looks like.
[[nodiscard]] bool isFullPath(std::string_view source);
/// `utf8` as a path; nullopt for bytes that aren't UTF-8.
[[nodiscard]] std::optional<std::filesystem::path> filePath(std::string_view utf8);
/// A sound file's bytes, all of them. The message when it can't be read, or doesn't start like one of the formats
/// (detectFormat()): of another file, however large, only the start is read. `cancelled`, when set by another thread,
/// ends it early.
[[nodiscard]] std::expected<std::vector<std::byte>, std::string>
readSoundFile(const std::filesystem::path& path, const std::atomic<bool>* cancelled = nullptr);

} // namespace imlui::audio

module :private;

namespace imlui::audio {

bool isFullPath(std::string_view source) {
    if (source.starts_with('/') || source.starts_with("\\\\")) return true;
    const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    return source.size() > 2 && letter(source[0]) && source[1] == ':' && (source[2] == '/' || source[2] == '\\');
}

std::optional<std::filesystem::path> filePath(std::string_view utf8) {
    try {
        return std::filesystem::path{std::u8string{utf8.begin(), utf8.end()}};
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::expected<std::vector<std::byte>, std::string> readSoundFile(const std::filesystem::path& path,
                                                                 const std::atomic<bool>* cancelled) {
    std::error_code ec;
    const auto kind = std::filesystem::status(path, ec).type();
    if (kind == std::filesystem::file_type::not_found) return std::unexpected{std::string{"no such file"}};
    if (kind == std::filesystem::file_type::directory) return std::unexpected{std::string{"it is a folder"}};
    std::ifstream in{path, std::ios::binary};
    if (!in) return std::unexpected{std::string{"the file can't be read"}};
    constexpr std::size_t chunk = std::size_t{1024} * 1024;
    constexpr std::size_t start = 64; // enough for detectFormat()
    std::vector<std::byte> bytes;
    try {
        const auto readMore = [&](std::size_t most) {
            const std::size_t had = bytes.size();
            bytes.resize(had + most);
            in.read(reinterpret_cast<char*>(bytes.data() + had), static_cast<std::streamsize>(most));
            bytes.resize(had + static_cast<std::size_t>(in.gcount()));
        };
        readMore(start);
        if (!detectFormat(bytes)) return std::unexpected{std::string{notASound}};
        // With room for the chunk that finds the end, which would else double a large file's memory.
        if (const std::uintmax_t size = std::filesystem::file_size(path, ec); !ec && size < bytes.max_size() - chunk)
            bytes.reserve(static_cast<std::size_t>(size) + chunk);
        while (in) {
            if (cancelled && *cancelled) return std::unexpected{std::string{"cancelled"}};
            readMore(chunk);
        }
        bytes.shrink_to_fit();
    } catch (const std::bad_alloc&) {
        return std::unexpected{std::string{"there isn't enough memory for the file"}};
    }
    if (in.bad()) return std::unexpected{std::string{"the file can't be read"}};
    return bytes;
}

} // namespace imlui::audio
