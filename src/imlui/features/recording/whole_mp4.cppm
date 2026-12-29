// Whether an MP4 that was just written is all there, for a muxer that doesn't say so when a write failed (Android 10's:
// a full disk). It looks at the outermost boxes alone: they fill the file to its end, and the index is one of them.
export module imlui.features.recording.whole_mp4;

import std;

export namespace imlui::recording {

/// Reads the file's bytes from `offset` on; false when they aren't there.
using ReadBytes = std::function<bool(std::uint64_t offset, std::span<std::uint8_t> out)>;

[[nodiscard]] bool isWholeMp4(std::uint64_t fileSize, const ReadBytes& read);

} // namespace imlui::recording

module :private;

namespace imlui::recording {

bool isWholeMp4(std::uint64_t fileSize, const ReadBytes& read) {
    constexpr std::size_t shortHeader = 8;
    constexpr std::size_t longHeader = 16; // a size of 1 says that the real one follows the name
    bool index = false;
    std::uint64_t at = 0;
    while (at < fileSize) {
        std::array<std::uint8_t, longHeader> header{};
        if (fileSize - at < shortHeader || !read(at, std::span{header}.first(shortHeader))) return false;
        const auto number = [&](std::size_t from, std::size_t bytes) {
            std::uint64_t value = 0;
            for (std::size_t i = 0; i < bytes; ++i)
                value = value << 8U | header[from + i];
            return value;
        };
        std::uint64_t size = number(0, 4);
        std::size_t least = shortHeader;
        if (size == 1) {
            if (fileSize - at < longHeader || !read(at, header)) return false;
            size = number(shortHeader, 8);
            least = longHeader;
        }
        if (size < least || size > fileSize - at) return false;
        index = index || std::ranges::equal(std::span{header}.subspan(4, 4), std::string_view{"moov"});
        at += size;
    }
    return index;
}

} // namespace imlui::recording
