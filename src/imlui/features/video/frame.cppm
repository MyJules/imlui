// A picture of a moving one, as a decoder or a camera gives it: what playback, the camera's preview and the encoders
// share. The pixels are the producer's (`keepAlive`), so nothing is copied to hand a frame over.
export module imlui.features.video.frame;

import std;

export namespace imlui::video {

/// How a frame's pixels are laid out, by the names decoders and cameras use.
enum class PixelLayout {
    Nv12, ///< 4:2:0, two planes: Y, then U and V interleaved at half the width and height
    I420, ///< 4:2:0, three planes: Y, U, V (YV12 is this with its last two planes swapped)
    I422, ///< 4:2:2, three planes: U and V at half the width
    I444, ///< 4:4:4, three planes of the full size
    Yuy2, ///< 4:2:2, one plane: Y0 U Y1 V for each two pixels
    Bgra, ///< one plane, 4 bytes a pixel; the fourth is ignored (a video is opaque)
    Rgba, ///< the same, red first
};

/// Which YUV it is: by convention BT.601 for standard definition and cameras, BT.709 from 720 rows up. BT.2020 comes
/// with its own, wider red, green and blue; the others are shown as the screen's.
enum class ColorMatrix { Bt601, Bt709, Bt2020 };

/// How much light the numbers stand for.
enum class Transfer {
    Sdr, ///< what a screen without HDR shows as it is
    Pq,  ///< SMPTE ST 2084, HDR10's: up to 10000 nits, each number a brightness of its own
    Hlg  ///< hybrid log-gamma, broadcasts' and phones': up to the screen's brightest, 1000 nits by its standard
};

/// The brightest an HDR video is taken to get when it doesn't say, nits: what most are made for.
inline constexpr float usualPeak = 1000;

/// What the numbers of a YUV frame mean; nothing to an RGB one.
struct ColorSpec {
    ColorMatrix matrix = ColorMatrix::Bt709;
    bool fullRange = false; ///< 0..255; else limited: Y 16..235, U and V 16..240 (of 8 bits; of more, the same shares)
    Transfer transfer = Transfer::Sdr;
    float peak = usualPeak; ///< of Pq: the brightest there is in it, nits (hdrPeak())

    bool operator==(const ColorSpec&) const = default;
};

/// How far to turn the picture clockwise to see it upright (a phone's recordings say so).
enum class Rotation { None, Clockwise90, Clockwise180, Clockwise270 };

/// A plane of a frame: its first row, and the bytes from a row to the next (more than a row takes when the rows are
/// padded, negative when the first row is the last in memory).
struct Plane {
    const std::uint8_t* data = nullptr;
    std::ptrdiff_t stride = 0;
};

/// A frame in its producer's memory.
struct Frame {
    double time = 0; ///< when to show it, seconds on the source's clock
    /// The visible size. A decoder's buffer may have more rows or columns (1080 rows come as 1088): skipped by the
    /// planes' `data` and strides.
    int width = 0;
    int height = 0;
    PixelLayout layout = PixelLayout::Nv12;
    /// Of a sample of the planar layouts, 8 to 16: more than 8 are the low bits of two bytes, the low byte first. P010,
    /// whose 10 bits are the high ones, is Nv12 with 16.
    int bits = 8;
    std::array<Plane, 3> planes{}; ///< as many as the layout has
    ColorSpec color{};
    Rotation rotation = Rotation::None;
    /// Holds the memory `planes` point to; let go when the frame is, on whichever thread that is.
    std::shared_ptr<void> keepAlive{};
};

/// A frame with its pixels, rows without padding: converted for the screen (Rgba), or for a shader to do so, one of the
/// layouts with planes of their own for U and V, the planes one after the other (imlui.features.video.planes).
struct StoredFrame {
    double time = 0;
    int width = 0;
    int height = 0;
    PixelLayout layout = PixelLayout::Rgba;
    int bits = 8;      ///< Frame::bits
    ColorSpec color{}; ///< nothing to an RGB one
    Rotation rotation = Rotation::None;
    std::vector<std::uint8_t> pixels{};
};

/// The bytes of a `width` x `height` picture in RGBA; 0 when a side isn't positive.
[[nodiscard]] constexpr std::size_t rgbaBytes(int width, int height) {
    return width > 0 && height > 0 ? static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4 : 0;
}

/// ColorSpec::peak from what a video says of itself, nits: the brightest pixel in it (MaxCLL), else the screen it was
/// made on (0: not said).
[[nodiscard]] constexpr float hdrPeak(double brightestPixel, double masteringScreen) {
    constexpr double least = 100;
    constexpr double most = 10000;
    const double said = brightestPixel >= least ? brightestPixel : masteringScreen;
    return said >= least ? static_cast<float>(std::min(said, most)) : usualPeak;
}

/// The size to show a picture of `width` x `height` at when its pixels are `across` : `down` wide (an anamorphic DVD's,
/// HDV's): one side is stretched, none shrunk, as browsers do. The size itself when the shape isn't said or is no
/// shape.
[[nodiscard]] inline std::pair<int, int> displaySize(int width, int height, std::int64_t across, std::int64_t down) {
    constexpr std::int64_t oddest = 16; // beyond it the file is wrong
    if (width <= 0 || height <= 0 || across <= 0 || down <= 0 || across / down >= oddest || down / across >= oddest)
        return {width, height};
    const auto stretched = [](int side, std::int64_t by, std::int64_t of) {
        return static_cast<int>(std::lround(side * (static_cast<double>(by) / static_cast<double>(of))));
    };
    return across > down ? std::pair{stretched(width, across, down), height}
                         : std::pair{width, stretched(height, down, across)};
}

} // namespace imlui::video
