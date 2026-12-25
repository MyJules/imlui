// Where a picture's samples are in the buffer an Android codec decoded it into, and a copy of the part that is seen.
// Devices differ: planar or interleaved chroma, V before U, padded rows, rows between the planes, a crop. Nothing of
// Android's here, so what other phones give is tested on any machine.
export module imlui.features.video.codec_picture;

import std;

import imlui.features.video.frame;

export namespace imlui::video {

/// What a codec's output format says.
struct CodecPictureFormat {
    /// The seen part, its last column and row included, as Android counts them.
    struct Crop {
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
    };
    int colorFormat = 0; ///< MediaCodecInfo.CodecCapabilities' COLOR_...
    int width = 0;       ///< with what the crop leaves out
    int height = 0;
    int stride = 0;      ///< bytes from a row to the next; 0: not said
    int sliceHeight = 0; ///< rows from a plane to the next; 0: not said
    std::optional<Crop> crop{};
    /// The planes as the system describes them for Java's Image ("image-data", a MediaImage2), empty when it doesn't:
    /// exact where the numbers above are a convention.
    std::span<const std::byte> imageData{};
};

/// The samples of a plane, in bytes: the first seen one, and how far it is to the next in a row and to the next row's.
struct CodecPlane {
    std::size_t offset = 0;
    std::size_t step = 1;
    std::size_t stride = 0;
};

/// A picture, 4:2:0.
struct CodecPicture {
    int width = 0; ///< what is seen
    int height = 0;
    int bits = 8;                       ///< as Frame's: 8, or 16 whose high 10 count
    std::array<CodecPlane, 3> planes{}; ///< Y, U, V
};

/// The message when it is a format imlui can't show.
[[nodiscard]] std::expected<CodecPicture, std::string> codecPicture(const CodecPictureFormat& format);

/// The seen part of the picture in `buffer`, in memory of its own: the size, the layout and the planes of a Frame, the
/// rest left as it is made. nullopt when the buffer is too short for the picture.
[[nodiscard]] std::optional<Frame> copyCodecPicture(const CodecPicture& picture, std::span<const std::uint8_t> buffer);

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

// MediaCodecInfo.CodecCapabilities' color formats, and the vendors' own for the same layouts.
constexpr int planar = 19;
constexpr int packedPlanar = 20;
constexpr int semiPlanar = 21;
constexpr int packedSemiPlanar = 39;
constexpr int tiSemiPlanar = 0x7F000100;
constexpr int qualcommSemiPlanar = 0x7FA30C00;
constexpr int qualcommSemiPlanar32m = 0x7FA30C04;
constexpr int semiPlanarP010 = 54;

constexpr int maxCodecSide = 32768;

/// Android's MediaImage2 (frameworks/native, media/hardware/VideoAPI.h).
struct ImageDescription {
    struct Plane {
        std::uint32_t offset;
        std::int32_t columnStep;
        std::int32_t rowStep;
        std::uint32_t columnsPerSample;
        std::uint32_t rowsPerSample;
    };
    std::uint32_t type; ///< 1: YUV
    std::uint32_t planeCount;
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t bitDepth;
    std::uint32_t allocatedBits;
    std::array<Plane, 4> planes;
};
static_assert(sizeof(ImageDescription) == 104);

/// nullopt when there is none, or one of something else than 4:2:0.
std::optional<ImageDescription> imageDescription(std::span<const std::byte> data) {
    if (data.size() < sizeof(ImageDescription)) return std::nullopt;
    ImageDescription image{};
    std::memcpy(&image, data.data(), sizeof image);
    if (image.type != 1 || image.planeCount != 3) return std::nullopt;
    for (std::size_t i = 0; i < 3; ++i) {
        const auto& p = image.planes[i];
        const std::uint32_t sampling = i == 0 ? 1 : 2;
        if (p.columnStep <= 0 || p.rowStep <= 0 || p.columnsPerSample != sampling || p.rowsPerSample != sampling)
            return std::nullopt;
    }
    return image;
}

} // namespace

std::expected<CodecPicture, std::string> codecPicture(const CodecPictureFormat& format) {
    if (format.width <= 0 || format.height <= 0 || format.width > maxCodecSide || format.height > maxCodecSide)
        return std::unexpected{std::format("pictures of {} x {}", format.width, format.height)};
    CodecPicture p{.width = format.width, .height = format.height};
    if (const auto image = imageDescription(format.imageData)) {
        const bool deep = image->bitDepth == 10 && image->allocatedBits == 16;
        if (!deep && (image->bitDepth != 8 || image->allocatedBits != 8))
            return std::unexpected{std::format("pictures of {} bits a color", image->bitDepth)};
        p.bits = deep ? 16 : 8;
        for (std::size_t i = 0; i < 3; ++i)
            p.planes[i] = {.offset = image->planes[i].offset,
                           .step = static_cast<std::size_t>(image->planes[i].columnStep),
                           .stride = static_cast<std::size_t>(image->planes[i].rowStep)};
    } else {
        const std::size_t sample = format.colorFormat == semiPlanarP010 ? 2 : 1;
        const auto stride = std::max(static_cast<std::size_t>(std::max(format.stride, 0)),
                                     static_cast<std::size_t>(format.width) * sample);
        const auto rows = static_cast<std::size_t>(std::max(format.sliceHeight, format.height));
        const std::size_t chroma = stride * rows;
        p.planes[0] = {.offset = 0, .step = sample, .stride = stride};
        switch (format.colorFormat) {
        case planar:
        case packedPlanar: {
            const std::size_t half = (stride + 1) / 2;
            p.planes[1] = {.offset = chroma, .step = 1, .stride = half};
            p.planes[2] = {.offset = chroma + half * ((rows + 1) / 2), .step = 1, .stride = half};
            break;
        }
        case semiPlanar:
        case packedSemiPlanar:
        case tiSemiPlanar:
        case qualcommSemiPlanar:
        case qualcommSemiPlanar32m:
            p.planes[1] = {.offset = chroma, .step = 2, .stride = stride};
            p.planes[2] = {.offset = chroma + 1, .step = 2, .stride = stride};
            break;
        case semiPlanarP010:
            p.bits = 16;
            p.planes[1] = {.offset = chroma, .step = 2 * sample, .stride = stride};
            p.planes[2] = {.offset = chroma + sample, .step = 2 * sample, .stride = stride};
            break;
        default: return std::unexpected{std::format("pictures in the color format 0x{:X}", format.colorFormat)};
        }
    }
    if (const auto& crop = format.crop; crop && crop->left >= 0 && crop->top >= 0 && crop->right >= crop->left &&
                                        crop->bottom >= crop->top && crop->right < format.width &&
                                        crop->bottom < format.height) {
        // From a whole pair: U and V are one for two pixels each way.
        const auto left = static_cast<std::size_t>(crop->left / 2);
        const auto top = static_cast<std::size_t>(crop->top / 2);
        p.planes[0].offset += top * 2 * p.planes[0].stride + left * 2 * p.planes[0].step;
        for (std::size_t i = 1; i < 3; ++i)
            p.planes[i].offset += top * p.planes[i].stride + left * p.planes[i].step;
        p.width = crop->right - crop->left + 1;
        p.height = crop->bottom - crop->top + 1;
    }
    return p;
}

std::optional<Frame> copyCodecPicture(const CodecPicture& picture, std::span<const std::uint8_t> buffer) {
    if (picture.width <= 0 || picture.height <= 0) return std::nullopt;
    const auto width = static_cast<std::size_t>(picture.width);
    const auto height = static_cast<std::size_t>(picture.height);
    const std::size_t pairs = (width + 1) / 2;
    const std::size_t pairRows = (height + 1) / 2;
    const std::size_t sample = picture.bits > 8 ? 2 : 1;
    const auto fits = [&](const CodecPlane& plane, std::size_t columns, std::size_t rows) {
        return plane.offset + (rows - 1) * plane.stride + (columns - 1) * plane.step + sample <= buffer.size();
    };
    const auto& [y, u, v] = picture.planes;
    if (!fits(y, width, height) || !fits(u, pairs, pairRows) || !fits(v, pairs, pairRows)) return std::nullopt;

    const std::shared_ptr<std::uint8_t[]> pixels =
        std::make_shared_for_overwrite<std::uint8_t[]>((width * height + pairs * pairRows * 2) * sample);
    const auto copyPlane = [&](const CodecPlane& from, std::size_t columns, std::size_t rows, std::uint8_t* to) {
        for (std::size_t row = 0; row < rows; ++row, to += columns * sample) {
            const std::uint8_t* in = buffer.data() + from.offset + row * from.stride;
            if (from.step == sample)
                std::memcpy(to, in, columns * sample);
            else if (sample == 1)
                for (std::size_t x = 0; x < columns; ++x)
                    to[x] = in[x * from.step];
            else
                for (std::size_t x = 0; x < columns; ++x)
                    std::memcpy(to + x * 2, in + x * from.step, 2);
        }
    };
    std::uint8_t* const luma = pixels.get();
    std::uint8_t* const chroma = luma + width * height * sample;
    copyPlane(y, width, height, luma);
    Frame frame{.width = picture.width, .height = picture.height, .bits = picture.bits};
    frame.planes[0] = {.data = luma, .stride = static_cast<std::ptrdiff_t>(width * sample)};
    if (u.step == 2 * sample && v.step == u.step && v.offset == u.offset + sample && v.stride == u.stride) {
        // U and V interleaved, as Nv12 has them: whole rows.
        frame.layout = PixelLayout::Nv12;
        copyPlane({.offset = u.offset, .step = sample, .stride = u.stride}, pairs * 2, pairRows, chroma);
        frame.planes[1] = {.data = chroma, .stride = static_cast<std::ptrdiff_t>(pairs * 2 * sample)};
    } else {
        frame.layout = PixelLayout::I420;
        std::uint8_t* const second = chroma + pairs * pairRows * sample;
        copyPlane(u, pairs, pairRows, chroma);
        copyPlane(v, pairs, pairRows, second);
        frame.planes[1] = {.data = chroma, .stride = static_cast<std::ptrdiff_t>(pairs * sample)};
        frame.planes[2] = {.data = second, .stride = static_cast<std::ptrdiff_t>(pairs * sample)};
    }
    frame.keepAlive = std::shared_ptr<void>{pixels, luma};
    return frame;
}

} // namespace imlui::video
