// Whether an MP4 that was just written is all there, and how long it is by its index: for a muxer that doesn't say so
// when a write failed (Android 10's: a full disk), and for the file of an encoder that failed on the way. It looks at
// the outermost boxes alone: they fill the file to its end, and the index is one of them.
export module imlui.features.recording.whole_mp4;

import std;

export namespace imlui::recording {

/// Reads the file's bytes from `offset` on; false when they aren't there.
using ReadBytes = std::function<bool(std::uint64_t offset, std::span<std::uint8_t> out)>;

[[nodiscard]] bool isWholeMp4(std::uint64_t fileSize, const ReadBytes& read);

/// Seconds, of its longest track; none: it isn't whole, or doesn't say it.
[[nodiscard]] std::optional<double> lengthOfMp4(std::uint64_t fileSize, const ReadBytes& read);
[[nodiscard]] std::optional<double> lengthOfMp4(const std::filesystem::path& file);

} // namespace imlui::recording

module :private;

namespace imlui::recording {

namespace {

struct Mp4Box {
    std::string name;
    std::uint64_t contents = 0; ///< where they begin
    std::uint64_t end = 0;
};

/// `bytes` of them, the highest first; none: they aren't there.
std::optional<std::uint64_t> numberAt(std::uint64_t at, std::size_t bytes, const ReadBytes& read) {
    std::array<std::uint8_t, 8> raw{};
    if (!read(at, std::span{raw}.first(bytes))) return std::nullopt;
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < bytes; ++i)
        value = value << 8U | raw[i];
    return value;
}

/// The box at `at`, which ends by `end`.
std::optional<Mp4Box> boxAt(std::uint64_t at, std::uint64_t end, const ReadBytes& read) {
    std::uint64_t header = 8;
    std::array<std::uint8_t, 4> name{};
    if (end - at < header || !read(at + 4, name)) return std::nullopt;
    std::optional<std::uint64_t> size = numberAt(at, 4, read);
    if (size == 1) { // the real one follows the name
        header = 16;
        size = end - at < header ? std::nullopt : numberAt(at + 8, 8, read);
    }
    if (!size || *size < header || *size > end - at) return std::nullopt;
    return Mp4Box{.name = {name.begin(), name.end()}, .contents = at + header, .end = at + *size};
}

/// The first of that name among the boxes that fill `at` to `end`; none also where they don't fill it.
std::optional<Mp4Box> findBox(std::string_view name, std::uint64_t at, std::uint64_t end, const ReadBytes& read) {
    std::optional<Mp4Box> found;
    while (at < end) {
        std::optional<Mp4Box> box = boxAt(at, end, read);
        if (!box) return std::nullopt;
        at = box->end;
        if (!found && box->name == name) found = std::move(box);
    }
    return found;
}

} // namespace

bool isWholeMp4(std::uint64_t fileSize, const ReadBytes& read) {
    return findBox("moov", 0, fileSize, read).has_value();
}

std::optional<double> lengthOfMp4(std::uint64_t fileSize, const ReadBytes& read) {
    const std::optional<Mp4Box> index = findBox("moov", 0, fileSize, read);
    const std::optional<Mp4Box> header =
        index ? findBox("mvhd", index->contents, index->end, read) : std::optional<Mp4Box>{};
    if (!header) return std::nullopt;
    // A version, flags, two dates, the ticks of a second, the length in them; dates and length are longer in version 1.
    const std::optional<std::uint64_t> version = numberAt(header->contents, 1, read);
    const std::size_t wide = version == 1 ? 8 : 4;
    const std::uint64_t at = header->contents + 4 + 2 * wide;
    const std::optional<std::uint64_t> second = numberAt(at, 4, read);
    const std::optional<std::uint64_t> length = numberAt(at + 4, wide, read);
    if (!version || !second || *second == 0 || !length) return std::nullopt;
    return static_cast<double>(*length) / static_cast<double>(*second);
}

std::optional<double> lengthOfMp4(const std::filesystem::path& file) {
    std::ifstream in{file, std::ios::binary | std::ios::ate};
    if (!in) return std::nullopt;
    return lengthOfMp4(static_cast<std::uint64_t>(in.tellg()), [&in](std::uint64_t at, std::span<std::uint8_t> out) {
        in.seekg(static_cast<std::streamoff>(at));
        return static_cast<bool>(in.read(reinterpret_cast<char*>(out.data()), std::ssize(out)));
    });
}

} // namespace imlui::recording
