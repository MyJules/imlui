// decodeImage(): PNG and JPEG bytes to RGBA pixels, with stb_image.
export module imlui.image.decode;

import std;

import stb_image;

export namespace imlui {

/// The size in pixels an image is shown at: a side of 0 follows from the other, and both 0 is the image's own size.
/// `fit`: inside that size (FillMode::Fit), where otherwise it covers it.
struct ShownSize {
    float width = 0.0f;
    float height = 0.0f;
    bool fit = false;
};

/// How large decodeImage() is to give an image back.
struct DecodeSize {
    ShownSize shown{};
    int maxSide = 0;   ///< the longest side there may be; 0: no limit
    int reduction = 0; ///< exactly so many times smaller; 0: as the others say (imageReduction())
};

/// How many times smaller (a power of 2) an image of `width` x `height` pixels may be kept and still have a pixel for
/// each it is shown at; more when a side would otherwise be longer than `maxSide` (0: no limit).
[[nodiscard]] int imageReduction(ShownSize shown, int width, int height, int maxSide);

/// A decoded image: `width` x `height` RGBA pixels, 8 bits per channel, rows top to bottom, straight alpha.
/// Move-only: it owns the decoder's buffer, so the pixels aren't copied out of it.
struct DecodedImage {
    /// Frees the decoder's buffer.
    struct FreePixels {
        void operator()(std::uint8_t* buffer) const;
    };

    int width = 0;
    int height = 0;
    int reduction = 1; ///< how many times smaller than the picture `width` x `height` is
    int fullWidth = 0; ///< the picture's own size, `width` x `height` when it isn't reduced
    int fullHeight = 0;
    std::span<const std::uint8_t> rgba; ///< `width * height * 4` bytes in `pixels`; empty on error
    std::string error;                  ///< why decoding failed; "" on success
    bool outOfMemory = false;           ///< it failed for want of memory: the same bytes may decode later
    std::unique_ptr<std::uint8_t[], FreePixels> pixels;

    [[nodiscard]] bool ok() const;
};

/// The most bytes of RGBA pixels (4 per pixel) decodeImage() decodes an image to: 256 MiB, 8192 x 8192 pixels (more
/// than the image cache's default budget, ImageCache::defaultBudget: such an image is kept until the next frame). A small file can declare a huge image (a flat 16384 x
/// 16384 PNG is about 1 MiB and decodes to 1 GiB, and its texture takes as much again), so the size is checked from
/// the header before anything is decoded.
inline constexpr std::size_t maxImageBytes = std::size_t{256} << 20;

/// The most bytes of RGBA pixels decodeImage() decodes an image to that takes stb_image about twice the usual peak
/// memory: 128 MiB, about 5792 x 5792 pixels, so half the pixels give about the same peak.
/// - A progressive JPEG: stb_image keeps every DCT coefficient until its last scan, 2 bytes per sample (6 per pixel at
///   full chroma resolution), next to its per-component planes and the output.
/// - A 16-bit PNG: its inflated data and its decoded image are 16 bits per sample, twice an 8-bit PNG's, before
///   they are converted to the 8-bit output.
/// - An interlaced PNG: each of its 7 passes is decoded into a buffer of its own, next to the inflated data and the
///   output.
inline constexpr std::size_t maxHeavyImageBytes = maxImageBytes / 2;

/// Decodes a PNG or JPEG file held in `bytes`. Any other format, a damaged file, one larger than 16384 pixels on a
/// side or one whose pixels would take more than maxImageBytes (maxHeavyImageBytes for a progressive JPEG, a 16-bit
/// or an interlaced PNG) gives an image with `error` set and no pixels. So does one whose data takes far more memory
/// than the size in its header does (a PNG of a few pixels can inflate to gigabytes).
///
/// A JPEG that says it lies on its side or mirrored (the orientation in its EXIF data, as phones' cameras write it) is
/// turned upright: `width` and `height` are the upright picture's.
///
/// With a `size`, it is made smaller by imageReduction() of its upright size: each pixel is then the average of a
/// square of that side. stb_image decodes the whole picture first, so this saves the memory it is kept in, not the
/// decoder's.
[[nodiscard]] DecodedImage decodeImage(std::span<const std::byte> bytes, const DecodeSize& size = {});

/// Whether `bytes`, a file's first ones, start as a PNG or a JPEG does.
[[nodiscard]] bool startsAsImage(std::span<const std::byte> bytes);

} // namespace imlui

module :private;

namespace imlui {

void DecodedImage::FreePixels::operator()(std::uint8_t* buffer) const { stbi::stbi_image_free(buffer); }

namespace {

/// The orientation in the TIFF data of an EXIF segment, 1 to 8 (tag 0x0112 of its first directory); 1 when it has none
/// or is damaged.
int exifOrientation(std::span<const std::byte> tiff) {
    const auto at = [&](std::size_t i) { return std::to_integer<std::uint32_t>(tiff[i]); };
    if (tiff.size() < 8 || at(0) != at(1) || (at(0) != 'I' && at(0) != 'M')) return 1;
    const bool little = at(0) == 'I';
    const auto u16 = [&](std::size_t i) { return little ? at(i) | (at(i + 1) << 8) : (at(i) << 8) | at(i + 1); };
    const std::size_t directory = little ? u16(4) | (u16(6) << 16) : (u16(4) << 16) | u16(6);
    if (directory > tiff.size() - 2) return 1;
    const std::size_t count = u16(directory);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t entry = directory + 2 + i * 12; // the tag, the type, the count (4 bytes), the value
        if (entry + 12 > tiff.size()) return 1;
        if (u16(entry) != 0x0112) continue;
        const std::uint32_t value = u16(entry + 8);
        return u16(entry + 2) == 3 && value >= 1 && value <= 8 ? static_cast<int>(value) : 1; // 3: SHORT
    }
    return 1;
}

/// What a JPEG's marker segments say before its picture.
struct JpegHeader {
    bool progressive = false; ///< the frame header (the first SOFn marker, as stb_image reads it) is SOF2
    int orientation = 1;      ///< how it is stored, as EXIF numbers it; 1: upright
};

/// Walks the segments up to the frame header by their lengths, so only the headers are read. Of anything but a JPEG,
/// the defaults.
JpegHeader jpegHeader(std::span<const std::byte> bytes) {
    JpegHeader header;
    const auto at = [&](std::size_t i) { return std::to_integer<unsigned>(bytes[i]); };
    if (bytes.size() < 4 || at(0) != 0xFF || at(1) != 0xD8) return header; // not a JPEG (SOI)
    bool exif = false;
    std::size_t i = 2;
    while (i < bytes.size()) {
        if (at(i) != 0xFF) return header;         // not a marker: stb_image rejects it too
        while (i < bytes.size() && at(i) == 0xFF) // fill bytes
            ++i;
        if (i >= bytes.size()) return header;
        const unsigned marker = at(i++);
        header.progressive = marker == 0xC2;
        // A frame header (C0-CF but DHT C4, JPG C8, DAC CC); or the scan or the end before any.
        if ((marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) ||
            marker == 0xD9 || marker == 0xDA)
            return header;
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8)) continue; // no length
        if (i + 2 > bytes.size()) return header;
        const std::size_t length = (at(i) << 8) | at(i + 1);
        if (length < 2) return header;
        // APP1 with "Exif", two zeros and a TIFF file. (XMP is an APP1 too.)
        if (marker == 0xE1 && !exif && length > 8 && i + length <= bytes.size()) {
            const std::span<const std::byte> segment = bytes.subspan(i + 2, length - 2);
            constexpr std::array<char, 6> name{'E', 'x', 'i', 'f', 0, 0};
            exif = std::ranges::equal(segment.first(name.size()), std::as_bytes(std::span{name}));
            if (exif) header.orientation = exifOrientation(segment.subspan(name.size()));
        }
        i += length;
    }
    return header;
}

/// Whether `bytes` is an interlaced PNG (Adam7): the interlace method in its IHDR, the chunk every PNG starts with.
bool interlacedPng(std::span<const std::byte> bytes) {
    constexpr std::array<unsigned, 8> signature{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    // The signature, then IHDR: length (4), "IHDR", width (4), height (4), bit depth, color type, compression,
    // filter, interlace (byte 28).
    if (bytes.size() < 29) return false;
    const auto at = [&](std::size_t i) { return std::to_integer<unsigned>(bytes[i]); };
    for (std::size_t i = 0; i < signature.size(); ++i)
        if (at(i) != signature[i]) return false;
    if (at(12) != 'I' || at(13) != 'H' || at(14) != 'D' || at(15) != 'R') return false;
    return at(28) == 1;
}

/// Why the size limit is maxHeavyImageBytes for `bytes` ("" when it is maxImageBytes), as the error message says it.
std::string_view heavyImage(std::span<const std::byte> bytes, const JpegHeader& jpeg, const stbi::stbi_uc* data,
                            int size) {
    if (jpeg.progressive) return " from a progressive JPEG";
    if (stbi::stbi_is_16_bit_from_memory(data, size)) return " from a 16-bit PNG";
    if (interlacedPng(bytes)) return " from an interlaced PNG";
    return "";
}

/// The most bytes one of stb_image's buffers may take for an image of `pixels`, from a file of `fileSize` bytes. The
/// largest a sound image needs is a PNG's inflated data: 4 samples of `sampleBytes` a pixel and a byte a row, which an
/// interlaced one exceeds a little (its passes have more rows), and so does one with padding after its pixels, so that
/// the buffer doubles once; and the copy of its compressed data, which doubles as its chunks come, up to twice the
/// file. The rest of the buffers are smaller: the decoded pixels, and a progressive JPEG's coefficients (2 bytes a
/// sample, the sides rounded up to 32). What is small at any size (those roundings, the decoder's own state) is in the
/// 16 MiB.
std::size_t allocationLimit(std::size_t pixels, std::size_t rows, std::size_t sampleBytes, std::size_t fileSize) {
    return std::max(2 * (pixels * 4 * sampleBytes + rows), 2 * fileSize) + (std::size_t{16} << 20);
}

/// Why stb_image failed, as decodeImage() reports it.
std::string decoderError() {
    const char* reason = stbi::stbi_failure_reason();
    return std::string{"not a PNG or JPEG image ("} + (reason ? reason : "unknown error") + ")";
}

/// `width` x `height` pixels at `from`, made `n` times smaller (the average of each n x n square, cut at the right and
/// the bottom; a pixel counts by its alpha) and turned upright from how EXIF's `orientation` says they lie, into `to`.
/// Upright, `outWidth` pixels are in a row.
void reduceUpright(const std::uint8_t* from, int width, int height, int n, int orientation, std::uint8_t* to,
                   int outWidth) {
    const int columns = (width + n - 1) / n;
    const int rows = (height + n - 1) / n;
    // Where the stored pixel (0, 0) goes, and how far the next one of its row and of its column is from there.
    const bool sideways = orientation >= 5;
    const bool fromRight = orientation == 2 || orientation == 3 || orientation == 6 || orientation == 7;
    const bool fromBottom = orientation == 3 || orientation == 4 || orientation == 7 || orientation == 8;
    const std::ptrdiff_t line = outWidth;
    const std::ptrdiff_t outRows = sideways ? columns : rows;
    const std::ptrdiff_t start = (fromBottom ? (outRows - 1) * line : 0) + (fromRight ? line - 1 : 0);
    const std::ptrdiff_t across = fromRight ? -1 : 1;
    const std::ptrdiff_t down = fromBottom ? -line : line;
    const std::ptrdiff_t stepX = sideways ? down : across;
    const std::ptrdiff_t stepY = sideways ? across : down;
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < columns; ++x) {
            const int right = std::min((x + 1) * n, width);
            const int bottom = std::min((y + 1) * n, height);
            std::array<std::uint64_t, 4> sum{};
            for (int v = y * n; v < bottom; ++v) {
                const std::uint8_t* p = from + (static_cast<std::ptrdiff_t>(v) * width + x * n) * 4;
                for (int u = x * n; u < right; ++u, p += 4) {
                    const std::uint64_t alpha = p[3];
                    sum[0] += p[0] * alpha;
                    sum[1] += p[1] * alpha;
                    sum[2] += p[2] * alpha;
                    sum[3] += alpha;
                }
            }
            std::uint8_t* out = to + (start + x * stepX + y * stepY) * 4;
            const std::uint64_t alpha = std::max<std::uint64_t>(sum[3], 1);
            for (std::size_t c = 0; c < 3; ++c)
                out[c] = static_cast<std::uint8_t>((sum[c] + alpha / 2) / alpha);
            const auto count = static_cast<std::uint64_t>(right - x * n) * static_cast<std::uint64_t>(bottom - y * n);
            out[3] = static_cast<std::uint8_t>((sum[3] + count / 2) / count);
        }
}

} // namespace

bool startsAsImage(std::span<const std::byte> bytes) {
    const auto starts = [&](auto... first) {
        const std::array signature{static_cast<std::byte>(first)...};
        return bytes.size() >= signature.size() && std::ranges::equal(bytes.first(signature.size()), signature);
    };
    return starts(0xFF, 0xD8) || starts(0x89, 'P', 'N', 'G');
}

bool DecodedImage::ok() const { return error.empty() && width > 0 && height > 0; }

int imageReduction(ShownSize shown, int width, int height, int maxSide) {
    // Whether an image n times smaller has enough pixels.
    const auto enough = [&](int n) {
        const bool wide = static_cast<float>(width) >= shown.width * static_cast<float>(n);
        const bool high = static_cast<float>(height) >= shown.height * static_cast<float>(n);
        if (shown.width <= 0.0f) return high;
        if (shown.height <= 0.0f) return wide;
        return shown.fit ? wide || high : wide && high;
    };
    int n = 1;
    if (shown.width > 0.0f || shown.height > 0.0f)
        while (n < std::max(width, height) && enough(n * 2))
            n *= 2;
    while (maxSide > 0 && (std::max(width, height) + n - 1) / n > maxSide)
        n *= 2;
    return n;
}

DecodedImage decodeImage(std::span<const std::byte> bytes, const DecodeSize& wanted) {
    DecodedImage out;
    if (bytes.empty()) {
        out.error = "empty file";
        return out;
    }
    if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        out.error = "file too large";
        return out;
    }
    const auto* data = reinterpret_cast<const stbi::stbi_uc*>(bytes.data());
    const int size = static_cast<int>(bytes.size());
    int channels = 0;
    // The header alone gives the size, checked before decoding. A header that doesn't parse fails here: the decoder
    // parses the same header first (stbi_info reads what stbi_load does, for both formats built in: PNG and JPEG).
    int w = 0, h = 0;
    if (!stbi::stbi_info_from_memory(data, size, &w, &h, &channels)) {
        out.error = decoderError();
        return out;
    }
    const JpegHeader jpeg = jpegHeader(bytes);
    if (w > 0 && h > 0) {
        const std::string_view heavy = heavyImage(bytes, jpeg, data, size);
        const std::size_t limit = heavy.empty() ? maxImageBytes : maxHeavyImageBytes;
        if (static_cast<std::uint64_t>(w) * static_cast<std::uint64_t>(h) * 4 > limit) {
            out.error = std::format("too large ({} x {} pixels; at most {} MiB of pixels are decoded{})", w, h,
                                    limit >> 20, heavy);
            return out;
        }
    }
    const std::size_t sampleBytes = stbi::stbi_is_16_bit_from_memory(data, size) ? 2 : 1;
    const auto rows = static_cast<std::size_t>(h);
    const stbi::AllocationLimit limit{
        allocationLimit(static_cast<std::size_t>(w) * rows, rows, sampleBytes, bytes.size())};
    stbi::stbi_uc* pixels = stbi::stbi_load_from_memory(data, size, &out.width, &out.height, &channels, 4);
    if (!pixels) {
        const char* reason = stbi::stbi_failure_reason();
        out.outOfMemory = !limit.exceeded() && reason && std::string_view{reason} == "outofmem";
        out.error = limit.exceeded() ? std::format("its data takes far more memory than {} x {} pixels do", w, h)
                                     : decoderError();
        out.width = out.height = 0;
        return out;
    }
    // Kept, not copied: an image is held once here and once in its texture while it is uploaded.
    out.pixels.reset(pixels);
    const bool sideways = jpeg.orientation >= 5;
    out.fullWidth = sideways ? out.height : out.width;
    out.fullHeight = sideways ? out.width : out.height;
    out.reduction = wanted.reduction > 0 ? wanted.reduction
                                         : imageReduction(wanted.shown, out.fullWidth, out.fullHeight, wanted.maxSide);
    if (out.reduction > 1 || jpeg.orientation != 1) {
        const auto reduced = [&](int side) { return (side + out.reduction - 1) / out.reduction; };
        const int upWidth = reduced(out.fullWidth);
        const int upHeight = reduced(out.fullHeight);
        // NOLINTNEXTLINE(cppcoreguidelines-no-malloc): freed as the decoder's buffer is (FreePixels)
        pixels = static_cast<stbi::stbi_uc*>(
            std::malloc(static_cast<std::size_t>(upWidth) * static_cast<std::size_t>(upHeight) * 4));
        if (!pixels) {
            out = {};
            out.outOfMemory = true;
            out.error = "out of memory";
            return out;
        }
        reduceUpright(out.pixels.get(), out.width, out.height, out.reduction, jpeg.orientation, pixels, upWidth);
        out.pixels.reset(pixels); // the whole picture goes
        out.width = upWidth;
        out.height = upHeight;
    }
    out.rgba = {pixels, static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4};
    return out;
}

} // namespace imlui
