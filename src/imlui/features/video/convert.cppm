// A video frame's colors to RGBA, on the CPU. Any thread: a decoder converts on its own, so the main thread only hands
// the pixels to the renderer.
//
// The formulas are BT.601's, BT.709's and BT.2020's, in 16.16 fixed point (within 1 of the exact value). U and V are
// taken as they are for the pixels they cover, not interpolated. The loops are plain ones a compiler vectorizes: a
// row's U and V are first spread to one a pixel, then every pixel is computed alike.
//
// What a screen without HDR can't show as it is (PQ, HLG, BT.2020's wide colors) goes on from there through light:
//  1. to linear light, by the transfer's own curve (HLG's then through its system gamma, for a screen of 1000 nits);
//  2. its brightness into the screen's, by BT.2390's curve: up to about 90 nits as it is (of a video of 1000), and what
//     is brighter bent so that the video's peak is the screen's white. That white stands for 203 nits, which BT.2408
//     gives to paper white in HDR. The curve is for the luminance, so the color stays;
//  3. from BT.2020's red, green and blue to BT.709's, what they can't show cut off;
//  4. to the screen's numbers, by a gamma of 2.2.
// The curves are tables: some ten times the work of a picture without HDR.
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

/// The weights of red, green and blue in the luma: what tells the matrices apart.
struct LumaWeights {
    double red;
    double green;
    double blue;
};

constexpr LumaWeights lumaWeights(ColorMatrix matrix) {
    switch (matrix) {
    case ColorMatrix::Bt601: return {.red = 0.299, .green = 0.587, .blue = 0.114};
    case ColorMatrix::Bt709: break;
    case ColorMatrix::Bt2020: return {.red = 0.2627, .green = 0.6780, .blue = 0.0593};
    }
    return {.red = 0.2126, .green = 0.7152, .blue = 0.0722};
}

/// The factors of a YUV pixel's parts in its RGB, 16.16.
struct YuvFactors {
    std::int32_t yOffset = 0;
    std::int32_t center = 128; ///< of U and V
    std::int32_t y = 0;
    std::int32_t redV = 0;
    std::int32_t greenU = 0;
    std::int32_t greenV = 0;
    std::int32_t blueU = 0;
};

/// For samples of `bits` (8 to 12, so that nothing overflows), to an RGB of 0 to `white`.
constexpr YuvFactors yuvFactors(ColorSpec color, int bits, int white) {
    const auto [red, green, blue] = lumaWeights(color.matrix);
    const int step = 1 << (bits - 8); // of one in 8 bits
    const double full = (1 << bits) - 1;
    const double y = white / (color.fullRange ? full : 219.0 * step);
    const double c = white / (color.fullRange ? full : 224.0 * step);
    return {.yOffset = color.fullRange ? 0 : 16 * step,
            .center = 128 * step,
            .y = toFixed(y),
            .redV = toFixed(c * 2.0 * (1.0 - red)),
            .greenU = toFixed(c * -2.0 * (1.0 - blue) * blue / green),
            .greenV = toFixed(c * -2.0 * (1.0 - red) * red / green),
            .blueU = toFixed(c * 2.0 * (1.0 - blue))};
}

constexpr std::uint32_t toWhole(std::int32_t fixed, std::int32_t white) {
    return static_cast<std::uint32_t>(std::clamp(fixed >> fixedBits, 0, white));
}

/// A pixel's four bytes at once: every platform imlui builds for is little-endian.
void storePixel(std::uint8_t* out, std::uint32_t red, std::uint32_t green, std::uint32_t blue) {
    static_assert(std::endian::native == std::endian::little);
    const std::uint32_t pixel = red | green << 8 | blue << 16 | 0xFF000000U;
    std::memcpy(out, &pixel, sizeof pixel);
}

/// A row with a Y, a U and a V for each pixel: `store(x, red, green, blue)`, each up to `white`.
template <std::int32_t white, class Sample, class Store>
void convertYuvRow(const Sample* y, const Sample* u, const Sample* v, std::size_t width, const YuvFactors& factors,
                   Store store) {
    const YuvFactors f = factors; // a copy, so the compiler knows what is stored doesn't change it
    constexpr std::int32_t half = 1 << (fixedBits - 1);
    for (std::size_t x = 0; x < width; ++x) {
        const std::int32_t luma = (y[x] - f.yOffset) * f.y + half;
        const std::int32_t cb = u[x] - f.center;
        const std::int32_t cr = v[x] - f.center;
        store(x, toWhole(luma + cr * f.redV, white), toWhole(luma + cb * f.greenU + cr * f.greenV, white),
              toWhole(luma + cb * f.blueU, white));
    }
}

// ---- through light

/// The numbers of a curve's input: 12 bits.
constexpr std::int32_t curveWhite = 4095;
constexpr std::size_t curveSize = 4096;
/// The light of the screen's white, nits, and of the brightest of HLG's standard screen.
constexpr double screenWhite = 203;
constexpr double hlgPeak = 1000;
constexpr double screenGamma = 2.2;

/// SMPTE ST 2084: the light of a number of 0 to 1, nits, and back.
namespace pq {
constexpr double most = 10000;
constexpr double m1 = 2610.0 / 16384;
constexpr double m2 = 2523.0 / 4096 * 128;
constexpr double c1 = 3424.0 / 4096;
constexpr double c2 = 2413.0 / 4096 * 32;
constexpr double c3 = 2392.0 / 4096 * 32;

double toLight(double number) {
    const double p = std::pow(number, 1 / m2);
    return most * std::pow(std::max(0.0, p - c1) / (c2 - c3 * p), 1 / m1);
}
double toNumber(double nits) {
    const double p = std::pow(nits / most, m1);
    return std::pow((c1 + c2 * p) / (1 + c3 * p), m2);
}
} // namespace pq

/// ITU-R BT.2100's HLG: the scene's light of a number, both 0 to 1.
double hlgToScene(double number) {
    constexpr double a = 0.17883277;
    constexpr double b = 0.28466892;
    constexpr double c = 0.55991073;
    return number <= 0.5 ? number * number / 3 : (std::exp((number - c) / a) + b) / 12;
}

/// ITU-R BT.2390's tone mapping (its EETF, black left at 0): the light a screen of `screenWhite` shows for `nits` of a
/// video whose brightest is `peak`.
double toneMapped(double nits, double peak) {
    if (peak <= screenWhite) return nits;
    const double whole = pq::toNumber(peak);
    const double most = pq::toNumber(screenWhite) / whole;
    const double knee = 1.5 * most - 0.5;
    const double e = std::min(1.0, pq::toNumber(nits) / whole);
    if (e <= knee) return nits;
    const double t = (e - knee) / (1 - knee);
    const double t2 = t * t;
    const double t3 = t2 * t;
    const double bent = (2 * t3 - 3 * t2 + 1) * knee + (t3 - 2 * t2 + t) * (1 - knee) + (3 * t2 - 2 * t3) * most;
    return pq::toLight(bent * whole);
}

/// A curve's place in a table that is even in the square root: finer where it is dark, as eyes are.
std::int32_t rootIndex(float light) {
    const float held = std::min(std::max(light, 0.0F), 1.0F); // std::clamp's references don't vectorize
    // std::sqrt would set errno, which doesn't either.
    return static_cast<std::int32_t>(__builtin_elementwise_sqrt(held) * static_cast<float>(curveSize - 1) + 0.5F);
}
double lightAt(std::size_t index) {
    const double root = static_cast<double>(index) / static_cast<double>(curveSize - 1);
    return root * root;
}

/// The tables for one kind of picture.
struct LightCurves {
    explicit LightCurves(ColorSpec spec) : color{spec} {
        const auto peak = static_cast<double>(spec.peak);
        for (std::size_t i = 0; i < curveSize; ++i) {
            const double number = static_cast<double>(i) / static_cast<double>(curveSize - 1);
            const double light = lightAt(i);
            switch (spec.transfer) {
            case Transfer::Sdr:
                linear[i] = static_cast<float>(std::pow(number, screenGamma));
                gain[i] = 1;
                break;
            case Transfer::Pq:
                linear[i] = static_cast<float>(pq::toLight(number) / peak);
                gain[i] = static_cast<float>(i == 0 ? peak / screenWhite
                                                    : toneMapped(light * peak, peak) / screenWhite / light);
                break;
            case Transfer::Hlg: {
                constexpr double systemGamma = 1.2;
                linear[i] = static_cast<float>(hlgToScene(number));
                const double nits = hlgPeak * std::pow(light, systemGamma);
                gain[i] = static_cast<float>(i == 0 ? 0 : toneMapped(nits, hlgPeak) / screenWhite / light);
                break;
            }
            }
            screen[i] = static_cast<std::uint8_t>(std::lround(std::pow(light, 1 / screenGamma) * 255));
        }
    }

    ColorSpec color;
    std::array<float, curveSize> linear{};        ///< light by a color's number
    std::array<float, curveSize> gain{};          ///< the factor to the screen's light, by rootIndex(luminance)
    std::array<std::uint8_t, curveSize> screen{}; ///< the screen's number, by rootIndex(light)
};

/// Made once for a video, not for each picture: the last ones are kept (36 KB).
std::shared_ptr<const LightCurves> lightCurves(ColorSpec color) {
    color.fullRange = false; // the same curves
    static std::mutex mutex;
    static std::shared_ptr<const LightCurves> last;
    const std::scoped_lock lock{mutex};
    if (!last || last->color != color) last = std::make_shared<const LightCurves>(color);
    return last;
}

bool needsLight(ColorSpec color) { return color.transfer != Transfer::Sdr || color.matrix == ColorMatrix::Bt2020; }

/// A row's colors, a plane each.
struct LightRow {
    explicit LightRow(std::size_t width) : numbers(width * 3), light(width * 3), index(width * 3) {}

    std::vector<std::uint16_t> numbers; ///< 0 to curveWhite
    std::vector<float> light;
    std::vector<std::int32_t> index;
};

/// The `numbers` of a row to the screen's. The tables are read in passes of their own, so what is between them is
/// vectorized.
void convertLightRow(LightRow& row, std::size_t width, const LightCurves& curves, std::uint8_t* out) {
    const bool wide = curves.color.matrix == ColorMatrix::Bt2020;
    const LumaWeights weights = lumaWeights(wide ? ColorMatrix::Bt2020 : ColorMatrix::Bt709); // of the light's colors
    const auto redWeight = static_cast<float>(weights.red);
    const auto greenWeight = static_cast<float>(weights.green);
    const auto blueWeight = static_cast<float>(weights.blue);
    for (std::size_t i = 0; i < width * 3; ++i)
        row.light[i] = curves.linear[row.numbers[i]];
    float* const red = row.light.data();
    float* const green = red + width;
    float* const blue = green + width;
    std::int32_t* const index = row.index.data();
    for (std::size_t x = 0; x < width; ++x)
        index[x] = rootIndex(red[x] * redWeight + green[x] * greenWeight + blue[x] * blueWeight);
    for (std::size_t x = 0; x < width; ++x) {
        const float gain = curves.gain[static_cast<std::size_t>(index[x])];
        red[x] *= gain;
        green[x] *= gain;
        blue[x] *= gain;
    }
    for (std::size_t x = 0; wide && x < width; ++x) { // ITU-R BT.2087: BT.2020's primaries in BT.709's
        const float r = red[x];
        const float g = green[x];
        const float b = blue[x];
        red[x] = 1.6605F * r - 0.5876F * g - 0.0728F * b;
        green[x] = -0.1246F * r + 1.1329F * g - 0.0083F * b;
        blue[x] = -0.0182F * r - 0.1006F * g + 1.1187F * b;
    }
    for (std::size_t i = 0; i < width * 3; ++i)
        index[i] = rootIndex(red[i]);
    const auto screen = [&](std::size_t i) -> std::uint32_t {
        return curves.screen[static_cast<std::size_t>(index[i])];
    };
    for (std::size_t x = 0; x < width; ++x)
        storePixel(out + x * 4, screen(x), screen(x + width), screen(x + width * 2));
}

// ---- rows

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

const std::uint8_t* planeRow(const Plane& plane, int row) { return plane.data + plane.stride * row; }

/// The pixels a U and a V are for.
struct ChromaBlock {
    int across;
    int down;
};
constexpr ChromaBlock chromaBlock(PixelLayout layout) {
    switch (layout) {
    case PixelLayout::Nv12:
    case PixelLayout::I420: return {.across = 2, .down = 2};
    case PixelLayout::I422:
    case PixelLayout::Yuy2: return {.across = 2, .down = 1};
    case PixelLayout::I444:
    case PixelLayout::Bgra:
    case PixelLayout::Rgba: break;
    }
    return {.across = 1, .down = 1};
}

/// The planes the layout has are there, their rows at least as long as the visible ones.
bool hasPlanes(const Frame& frame) {
    const std::ptrdiff_t width = frame.width;
    const std::ptrdiff_t pairs = (width + 1) / 2;
    const std::ptrdiff_t sample = frame.bits > 8 ? 2 : 1;
    const auto holds = [&](std::size_t plane, std::ptrdiff_t bytes) {
        return frame.planes[plane].data && std::abs(frame.planes[plane].stride) >= bytes;
    };
    if (frame.bits < 8 || frame.bits > 16) return false;
    switch (frame.layout) {
    case PixelLayout::Nv12: return holds(0, width * sample) && holds(1, pairs * 2 * sample);
    case PixelLayout::I420:
    case PixelLayout::I422: return holds(0, width * sample) && holds(1, pairs * sample) && holds(2, pairs * sample);
    case PixelLayout::I444: return holds(0, width * sample) && holds(1, width * sample) && holds(2, width * sample);
    case PixelLayout::Yuy2: return sample == 1 && holds(0, pairs * 4);
    case PixelLayout::Bgra:
    case PixelLayout::Rgba: return sample == 1 && holds(0, width * 4);
    }
    return false;
}

/// Samples of one byte, as they are.
struct ByteSamples {
    using Sample = std::uint8_t;
    static constexpr std::size_t size = 1;
    [[nodiscard]] Sample operator()(const std::uint8_t* in) const { return *in; }
};
/// Samples of two bytes, those of more than 12 bits without what is too much for the fixed point.
struct WideSamples {
    using Sample = std::uint16_t;
    static constexpr std::size_t size = 2;
    int shift = 0;
    [[nodiscard]] Sample operator()(const std::uint8_t* in) const {
        Sample value = 0;
        std::memcpy(&value, in, sizeof value);
        return static_cast<Sample>(value >> shift);
    }
};

/// Every row of a YUV frame with a Y, a U and a V for each pixel: `convert(row, y, u, v)`.
template <class Samples, class Convert>
void eachYuvRow(const Frame& frame, Samples samples, Convert convert) {
    using Sample = Samples::Sample;
    const auto width = static_cast<std::size_t>(frame.width);
    const std::size_t pairs = (width + 1) / 2;
    // An odd width's last pair whole.
    std::vector<Sample> spread(pairs * 2 * 3);
    Sample* const luma = spread.data();
    Sample* const u = luma + pairs * 2;
    Sample* const v = u + pairs * 2;
    // `count` samples, `step` samples apart, each written once or twice.
    const auto gather = [&](const std::uint8_t* in, std::size_t step, std::size_t count, Sample* out) {
        for (std::size_t x = 0; x < count; ++x)
            out[x] = samples(in + x * step * Samples::size);
    };
    const auto spreadPairs = [&](const std::uint8_t* in, std::size_t step, Sample* out) {
        for (std::size_t x = 0; x < pairs; ++x)
            out[x * 2] = out[x * 2 + 1] = samples(in + x * step * Samples::size);
    };
    const ChromaBlock block = chromaBlock(frame.layout);
    for (int row = 0; row < frame.height; ++row) {
        const std::uint8_t* const first = planeRow(frame.planes[0], row);
        const Sample* y = luma;
        if (frame.layout == PixelLayout::Yuy2)
            gather(first, 2, width, luma);
        else if constexpr (Samples::size == 1)
            y = first;
        else
            gather(first, 1, width, luma);
        if (frame.layout == PixelLayout::Yuy2) {
            spreadPairs(first + Samples::size, 4, u);
            spreadPairs(first + 3 * Samples::size, 4, v);
        } else if (row % block.down == 0) { // else the row before's
            const bool interleaved = frame.layout == PixelLayout::Nv12;
            const std::uint8_t* const second = planeRow(frame.planes[1], row / block.down);
            const std::uint8_t* const third =
                interleaved ? second + Samples::size : planeRow(frame.planes[2], row / block.down);
            if (block.across == 1) {
                gather(second, 1, width, u);
                gather(third, 1, width, v);
            } else {
                spreadPairs(second, interleaved ? 2 : 1, u);
                spreadPairs(third, interleaved ? 2 : 1, v);
            }
        }
        convert(row, y, u, v);
    }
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

    constexpr int mostBits = 12;
    const int bits = std::min(frame.bits, mostBits);
    const auto convertAll = [&](auto samples) {
        if (needsLight(frame.color)) {
            const std::shared_ptr<const LightCurves> curves = lightCurves(frame.color);
            const YuvFactors factors = yuvFactors(frame.color, bits, curveWhite);
            LightRow light{width};
            std::uint16_t* const red = light.numbers.data();
            std::uint16_t* const green = red + width;
            std::uint16_t* const blue = green + width;
            eachYuvRow(frame, samples, [&](int row, const auto* y, const auto* u, const auto* v) {
                convertYuvRow<curveWhite>(y, u, v, width, factors,
                                          [=](std::size_t x, std::uint32_t r, std::uint32_t g, std::uint32_t b) {
                                              red[x] = static_cast<std::uint16_t>(r);
                                              green[x] = static_cast<std::uint16_t>(g);
                                              blue[x] = static_cast<std::uint16_t>(b);
                                          });
                convertLightRow(light, width, *curves, outRow(row));
            });
        } else {
            constexpr std::int32_t white = 255;
            const YuvFactors factors = yuvFactors(frame.color, bits, white);
            eachYuvRow(frame, samples, [&](int row, const auto* y, const auto* u, const auto* v) {
                std::uint8_t* const to = outRow(row);
                convertYuvRow<white>(y, u, v, width, factors,
                                     [to](std::size_t x, std::uint32_t r, std::uint32_t g, std::uint32_t b) {
                                         storePixel(to + x * 4, r, g, b);
                                     });
            });
        }
    };
    if (frame.bits == 8)
        convertAll(ByteSamples{});
    else
        convertAll(WideSamples{.shift = frame.bits - bits});
    return true;
}

} // namespace imlui::video
