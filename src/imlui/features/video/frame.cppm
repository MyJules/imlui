// A picture of a moving one, as a decoder or a camera gives it: what playback, the camera's preview and the encoders
// share. The pixels are the producer's (`keepAlive`), so nothing is copied to hand a frame over.
export module imlui.features.video.frame;

import std;

export namespace imlui::video {

/// How a frame's pixels are laid out, by the names decoders and cameras use.
enum class PixelLayout {
    Nv12, ///< 4:2:0, two planes: Y, then U and V interleaved at half the width and height
    I420, ///< 4:2:0, three planes: Y, U, V (YV12 is this with its last two planes swapped)
    Yuy2, ///< 4:2:2, one plane: Y0 U Y1 V for each two pixels
    Bgra, ///< one plane, 4 bytes a pixel; the fourth is ignored (a video is opaque)
    Rgba, ///< the same, red first
};

/// Which YUV it is: by convention BT.601 for standard definition and cameras, BT.709 from 720 rows up.
enum class ColorMatrix { Bt601, Bt709 };

/// What the numbers of a YUV frame mean; nothing to an RGB one.
struct ColorSpec {
    ColorMatrix matrix = ColorMatrix::Bt709;
    bool fullRange = false; ///< 0..255; else limited: Y 16..235, U and V 16..240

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
    std::array<Plane, 3> planes{}; ///< as many as the layout has
    ColorSpec color{};
    Rotation rotation = Rotation::None;
    /// Holds the memory `planes` point to; let go when the frame is, on whichever thread that is.
    std::shared_ptr<void> keepAlive{};
};

/// A frame converted for the screen, with its pixels: RGBA, `width` x `height`, rows without padding.
struct RgbaFrame {
    double time = 0;
    int width = 0;
    int height = 0;
    Rotation rotation = Rotation::None;
    std::vector<std::uint8_t> pixels{};
};

/// The bytes of a `width` x `height` picture in RGBA; 0 when a side isn't positive.
[[nodiscard]] constexpr std::size_t rgbaBytes(int width, int height) {
    return width > 0 && height > 0 ? static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4 : 0;
}

} // namespace imlui::video
