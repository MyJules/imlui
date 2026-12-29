// A camera's frame made ready for an app's own C++ to look at: upright, small, with its brightness in a plane of its own,
// and its colors if they are wanted. Any thread.
//
// The picture has to be copied anyway, as the camera takes its memory back; so it is turned and made smaller in that
// one pass, and nobody after it has to think of a phone's orientation, of padded rows or of a webcam's pixel layout.
export module imlui.features.camera.upright_picture;

import std;

import imlui.features.camera.frame_receiver;
import imlui.features.video.convert;
import imlui.features.video.frame;
import imlui.features.video.planes;

export namespace imlui::camera {

/// Rows without padding, not mirrored.
struct UprightPicture {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> grey{}; ///< 0 black to 255 white, whatever range the camera's brightness has
    std::vector<std::uint8_t> rgba{}; ///< empty without `color`
};

/// Makes `out` of `frame`, its memory used again; no side longer than `longestSide` (0: any), by reductionFor(), the last
/// rows and columns that fill no block left out. `scratch` is for the colors' way there. False, `out` as it may be, for a
/// frame without a size or its planes, or with more than 8 bits, which no camera has.
[[nodiscard]] bool makeUpright(const video::Frame& frame, int longestSide, bool color, UprightPicture& out,
                               std::vector<std::uint8_t>& scratch);

} // namespace imlui::camera

module :private;

namespace imlui::camera {

namespace {

/// Where a picture of `width` x `height` pixels has its upright place in rows without padding: the index of its first
/// pixel, and the steps to the one at its right and the one below.
struct UprightPlace {
    int width;
    int height;
    std::ptrdiff_t first;
    std::ptrdiff_t across;
    std::ptrdiff_t down;
};

UprightPlace uprightPlace(int width, int height, video::Rotation rotation) {
    const std::ptrdiff_t w = width;
    const std::ptrdiff_t h = height;
    switch (rotation) {
    case video::Rotation::None: break;
    case video::Rotation::Clockwise90:
        return {.width = height, .height = width, .first = h - 1, .across = h, .down = -1};
    case video::Rotation::Clockwise180:
        return {.width = width, .height = height, .first = w * h - 1, .across = -1, .down = -w};
    case video::Rotation::Clockwise270:
        return {.width = height, .height = width, .first = (w - 1) * h, .across = -h, .down = 1};
    }
    return {.width = width, .height = height, .first = 0, .across = 1, .down = w};
}

using LevelTable = std::array<std::uint8_t, 256>;

/// The camera's brightness as 0 to 255.
constexpr LevelTable levelTable(bool fullRange) {
    LevelTable table{};
    for (int i = 0; i < 256; ++i)
        table[static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>(fullRange ? i : std::clamp(((i - 16) * 255 + 109) / 219, 0, 255));
    return table;
}
constexpr LevelTable levelsAsTheyAre = levelTable(true);
constexpr LevelTable levelsOfLimited = levelTable(false);

/// One channel of a picture: `row(y)` gives where a row starts, whose samples are `step` bytes apart.
template <class Row>
void placeChannel(const Row& row, std::ptrdiff_t step, int by, int width, int height, const UprightPlace& place,
                  const LevelTable& levels, std::uint8_t* out, std::ptrdiff_t outStep) {
    out += place.first * outStep;
    const std::ptrdiff_t across = place.across * outStep;
    const std::ptrdiff_t down = place.down * outStep;
    if (by == 1) {
        for (int y = 0; y < height; ++y, out += down) {
            const std::uint8_t* in = row(y);
            std::uint8_t* to = out;
            for (int x = 0; x < width; ++x, in += step, to += across)
                *to = levels[*in];
        }
        return;
    }
    std::vector<std::uint32_t> sums(static_cast<std::size_t>(width));
    const std::uint32_t block = static_cast<std::uint32_t>(by) * static_cast<std::uint32_t>(by);
    for (int y = 0; y < height; ++y, out += down) {
        std::ranges::fill(sums, 0u);
        for (int below = 0; below < by; ++below) {
            const std::uint8_t* in = row(y * by + below);
            for (std::uint32_t& sum : sums)
                for (int beside = 0; beside < by; ++beside, in += step)
                    sum += *in;
        }
        std::uint8_t* to = out;
        for (const std::uint32_t sum : sums) {
            *to = levels[(sum + block / 2) / block];
            to += across;
        }
    }
}

constexpr bool hasRgb(video::PixelLayout layout) {
    return layout == video::PixelLayout::Rgba || layout == video::PixelLayout::Bgra;
}

/// BT.601's brightness of a row of red, green and blue, in 256ths.
void greyRow(const std::uint8_t* in, bool redFirst, std::span<std::uint8_t> out) {
    const std::size_t red = redFirst ? 0 : 2;
    for (std::uint8_t& grey : out) {
        grey = static_cast<std::uint8_t>((in[red] * 77 + in[1] * 150 + in[2 - red] * 29 + 128) >> 8);
        in += 4;
    }
}

} // namespace

bool makeUpright(const video::Frame& frame, int longestSide, bool color, UprightPicture& out,
                 std::vector<std::uint8_t>& scratch) {
    if (frame.width <= 0 || frame.height <= 0 || frame.bits != 8 || !video::hasPlanes(frame)) return false;
    const int by = reductionFor(frame.width, frame.height, longestSide);
    const int width = frame.width / by;
    const int height = frame.height / by;
    const UprightPlace place = uprightPlace(width, height, frame.rotation);
    const std::size_t pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    out.width = place.width;
    out.height = place.height;
    out.grey.resize(pixels);
    const video::Plane& first = frame.planes[0];
    if (hasRgb(frame.layout)) {
        std::vector<std::uint8_t> grey(static_cast<std::size_t>(frame.width));
        const auto row = [&](int y) {
            greyRow(first.data + first.stride * y, frame.layout == video::PixelLayout::Rgba, grey);
            return grey.data();
        };
        placeChannel(row, 1, by, width, height, place, levelsAsTheyAre, out.grey.data(), 1);
    } else {
        const auto row = [&](int y) { return first.data + first.stride * y; };
        placeChannel(row, frame.layout == video::PixelLayout::Yuy2 ? 2 : 1, by, width, height, place,
                     frame.color.fullRange ? levelsAsTheyAre : levelsOfLimited, out.grey.data(), 1);
    }
    out.rgba.clear();
    if (!color) return true;
    scratch.resize(video::rgbaBytes(frame.width, frame.height));
    if (!video::convertToRgba(frame, scratch)) return false;
    out.rgba.resize(pixels * 4, 255);
    for (std::ptrdiff_t channel = 0; channel < 4; ++channel) {
        const auto row = [&](int y) { return scratch.data() + std::ptrdiff_t{frame.width} * 4 * y + channel; };
        placeChannel(row, 4, by, width, height, place, levelsAsTheyAre, out.rgba.data() + channel, 4);
    }
    return true;
}

} // namespace imlui::camera
