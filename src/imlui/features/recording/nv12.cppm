// A picture made ready for a video encoder: NV12, which every system's takes, at an even size, in the colors a player
// takes a file for that doesn't say (BT.601 below 720 rows, BT.709 from there on, limited range), so that they are
// right also where the encoder or the player drops what the file says of them. Any thread.
//
// A picture that has those colors already is copied; one of another YUV goes from the one to the other without RGB in
// between: U and V by a 2 x 2 matrix, Y by its share and theirs.
export module imlui.features.recording.nv12;

import std;

import imlui.features.video.color;
import imlui.features.video.frame;
import imlui.features.video.planes;

export namespace imlui::recording {

/// The size it gets: the odd column and row are left out.
[[nodiscard]] constexpr int evenSide(int side) { return side - side % 2; }
/// The colors of a picture of `height` rows as an encoder gets it.
[[nodiscard]] constexpr video::ColorSpec encodedColor(int height) {
    return {.matrix = height >= 720 ? video::ColorMatrix::Bt709 : video::ColorMatrix::Bt601};
}

/// `frame` as NV12, its time and rotation kept, `mirrored` as it is seen upright. `pixels` is used again for the
/// result's. nullopt for a frame without its planes, one of more than 8 bits, or one smaller than 2 x 2.
[[nodiscard]] std::optional<video::StoredFrame> toNv12(const video::Frame& frame, bool mirrored,
                                                       std::vector<std::uint8_t> pixels = {});

/// The middle of `picture` (toNv12()'s) alone, 1 / zoom of each side, in the size of the whole. `pixels` as there. As
/// it is the middle, it is the same however the picture is turned or mirrored.
[[nodiscard]] video::StoredFrame zoomedNv12(const video::StoredFrame& picture, double zoom,
                                            std::vector<std::uint8_t> pixels = {});

} // namespace imlui::recording

module :private;

namespace imlui::recording {

using namespace video;

namespace {

constexpr int nvBits = 16; ///< of the fixed point
constexpr std::int32_t nvFixed(double value) {
    return static_cast<std::int32_t>(value * (1 << nvBits) + (value < 0 ? -0.5 : 0.5));
}
constexpr std::uint8_t nvByte(std::int32_t fixed) {
    return static_cast<std::uint8_t>(std::clamp(fixed >> nvBits, 0, 255));
}

/// What each part of a pixel gives to the encoded one's: of a YUV frame U and V without their center, of an RGB one
/// red, green and blue. With the offsets and a half for rounding.
struct Mix {
    std::array<std::int32_t, 4> y{};
    std::array<std::int32_t, 4> u{};
    std::array<std::int32_t, 4> v{};
};

/// The rows of red, green and blue (0 to 1) to the target's Y, U and V.
std::array<std::array<double, 3>, 3> toYuv(ColorSpec target) {
    const auto [red, green, blue] = lumaWeights(target.matrix);
    constexpr double luma = 219; // limited range
    constexpr double chroma = 224;
    const double u = chroma / (2 * (1 - blue));
    const double v = chroma / (2 * (1 - red));
    return {{{red * luma, green * luma, blue * luma},
             {-red * u, -green * u, (1 - blue) * u},
             {(1 - red) * v, -green * v, -blue * v}}};
}

constexpr double nvHalf = 0.5;

Mix mixOf(const Frame& frame, ColorSpec target) {
    const auto rows = toYuv(target);
    const std::array offsets{16.0 + nvHalf, 128.0 + nvHalf, 128.0 + nvHalf};
    const bool rgb = frame.layout == PixelLayout::Rgba || frame.layout == PixelLayout::Bgra;
    const YuvShares s = yuvShares(frame.color, 8);
    // The columns: what a step of each part is in red, green and blue.
    const std::array<std::array<double, 3>, 3> parts =
        rgb ? std::array<std::array<double, 3>, 3>{{{1 / 255.0, 0, 0}, {0, 1 / 255.0, 0}, {0, 0, 1 / 255.0}}}
            : std::array<std::array<double, 3>, 3>{{{s.y, s.y, s.y}, {0, s.greenU, s.blueU}, {s.redV, s.greenV, 0}}};
    Mix mix;
    for (std::size_t out = 0; out < 3; ++out) {
        auto& to = out == 0 ? mix.y : out == 1 ? mix.u : mix.v;
        for (std::size_t in = 0; in < 3; ++in) {
            double share = 0;
            for (std::size_t c = 0; c < 3; ++c)
                share += rows[out][c] * parts[in][c];
            to[in] = nvFixed(share);
        }
        to[3] = nvFixed(offsets[out] -
                        (rgb || out != 0 ? 0
                                         : rows[0][0] * s.yOffset * parts[0][0] + rows[0][1] * s.yOffset * parts[0][1] +
                                               rows[0][2] * s.yOffset * parts[0][2]));
    }
    return mix;
}

const std::uint8_t* nvRow(const Plane& plane, int row) { return plane.data + plane.stride * row; }

constexpr std::uint8_t nvMean(int a, int b) { return static_cast<std::uint8_t>((a + b + 1) / 2); }

/// U and V of a pair of rows, one of each for two pixels, interleaved.
void gatherChroma(const Frame& frame, int upper, int lower, std::size_t width, std::uint8_t* out) {
    const std::size_t pairs = width / 2;
    switch (frame.layout) {
    case PixelLayout::Nv12: std::memcpy(out, nvRow(frame.planes[1], upper / 2), width); return;
    case PixelLayout::I420:
        for (std::size_t plane = 1; plane < 3; ++plane) {
            const std::uint8_t* const in = nvRow(frame.planes[plane], upper / 2);
            for (std::size_t x = 0; x < pairs; ++x)
                out[x * 2 + plane - 1] = in[x];
        }
        return;
    case PixelLayout::I422:
        for (std::size_t plane = 1; plane < 3; ++plane) {
            const std::uint8_t* const a = nvRow(frame.planes[plane], upper);
            const std::uint8_t* const b = nvRow(frame.planes[plane], lower);
            for (std::size_t x = 0; x < pairs; ++x)
                out[x * 2 + plane - 1] = nvMean(a[x], b[x]);
        }
        return;
    case PixelLayout::I444:
        for (std::size_t plane = 1; plane < 3; ++plane) {
            const std::uint8_t* const a = nvRow(frame.planes[plane], upper);
            const std::uint8_t* const b = nvRow(frame.planes[plane], lower);
            for (std::size_t x = 0; x < pairs; ++x)
                out[x * 2 + plane - 1] =
                    static_cast<std::uint8_t>((a[x * 2] + a[x * 2 + 1] + b[x * 2] + b[x * 2 + 1] + 2) / 4);
        }
        return;
    case PixelLayout::Yuy2: {
        const std::uint8_t* const a = nvRow(frame.planes[0], upper);
        const std::uint8_t* const b = nvRow(frame.planes[0], lower);
        for (std::size_t x = 0; x < width; ++x)
            out[x] = nvMean(a[x * 2 + 1], b[x * 2 + 1]);
        return;
    }
    case PixelLayout::Bgra:
    case PixelLayout::Rgba: return;
    }
}

const std::uint8_t* lumaRow(const Frame& frame, int row, std::size_t width, std::vector<std::uint8_t>& scratch) {
    const std::uint8_t* const in = nvRow(frame.planes[0], row);
    if (frame.layout != PixelLayout::Yuy2) return in;
    for (std::size_t x = 0; x < width; ++x)
        scratch[x] = in[x * 2];
    return scratch.data();
}

void mixLuma(const std::uint8_t* y, const std::uint8_t* chroma, std::size_t width, const Mix& mix, std::uint8_t* out) {
    const std::array<std::int32_t, 4> m = mix.y; // a copy: what is stored doesn't change it
    for (std::size_t x = 0; x < width / 2; ++x) {
        const std::int32_t both = (chroma[x * 2] - 128) * m[1] + (chroma[x * 2 + 1] - 128) * m[2] + m[3];
        out[x * 2] = nvByte(y[x * 2] * m[0] + both);
        out[x * 2 + 1] = nvByte(y[x * 2 + 1] * m[0] + both);
    }
}

void mixChroma(std::uint8_t* chroma, std::size_t width, const Mix& mix) {
    const Mix m = mix;
    for (std::size_t x = 0; x < width; x += 2) {
        const std::int32_t u = chroma[x] - 128;
        const std::int32_t v = chroma[x + 1] - 128;
        chroma[x] = nvByte(u * m.u[1] + v * m.u[2] + m.u[3]);
        chroma[x + 1] = nvByte(u * m.v[1] + v * m.v[2] + m.v[3]);
    }
}

/// Two rows of RGB: their Y, and the U and V of each four pixels' mean.
void mixRgb(const Frame& frame, int upper, int lower, std::size_t width, const Mix& mix, std::uint8_t* first,
            std::uint8_t* second, std::uint8_t* chroma) {
    const Mix m = mix;
    const std::size_t red = frame.layout == PixelLayout::Rgba ? 0 : 2;
    const std::size_t blue = 2 - red;
    const std::uint8_t* const a = nvRow(frame.planes[0], upper);
    const std::uint8_t* const b = nvRow(frame.planes[0], lower);
    const auto luma = [&](const std::uint8_t* in, std::uint8_t* out) {
        for (std::size_t x = 0; x < width; ++x, in += 4)
            out[x] = nvByte(in[red] * m.y[0] + in[1] * m.y[1] + in[blue] * m.y[2] + m.y[3]);
    };
    luma(a, first);
    luma(b, second);
    for (std::size_t x = 0; x < width; x += 2) {
        const auto four = [&](std::size_t c) {
            return (a[x * 4 + c] + a[x * 4 + 4 + c] + b[x * 4 + c] + b[x * 4 + 4 + c] + 2) / 4;
        };
        const std::int32_t r = four(red);
        const std::int32_t g = four(1);
        const std::int32_t l = four(blue);
        chroma[x] = nvByte(r * m.u[0] + g * m.u[1] + l * m.u[2] + m.u[3]);
        chroma[x + 1] = nvByte(r * m.v[0] + g * m.v[1] + l * m.v[2] + m.v[3]);
    }
}

void reversePairs(std::uint8_t* chroma, std::size_t width) {
    for (std::size_t a = 0, b = width - 2; a < b; a += 2, b -= 2) {
        std::swap(chroma[a], chroma[b]);
        std::swap(chroma[a + 1], chroma[b + 1]);
    }
}

/// Where the samples of a zoomed row or column are: between which two, and how much of the second (of 256).
struct ZoomStep {
    std::size_t first = 0;
    std::size_t next = 0;
    std::int32_t share = 0;
};
std::vector<ZoomStep> zoomSteps(std::size_t count, double zoom) {
    std::vector<ZoomStep> steps(count);
    const double size = static_cast<double>(count);
    for (std::size_t i = 0; i < count; ++i) {
        const double at = std::clamp(size / 2 + (static_cast<double>(i) + 0.5 - size / 2) / zoom - 0.5, 0.0, size - 1);
        const auto first = static_cast<std::size_t>(at);
        steps[i] = {.first = first,
                    .next = std::min(first + 1, count - 1),
                    .share = static_cast<std::int32_t>((at - static_cast<double>(first)) * 256)};
    }
    return steps;
}

/// A plane of `width` x `height` samples of `Each` bytes, zoomed.
template <std::size_t Each>
void zoomPlane(const std::uint8_t* in, std::size_t width, std::size_t height, double zoom, std::uint8_t* out) {
    const std::vector<ZoomStep> across = zoomSteps(width, zoom);
    const std::vector<ZoomStep> down = zoomSteps(height, zoom);
    const std::size_t row = width * Each;
    const std::size_t from = across.front().first * Each;
    const std::size_t to = (across.back().next + 1) * Each;
    std::vector<std::int32_t> mixed(row); // the two rows it is between, as one
    for (const ZoomStep& y : down) {
        const std::uint8_t* const upper = in + y.first * row;
        const std::uint8_t* const lower = in + y.next * row;
        for (std::size_t x = from; x < to; ++x)
            mixed[x] = upper[x] * (256 - y.share) + lower[x] * y.share;
        for (const ZoomStep& x : across)
            for (std::size_t c = 0; c < Each; ++c)
                *out++ = static_cast<std::uint8_t>(
                    (mixed[x.first * Each + c] * (256 - x.share) + mixed[x.next * Each + c] * x.share + (1 << 15)) >>
                    16);
    }
}

} // namespace

StoredFrame zoomedNv12(const StoredFrame& picture, double zoom, std::vector<std::uint8_t> pixels) {
    StoredFrame made{.time = picture.time,
                     .width = picture.width,
                     .height = picture.height,
                     .layout = picture.layout,
                     .rotation = picture.rotation,
                     .pixels = std::move(pixels)};
    made.color = picture.color;
    made.pixels.resize(picture.pixels.size());
    const auto width = static_cast<std::size_t>(picture.width);
    const auto height = static_cast<std::size_t>(picture.height);
    zoomPlane<1>(picture.pixels.data(), width, height, zoom, made.pixels.data());
    zoomPlane<2>(picture.pixels.data() + width * height, width / 2, height / 2, zoom,
                 made.pixels.data() + width * height);
    return made;
}

std::optional<StoredFrame> toNv12(const Frame& frame, bool mirrored, std::vector<std::uint8_t> pixels) {
    StoredFrame made{.time = frame.time,
                     .width = evenSide(frame.width),
                     .height = evenSide(frame.height),
                     .layout = PixelLayout::Nv12,
                     .rotation = frame.rotation,
                     .pixels = std::move(pixels)};
    if (made.width < 2 || made.height < 2 || frame.bits != 8 || !hasPlanes(frame)) return std::nullopt;
    const bool sideways = frame.rotation == Rotation::Clockwise90 || frame.rotation == Rotation::Clockwise270;
    made.color = encodedColor(made.height);
    const auto width = static_cast<std::size_t>(made.width);
    const auto height = static_cast<std::size_t>(made.height);
    made.pixels.resize(width * height * 3 / 2);

    const bool rgb = frame.layout == PixelLayout::Rgba || frame.layout == PixelLayout::Bgra;
    const bool same = !rgb && frame.color.matrix == made.color.matrix && !frame.color.fullRange;
    const Mix mix = mixOf(frame, made.color);
    std::vector<std::uint8_t> scratch(width);
    for (int pair = 0; pair < made.height / 2; ++pair) {
        // Upright left and right are the top and the bottom of a picture on its side.
        const bool flipped = mirrored && sideways;
        const int source = (flipped ? made.height / 2 - 1 - pair : pair) * 2;
        std::uint8_t* const upper = made.pixels.data() + static_cast<std::size_t>(pair) * 2 * width;
        std::uint8_t* const lower = upper + width;
        std::uint8_t* const first = flipped ? lower : upper;
        std::uint8_t* const second = flipped ? upper : lower;
        std::uint8_t* const chroma = made.pixels.data() + (height + static_cast<std::size_t>(pair)) * width;
        if (rgb) {
            mixRgb(frame, source, source + 1, width, mix, first, second, chroma);
        } else {
            gatherChroma(frame, source, source + 1, width, chroma);
            for (const auto& [row, out] : {std::pair{source, first}, std::pair{source + 1, second}}) {
                const std::uint8_t* const y = lumaRow(frame, row, width, scratch);
                if (same)
                    std::memcpy(out, y, width);
                else
                    mixLuma(y, chroma, width, mix, out);
            }
            if (!same) mixChroma(chroma, width, mix);
        }
        if (mirrored && !sideways) {
            std::reverse(upper, upper + width);
            std::reverse(lower, lower + width);
            reversePairs(chroma, width);
        }
    }
    return made;
}

} // namespace imlui::recording
