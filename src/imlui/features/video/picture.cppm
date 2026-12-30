// Picture: a still picture taken from a moving one (a video's now on screen, a camera's photo), upright and at the size
// it is shown at, in memory: to encode and to save. imlui.features.video.picture_store has it shown in an `Image`,
// imlui.features.video.picture_object hands it to Lua. Any thread: large ones take a moment, so not the main one.
module;

#if defined(__EMSCRIPTEN__)
#include <stddef.h> // size_t, before `import std`
extern "C" void imlui_web_picture_save(const char* name, const void* data, size_t size); // web/picture.lib.js
#endif

export module imlui.features.video.picture;

import std;

import imlui.features.video.convert;
import imlui.features.video.exif;
import imlui.features.video.frame;
import imlui.features.video.planes;
import imlui.image.encode;
import imlui.platform.atomic_file;

export namespace imlui::video {

/// What is on screen of a moving picture, as it is stored.
struct ShownPicture {
    int width = 0; ///< of `pixels`
    int height = 0;
    std::vector<std::uint8_t> pixels{}; ///< RGBA, rows without padding
    /// The size it is shown at before the rotation (MediaInfo's): another one when its pixels aren't square.
    int shownWidth = 0;
    int shownHeight = 0;
    Rotation rotation = Rotation::None;
    bool mirrored = false; ///< left and right swapped, once it is upright
    /// Above 1 the middle of it alone, 1 / zoom of each side, in the size of the whole (a camera's digital zoom).
    double zoom = 1;
    /// Makes `pixels`, which are empty then, on the thread that wants them: they aren't in RGBA yet.
    std::function<std::vector<std::uint8_t>()> convert{};
    /// When a camera took it; nullopt: it is no photo (a video's picture), and its file names no date.
    std::optional<std::chrono::system_clock::time_point> takenAt{};
};

struct Picture {
    std::uint64_t number = 0; ///< holdPicture() gives it: no other picture of the process has it
    int width = 0;            ///< upright
    int height = 0;
    std::vector<std::uint8_t> pixels{}; ///< RGBA, rows without padding, opaque
    std::optional<std::chrono::system_clock::time_point> takenAt{}; ///< as ShownPicture's
};

/// Why there is none of a video or a camera that hasn't shown any.
inline constexpr std::string_view noPictureYet = "there is no picture yet";

enum class PictureFormat { Png, Jpeg };

/// A frame as it is stored, its colors still to be converted where it has planes; shown at its own size.
[[nodiscard]] ShownPicture shownFrame(StoredFrame frame);

/// `shown` turned upright, zoomed and mirrored if it says so, and stretched to the size it is shown at. Throws
/// std::runtime_error when its sizes and its pixels don't fit each other.
[[nodiscard]] Picture makePicture(ShownPicture shown);

/// The format a file's name asks for (.png, .jpg, .jpeg, in any case).
[[nodiscard]] std::optional<PictureFormat> pictureFormatOf(std::string_view name);
/// A file's bytes, with the time a photo was taken in its metadata (imlui.features.video.exif); empty when the encoder
/// fails.
[[nodiscard]] std::vector<std::byte> encodedPicture(const Picture& picture, PictureFormat format);
/// A PNG made at once and not compressed: for a reader in this process.
[[nodiscard]] std::vector<std::byte> plainPng(const Picture& picture);
/// Writes it to `path` (UTF-8), in the format of its extension, in place of what was there. In a browser: downloads it
/// under the path's last part. Throws std::runtime_error with what went wrong.
void savePicture(const Picture& picture, std::string_view path);

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

/// The CRC of PNG's chunks.
constexpr std::array<std::uint32_t, 256> crcTable = [] {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < table.size(); ++i) {
        std::uint32_t c = i;
        for (int bit = 0; bit < 8; ++bit) c = (c & 1U) != 0 ? 0xEDB88320U ^ (c >> 1U) : c >> 1U;
        table[i] = c;
    }
    return table;
}();

class PngWriter {
public:
    void number(std::uint32_t v) {
        for (const unsigned shift : {24U, 16U, 8U, 0U}) byte(static_cast<std::uint8_t>(v >> shift));
    }
    void byte(std::uint8_t b) {
        m_bytes.push_back(static_cast<std::byte>(b));
        m_crc = crcTable[(m_crc ^ b) & 0xFFU] ^ (m_crc >> 8U);
    }
    void text(std::string_view s) {
        for (const char c : s) byte(static_cast<std::uint8_t>(c));
    }
    void begin(std::string_view chunk, std::size_t size) {
        number(static_cast<std::uint32_t>(size));
        m_crc = 0xFFFFFFFFU;
        text(chunk);
    }
    void end() { number(m_crc ^ 0xFFFFFFFFU); }
    void reserve(std::size_t size) { m_bytes.reserve(size); }
    [[nodiscard]] std::vector<std::byte> take() { return std::move(m_bytes); }

private:
    std::vector<std::byte> m_bytes;
    std::uint32_t m_crc = 0xFFFFFFFFU;
};

/// The stored picture's point, in shares of its sides, under the point `u`, `v` of the upright one.
std::pair<float, float> storedPoint(float u, float v, Rotation rotation) {
    switch (rotation) {
    case Rotation::None: break;
    case Rotation::Clockwise90: return {v, 1.0f - u};
    case Rotation::Clockwise180: return {1.0f - u, 1.0f - v};
    case Rotation::Clockwise270: return {1.0f - v, u};
    }
    return {u, v};
}

/// Between two pixels of a side of `size`, as a texture is read: the first, the next and how much of that.
struct Between {
    std::size_t first = 0;
    std::size_t next = 0;
    float share = 0;
};
Between between(float at, int size) {
    const float place = std::clamp(at * static_cast<float>(size) - 0.5f, 0.0f, static_cast<float>(size - 1));
    const auto first = static_cast<std::size_t>(place);
    return {.first = first,
            .next = std::min(first + 1, static_cast<std::size_t>(size - 1)),
            .share = place - static_cast<float>(first)};
}

void insertAt(std::vector<std::byte>& file, std::size_t at, std::span<const std::byte> bytes) {
    file.insert(file.begin() + static_cast<std::ptrdiff_t>(std::min(at, file.size())), bytes.begin(), bytes.end());
}

/// After the start and the JFIF segment, which encodeJpeg() writes first.
void addToJpeg(std::vector<std::byte>& jpeg, std::string_view exif) {
    constexpr std::size_t start = 2 + 18;
    constexpr std::string_view name{"Exif\0\0", 6};
    const std::size_t length = 2 + name.size() + exif.size();
    std::string segment = "\xFF\xE1"; // APP1
    segment += static_cast<char>(length >> 8U);
    segment += static_cast<char>(length & 0xFFU);
    segment.append(name).append(exif);
    insertAt(jpeg, start, std::as_bytes(std::span{segment}));
}

/// After the header, before the pixels, where a reader of the metadata alone finds it.
void addToPng(std::vector<std::byte>& png, std::string_view exif) {
    constexpr std::size_t start = 8 + 25;
    PngWriter chunk;
    chunk.begin("eXIf", exif.size());
    chunk.text(exif);
    chunk.end();
    insertAt(png, start, chunk.take());
}

} // namespace

ShownPicture shownFrame(StoredFrame frame) {
    ShownPicture shown{.width = frame.width,
                       .height = frame.height,
                       .shownWidth = frame.width,
                       .shownHeight = frame.height,
                       .rotation = frame.rotation};
    if (frame.layout == PixelLayout::Rgba)
        shown.pixels = std::move(frame.pixels);
    else
        shown.convert = [frame = std::move(frame)] {
            std::vector<std::uint8_t> rgba(rgbaBytes(frame.width, frame.height));
            if (!convertToRgba(planesOf(frame), rgba)) rgba.clear();
            return rgba;
        };
    return shown;
}

Picture makePicture(ShownPicture shown) {
    if (shown.convert) shown.pixels = shown.convert();
    if (shown.shownWidth <= 0 || shown.shownHeight <= 0 || shown.pixels.empty() ||
        shown.pixels.size() != rgbaBytes(shown.width, shown.height))
        throw std::runtime_error{"a picture without its pixels"};
    const bool sideways = shown.rotation == Rotation::Clockwise90 || shown.rotation == Rotation::Clockwise270;
    Picture made{.width = sideways ? shown.shownHeight : shown.shownWidth,
                 .height = sideways ? shown.shownWidth : shown.shownHeight,
                 .takenAt = shown.takenAt};
    if (shown.rotation == Rotation::None && !shown.mirrored && shown.zoom <= 1 && made.width == shown.width &&
        made.height == shown.height) {
        made.pixels = std::move(shown.pixels);
        for (std::size_t i = 3; i < made.pixels.size(); i += 4) made.pixels[i] = 255;
        return made;
    }
    made.pixels.resize(rgbaBytes(made.width, made.height));
    std::uint8_t* out = made.pixels.data();
    const std::size_t row = static_cast<std::size_t>(shown.width) * 4;
    const auto part = static_cast<float>(1 / std::max(shown.zoom, 1.0));
    const auto seen = [part](int at, int size) {
        const float share = (static_cast<float>(at) + 0.5f) / static_cast<float>(size);
        return part < 1.0f ? 0.5f + (share - 0.5f) * part : share;
    };
    for (int y = 0; y < made.height; ++y) {
        const float v = seen(y, made.height);
        for (int x = 0; x < made.width; ++x, out += 4) {
            const float u = seen(x, made.width);
            const auto [su, sv] = storedPoint(shown.mirrored ? 1.0f - u : u, v, shown.rotation);
            const Between across = between(su, shown.width);
            const Between down = between(sv, shown.height);
            const std::uint8_t* const upper = shown.pixels.data() + down.first * row;
            const std::uint8_t* const lower = shown.pixels.data() + down.next * row;
            for (std::size_t c = 0; c < 3; ++c) {
                const auto mixed = [&](const std::uint8_t* line) {
                    return std::lerp(static_cast<float>(line[across.first * 4 + c]),
                                     static_cast<float>(line[across.next * 4 + c]), across.share);
                };
                out[c] = static_cast<std::uint8_t>(std::lerp(mixed(upper), mixed(lower), down.share) + 0.5f);
            }
            out[3] = 255;
        }
    }
    return made;
}

std::optional<PictureFormat> pictureFormatOf(std::string_view name) {
    const std::size_t dot = name.rfind('.');
    if (dot == std::string_view::npos) return std::nullopt;
    const std::string_view extension = name.substr(dot + 1);
    const auto is = [&](std::string_view wanted) {
        return std::ranges::equal(extension, wanted, {},
                                  [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    };
    if (is("png")) return PictureFormat::Png;
    if (is("jpg") || is("jpeg")) return PictureFormat::Jpeg;
    return std::nullopt;
}

std::vector<std::byte> encodedPicture(const Picture& picture, PictureFormat format) {
    const bool png = format == PictureFormat::Png;
    std::vector<std::byte> file = png ? encodePng(picture.width, picture.height, picture.pixels)
                                      : encodeJpeg(picture.width, picture.height, picture.pixels);
    if (file.empty() || !picture.takenAt) return file;
    const std::string exif = exifData(*picture.takenAt, localOffset(*picture.takenAt));
    if (exif.empty()) return file;
    if (png)
        addToPng(file, exif);
    else
        addToJpeg(file, exif);
    return file;
}

std::vector<std::byte> plainPng(const Picture& picture) {
    const auto width = static_cast<std::size_t>(picture.width);
    const auto height = static_cast<std::size_t>(picture.height);
    constexpr std::size_t mostInBlock = 65535; // of deflate's uncompressed ones
    const std::size_t size = (width * 3 + 1) * height;
    const std::size_t blocks = (size + mostInBlock - 1) / mostInBlock;
    const std::size_t data = 2 + blocks * 5 + size + 4;
    PngWriter png;
    png.reserve(data + 64);
    png.text("\x89PNG\r\n\x1A\n");
    png.begin("IHDR", 13);
    png.number(static_cast<std::uint32_t>(width));
    png.number(static_cast<std::uint32_t>(height));
    for (const int b : {8, 2, 0, 0, 0}) png.byte(static_cast<std::uint8_t>(b)); // 8 bits, RGB
    png.end();
    png.begin("IDAT", data);
    png.byte(0x78); // zlib's header
    png.byte(0x01);
    std::size_t left = size;
    std::size_t inBlock = 0;
    std::uint32_t a = 1; // Adler-32's
    std::uint32_t b = 0;
    const auto put = [&](std::uint8_t value) {
        if (inBlock == 0) {
            inBlock = std::min(left, mostInBlock);
            left -= inBlock;
            png.byte(left == 0 ? 1 : 0);
            for (const std::size_t part : {inBlock, ~inBlock}) {
                png.byte(static_cast<std::uint8_t>(part & 0xFFU));
                png.byte(static_cast<std::uint8_t>(part >> 8U & 0xFFU));
            }
        }
        --inBlock;
        png.byte(value);
        a = (a + value) % 65521U;
        b = (b + a) % 65521U;
    };
    const std::uint8_t* pixel = picture.pixels.data();
    for (std::size_t y = 0; y < height; ++y) {
        put(0); // the row as it is
        for (std::size_t x = 0; x < width; ++x, pixel += 4)
            for (std::size_t c = 0; c < 3; ++c) put(pixel[c]);
    }
    png.number(b << 16U | a);
    png.end();
    png.begin("IEND", 0);
    png.end();
    return png.take();
}

void savePicture(const Picture& picture, std::string_view path) {
    const auto failed = [&](std::string_view why) {
        return std::runtime_error{std::format("can't save the picture to '{}': {}", path, why)};
    };
    const auto format = pictureFormatOf(path);
    if (!format) throw failed("its name must end in .png, .jpg or .jpeg");
    const std::vector<std::byte> bytes = encodedPicture(picture, *format);
    if (bytes.empty()) throw failed("it couldn't be encoded");
#if defined(__EMSCRIPTEN__)
    const std::string name{path.substr(path.find_last_of("/\\") + 1)};
    imlui_web_picture_save(name.c_str(), bytes.data(), bytes.size());
#else
    std::filesystem::path target;
    try {
        target = std::u8string{path.begin(), path.end()};
    } catch (const std::exception&) {
        throw failed("not valid UTF-8");
    }
    static std::atomic<unsigned> saves = 0; // two at once don't share a temporary file
    std::filesystem::path temporary = target;
    temporary += std::format(".{}.partial", ++saves);
    const std::string error = platform::replaceFileAtomically(
        target, temporary, {reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    if (!error.empty()) throw failed(error);
#endif
}

} // namespace imlui::video
