// A picture for the camera's tests, in each of the raw layouts webcams have, and whether a frame shows it.
export module imlui.test.camera_pictures;

import std;

import imlui.features.camera.raw_picture;
import imlui.features.video.convert;
import imlui.features.video.frame;

using namespace imlui::camera;

namespace imlui::test {

struct Yuv {
    std::uint8_t y, u, v;
};
/// Orange and blue in BT.601, full range: Y = 0.299 R + 0.587 G + 0.114 B, U and V around 128.
constexpr Yuv orange{.y = 158, .u = 39, .v = 197};
constexpr Yuv blue{.y = 50, .u = 233, .v = 107};
constexpr std::array<int, 3> orangeRgb{255, 139, 0};
constexpr std::array<int, 3> blueRgb{21, 29, 236};

/// A picture whose left half is orange and whose right half is blue; each row has `padding` bytes of another color
/// more.
export struct Picture {
    std::vector<std::uint8_t> bytes;
    int stride = 0;
};
export Picture twoColors(RawLayout layout, int width, int height, int padding) {
    Picture p;
    if (layout == RawLayout::Rgba) {
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                for (const int c : x < width / 2 ? orangeRgb : blueRgb)
                    p.bytes.push_back(static_cast<std::uint8_t>(c));
                p.bytes.push_back(255);
            }
            p.bytes.insert(p.bytes.end(), static_cast<std::size_t>(padding), 255);
        }
        p.stride = width * 4 + padding;
        return p;
    }
    const auto at = [&](int x) { return x < width / 2 ? orange : blue; };
    const auto pad = [&](int count) { p.bytes.insert(p.bytes.end(), static_cast<std::size_t>(count), 255); };
    if (layout == RawLayout::Yuy2) {
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                p.bytes.push_back(at(x).y);
                p.bytes.push_back(x % 2 == 0 ? at(x).u : at(x).v);
            }
            pad(padding);
        }
        p.stride = width * 2 + padding;
        return p;
    }
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x)
            p.bytes.push_back(at(x).y);
        pad(padding);
    }
    p.stride = width + padding;
    if (layout == RawLayout::Nv12) {
        for (int y = 0; y < height; y += 2) {
            for (int x = 0; x < width; x += 2)
                p.bytes.insert(p.bytes.end(), {at(x).u, at(x).v});
            pad(p.stride - (width + 1) / 2 * 2);
        }
        return p;
    }
    const bool vFirst = layout == RawLayout::Yv12;
    for (const bool v : {vFirst, !vFirst}) {
        for (int y = 0; y < height; y += 2) {
            for (int x = 0; x < width; x += 2)
                p.bytes.push_back(v ? at(x).v : at(x).u);
            pad((p.stride + 1) / 2 - (width + 1) / 2);
        }
    }
    return p;
}

/// The first pixel of `frame` that is further than `tolerance` from the picture's; empty: it is that picture.
export std::string unlikeTwoColors(const video::Frame& frame, int tolerance) {
    std::vector<std::uint8_t> rgba(video::rgbaBytes(frame.width, frame.height));
    if (!video::convertToRgba(frame, rgba)) return "not converted";
    for (int y = 0; y < frame.height; ++y) {
        for (int x = 0; x < frame.width; ++x) {
            const std::array<int, 3>& color = x < frame.width / 2 ? orangeRgb : blueRgb;
            for (std::size_t c = 0; c < 3; ++c) {
                const int got = rgba[static_cast<std::size_t>(y * frame.width + x) * 4 + c];
                if (std::abs(got - color[c]) > tolerance)
                    return std::format("{},{} channel {}: {} for {}", x, y, c, got, color[c]);
            }
        }
    }
    return {};
}

} // namespace imlui::test
