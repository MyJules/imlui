// decodeImage(): PNG and JPEG bytes to RGBA pixels, with stb_image.
export module imlui.image.decode;

import std;

import stb_image;

export namespace imlui {

/// A decoded image: `width` x `height` RGBA pixels, 8 bits per channel, rows top to bottom, straight alpha.
/// Move-only: it owns the decoder's buffer, so the pixels aren't copied out of it.
struct DecodedImage {
    /// Frees the decoder's buffer.
    struct FreePixels {
        void operator()(std::uint8_t* buffer) const;
    };

    int width = 0;
    int height = 0;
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
[[nodiscard]] DecodedImage decodeImage(std::span<const std::byte> bytes);

} // namespace imlui

module :private;

namespace imlui {

void DecodedImage::FreePixels::operator()(std::uint8_t* buffer) const { stbi::stbi_image_free(buffer); }

namespace {

/// Whether `bytes` is a progressive JPEG: its frame header (the first SOFn marker, which stb_image reads before any
/// scan) is SOF2. Walks the marker segments before it by their lengths, so only the headers are read.
bool progressiveJpeg(std::span<const std::byte> bytes) {
    const auto at = [&](std::size_t i) { return std::to_integer<unsigned>(bytes[i]); };
    if (bytes.size() < 4 || at(0) != 0xFF || at(1) != 0xD8) return false; // not a JPEG (SOI)
    std::size_t i = 2;
    while (i < bytes.size()) {
        if (at(i) != 0xFF) return false; // not a marker: stb_image rejects it too
        while (i < bytes.size() && at(i) == 0xFF) // fill bytes
            ++i;
        if (i >= bytes.size()) return false;
        const unsigned marker = at(i++);
        if (marker == 0xC2) return true;
        // Another frame header (C0-CF but DHT C4, JPG C8, DAC CC); or the scan or the end before any.
        if ((marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) ||
            marker == 0xD9 || marker == 0xDA)
            return false;
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8)) continue; // no length
        if (i + 2 > bytes.size()) return false;
        const std::size_t length = (at(i) << 8) | at(i + 1);
        if (length < 2) return false;
        i += length;
    }
    return false;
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
std::string_view heavyImage(std::span<const std::byte> bytes, const stbi::stbi_uc* data, int size) {
    if (progressiveJpeg(bytes)) return " from a progressive JPEG";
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

} // namespace

bool DecodedImage::ok() const { return error.empty() && width > 0 && height > 0; }

DecodedImage decodeImage(std::span<const std::byte> bytes) {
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
    if (w > 0 && h > 0) {
        const std::string_view heavy = heavyImage(bytes, data, size);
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
    out.rgba = {pixels, static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4};
    return out;
}

} // namespace imlui
