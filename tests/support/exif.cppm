// Reads the EXIF data of a JPEG's or a PNG's bytes, apart from imlui's own code for it, as another program would: every
// offset is checked, and a PNG's chunk by its CRC.
export module imlui.test.exif;

import std;

export namespace imlui::test {

/// The values by their tags, of the first directory and the photo's (0x8769): a number, or a text without its end. An
/// UNDEFINED one is a text too.
using ExifTags = std::map<int, std::variant<std::uint32_t, std::string>>;

/// nullopt: `file` has none. Throws std::runtime_error when what it has is damaged.
[[nodiscard]] std::optional<ExifTags> readExif(std::string_view file);

/// When a photo was taken, by DateTimeOriginal, its offset and its milliseconds. Throws when one of them is missing.
[[nodiscard]] std::chrono::sys_time<std::chrono::milliseconds> takenTime(const ExifTags& tags);

} // namespace imlui::test

module :private;

namespace imlui::test {

namespace {

[[noreturn]] void damaged(std::string_view why) { throw std::runtime_error{"damaged EXIF: " + std::string{why}}; }

std::uint32_t number(std::string_view bytes, std::size_t at, std::size_t count, bool little) {
    if (at + count > bytes.size()) damaged("a number outside");
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < count; ++i)
        value = value << 8U | static_cast<std::uint8_t>(bytes[at + (little ? count - 1 - i : i)]);
    return value;
}

void readDirectory(std::string_view tiff, std::size_t at, ExifTags& tags) {
    const auto u16 = [&](std::size_t i) { return number(tiff, i, 2, true); };
    const auto u32 = [&](std::size_t i) { return number(tiff, i, 4, true); };
    const std::uint32_t count = u16(at);
    int last = -1;
    for (std::size_t entry = at + 2; entry < at + 2 + count * std::size_t{12}; entry += 12) {
        const int tag = static_cast<int>(u16(entry));
        if (tag <= last) damaged("the tags aren't in order");
        last = tag;
        const std::uint32_t type = u16(entry + 2), size = u32(entry + 4);
        if (type == 3 || type == 4) { // SHORT, LONG
            if (size != 1) damaged("more than one number");
            tags[tag] = type == 3 ? u16(entry + 8) : u32(entry + 8);
        } else if (type == 2 || type == 7) { // ASCII, UNDEFINED
            const std::size_t from = size <= 4 ? entry + 8 : u32(entry + 8);
            if (from + size > tiff.size() || from % 2 != 0) damaged("a text's place");
            std::string_view text = tiff.substr(from, size);
            if (type == 2 && text.find('\0') != size - 1) damaged("a text's end");
            tags[tag] = std::string{type == 2 ? text.substr(0, size - 1) : text};
        } else {
            damaged("a type");
        }
    }
    if (u32(at + 2 + count * std::size_t{12}) != 0) damaged("another directory");
}

ExifTags readTiff(std::string_view tiff) {
    if (!tiff.starts_with(std::string_view{"II*\0", 4})) damaged("the header");
    ExifTags tags;
    readDirectory(tiff, number(tiff, 4, 4, true), tags);
    if (const auto photo = tags.find(0x8769); photo != tags.end()) {
        const std::uint32_t at = std::get<std::uint32_t>(photo->second);
        tags.erase(photo);
        readDirectory(tiff, at, tags);
    }
    return tags;
}

std::uint32_t crcOf(std::string_view bytes) {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const char c : bytes) {
        crc ^= static_cast<std::uint8_t>(c);
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 1U) != 0 ? 0xEDB88320U ^ crc >> 1U : crc >> 1U;
    }
    return ~crc;
}

} // namespace

std::optional<ExifTags> readExif(std::string_view file) {
    constexpr std::string_view name{"Exif\0\0", 6};
    if (file.starts_with("\x89PNG")) {
        for (std::size_t at = 8; at < file.size();) {
            const std::uint32_t size = number(file, at, 4, false);
            const std::string_view type = file.substr(at + 4, 4);
            if (type == "eXIf") {
                if (number(file, at + 8 + size, 4, false) != crcOf(file.substr(at + 4, size + 4))) damaged("the CRC");
                return readTiff(file.substr(at + 8, size));
            }
            at += size + std::size_t{12};
        }
        return std::nullopt;
    }
    if (!file.starts_with("\xFF\xD8")) damaged("neither a JPEG nor a PNG");
    for (std::size_t at = 2; number(file, at, 1, false) == 0xFF && number(file, at + 1, 1, false) != 0xDA;) {
        const std::uint32_t length = number(file, at + 2, 2, false);
        const std::string_view segment = file.substr(at + 4, length - 2);
        if (file[at + 1] == '\xE1' && segment.starts_with(name)) return readTiff(segment.substr(name.size()));
        at += length + std::size_t{2};
    }
    return std::nullopt;
}

std::chrono::sys_time<std::chrono::milliseconds> takenTime(const ExifTags& tags) {
    const auto text = [&](int tag) { return std::get<std::string>(tags.at(tag)); };
    const auto part = [](const std::string& s, std::size_t at, std::size_t count) {
        return std::stoi(s.substr(at, count));
    };
    const std::string when = text(0x9003), offset = text(0x9011);
    const std::chrono::sys_days day = std::chrono::year{part(when, 0, 4)} /
                                      std::chrono::month{static_cast<unsigned>(part(when, 5, 2))} /
                                      std::chrono::day{static_cast<unsigned>(part(when, 8, 2))};
    const std::chrono::minutes ahead{part(offset, 1, 2) * 60 + part(offset, 4, 2)};
    return day + std::chrono::hours{part(when, 11, 2)} + std::chrono::minutes{part(when, 14, 2)} +
           std::chrono::seconds{part(when, 17, 2)} + std::chrono::milliseconds{part(text(0x9291), 0, 3)} -
           (offset.starts_with('-') ? -ahead : ahead);
}

} // namespace imlui::test
