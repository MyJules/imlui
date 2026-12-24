// A video frame's colors to RGBA, on the CPU. Any thread: a decoder converts on its own, so the main thread only hands
// the pixels to the renderer.
//
// The formulas are BT.601's and BT.709's, in 16.16 fixed point (within 1 of the exact value). U and V are taken as they
// are for the two or four pixels they cover, not interpolated. The loops are plain ones a compiler vectorizes: a row's
// U and V are first spread to one a pixel, then every pixel is computed alike.
export module imlui.features.video.convert;

import std;

import imlui.features.video.frame;

export namespace imlui::video {

/// Writes `frame` to `out` as RGBA, opaque, rows without padding; its rotation is left to who draws it. False, with
/// nothing written, for a frame without a size or a plane its layout needs, rows shorter than its width, or an `out`
/// that isn't rgbaBytes(width, height) long.
[[nodiscard]] bool convertToRgba(const Frame& frame, std::span<std::uint8_t> out);

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

constexpr int fixedBits = 16;

constexpr std::int32_t toFixed(double value) {
    return static_cast<std::int32_t>(value * (1 << fixedBits) + (value < 0 ? -0.5 : 0.5));
}

/// The factors of a YUV pixel's parts in its RGB, 16.16.
struct YuvFactors {
    std::int32_t yOffset = 0;
    std::int32_t y = 0;
    std::int32_t redV = 0;
    std::int32_t greenU = 0;
    std::int32_t greenV = 0;
    std::int32_t blueU = 0;
};

constexpr YuvFactors yuvFactors(ColorSpec color) {
    // The weights of red and blue in the luma: what tells the matrices apart.
    const double red = color.matrix == ColorMatrix::Bt601 ? 0.299 : 0.2126;
    const double blue = color.matrix == ColorMatrix::Bt601 ? 0.114 : 0.0722;
    const double green = 1.0 - red - blue;
    const double y = color.fullRange ? 1.0 : 255.0 / 219.0;
    const double c = color.fullRange ? 1.0 : 255.0 / 224.0;
    return {.yOffset = color.fullRange ? 0 : 16,
            .y = toFixed(y),
            .redV = toFixed(c * 2.0 * (1.0 - red)),
            .greenU = toFixed(c * -2.0 * (1.0 - blue) * blue / green),
            .greenV = toFixed(c * -2.0 * (1.0 - red) * red / green),
            .blueU = toFixed(c * 2.0 * (1.0 - blue))};
}

constexpr std::uint32_t toByte(std::int32_t fixed) {
    return static_cast<std::uint32_t>(std::clamp(fixed >> fixedBits, 0, 255));
}

/// A pixel's four bytes at once: every platform imlui builds for is little-endian.
void storePixel(std::uint8_t* out, std::uint32_t red, std::uint32_t green, std::uint32_t blue) {
    static_assert(std::endian::native == std::endian::little);
    const std::uint32_t pixel = red | green << 8 | blue << 16 | 0xFF000000U;
    std::memcpy(out, &pixel, sizeof pixel);
}

/// A row with a Y, a U and a V for each pixel.
void convertYuvRow(const std::uint8_t* y, const std::uint8_t* u, const std::uint8_t* v, std::size_t width,
                   const YuvFactors& factors, std::uint8_t* out) {
    const YuvFactors f = factors; // a copy, so the compiler knows `out` doesn't change it
    constexpr std::int32_t half = 1 << (fixedBits - 1);
    for (std::size_t x = 0; x < width; ++x) {
        const std::int32_t luma = (y[x] - f.yOffset) * f.y + half;
        const std::int32_t cb = u[x] - 128;
        const std::int32_t cr = v[x] - 128;
        storePixel(out + x * 4, toByte(luma + cr * f.redV), toByte(luma + cb * f.greenU + cr * f.greenV),
                   toByte(luma + cb * f.blueU));
    }
}

/// A row that is RGB already, its red and blue `swapped` or not.
void copyRgbRow(const std::uint8_t* in, std::size_t width, bool swapped, std::uint8_t* out) {
    for (std::size_t x = 0; x < width; ++x) {
        std::uint32_t pixel = 0;
        std::memcpy(&pixel, in + x * 4, sizeof pixel);
        const std::uint32_t first = pixel & 0xFFU;
        const std::uint32_t third = pixel >> 16 & 0xFFU;
        storePixel(out + x * 4, swapped ? third : first, pixel >> 8 & 0xFFU, swapped ? first : third);
    }
}

/// `count` samples, `step` bytes apart, each written twice.
void spreadChroma(const std::uint8_t* in, std::size_t step, std::size_t count, std::uint8_t* out) {
    for (std::size_t x = 0; x < count; ++x)
        out[x * 2] = out[x * 2 + 1] = in[x * step];
}

const std::uint8_t* planeRow(const Plane& plane, int row) { return plane.data + plane.stride * row; }

/// The planes the layout has are there, their rows at least as long as the visible ones.
bool hasPlanes(const Frame& frame) {
    const std::ptrdiff_t width = frame.width;
    const std::ptrdiff_t pairs = (width + 1) / 2;
    const auto holds = [&](std::size_t plane, std::ptrdiff_t bytes) {
        return frame.planes[plane].data && std::abs(frame.planes[plane].stride) >= bytes;
    };
    switch (frame.layout) {
    case PixelLayout::Nv12: return holds(0, width) && holds(1, pairs * 2);
    case PixelLayout::I420: return holds(0, width) && holds(1, pairs) && holds(2, pairs);
    case PixelLayout::Yuy2: return holds(0, pairs * 4);
    case PixelLayout::Bgra:
    case PixelLayout::Rgba: return holds(0, width * 4);
    }
    return false;
}

} // namespace

bool convertToRgba(const Frame& frame, std::span<std::uint8_t> out) {
    const std::size_t bytes = rgbaBytes(frame.width, frame.height);
    if (bytes == 0 || out.size() != bytes || !hasPlanes(frame)) return false;
    const auto width = static_cast<std::size_t>(frame.width);
    const auto outRow = [&](int row) { return out.data() + static_cast<std::size_t>(row) * width * 4; };

    if (frame.layout == PixelLayout::Bgra || frame.layout == PixelLayout::Rgba) {
        const bool swapped = frame.layout == PixelLayout::Bgra;
        for (int row = 0; row < frame.height; ++row)
            copyRgbRow(planeRow(frame.planes[0], row), width, swapped, outRow(row));
        return true;
    }

    const YuvFactors factors = yuvFactors(frame.color);
    const std::size_t pairs = (width + 1) / 2;
    // A row's Y (YUY2's, which are spread among the others), U and V, one a pixel, an odd width's last pair whole.
    std::vector<std::uint8_t> spread(pairs * 2 * 3);
    std::uint8_t* const luma = spread.data();
    std::uint8_t* const u = luma + pairs * 2;
    std::uint8_t* const v = u + pairs * 2;
    for (int row = 0; row < frame.height; ++row) {
        const std::uint8_t* y = planeRow(frame.planes[0], row);
        if (frame.layout == PixelLayout::Yuy2) {
            spreadChroma(y + 1, 4, pairs, u);
            spreadChroma(y + 3, 4, pairs, v);
            for (std::size_t x = 0; x < width; ++x)
                luma[x] = y[x * 2];
            y = luma;
        } else if (row % 2 == 0) { // a row of U and V is for two of Y
            const std::uint8_t* chroma = planeRow(frame.planes[1], row / 2);
            const bool interleaved = frame.layout == PixelLayout::Nv12;
            spreadChroma(chroma, interleaved ? 2 : 1, pairs, u);
            spreadChroma(interleaved ? chroma + 1 : planeRow(frame.planes[2], row / 2), interleaved ? 2 : 1, pairs, v);
        }
        convertYuvRow(y, u, v, width, factors, outRow(row));
    }
    return true;
}

} // namespace imlui::video
