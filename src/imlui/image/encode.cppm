// encodePng() and encodeJpeg(): RGBA pixels to a file's bytes, with stb_image_write. screenshot() and the UI tests'
// screenshot comparison (imlui.testing.png) write their files with the first, the video feature's pictures with both.
export module imlui.image.encode;

import std;

import stb_image_write;

export namespace imlui {

/// `width` x `height` RGBA pixels (8 bits per channel, rows top to bottom) as a PNG file's bytes, RGB: the alpha is
/// dropped (a window's pixels are opaque). The same pixels give the same bytes. Empty when the size doesn't match
/// `rgba` or the encoder fails.
[[nodiscard]] std::vector<std::byte> encodePng(int width, int height, std::span<const std::uint8_t> rgba);
/// The same as a JPEG file's bytes, at `quality` (1 to 100).
[[nodiscard]] std::vector<std::byte> encodeJpeg(int width, int height, std::span<const std::uint8_t> rgba,
                                                int quality = 92);

} // namespace imlui

module :private;

namespace imlui {

namespace {

void appendBytes(void* context, void* data, int size) {
    auto* out = static_cast<std::vector<std::byte>*>(context);
    const auto* bytes = static_cast<const std::byte*>(data);
    out->insert(out->end(), bytes, bytes + size);
}

} // namespace

std::vector<std::byte> encodePng(int width, int height, std::span<const std::uint8_t> rgba) {
    std::vector<std::byte> out;
    if (width <= 0 || height <= 0 ||
        rgba.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4)
        return out;
    std::vector<std::uint8_t> rgb;
    rgb.reserve(rgba.size() / 4 * 3);
    for (std::size_t i = 0; i + 3 < rgba.size(); i += 4)
        rgb.insert(rgb.end(), {rgba[i], rgba[i + 1], rgba[i + 2]});
    if (stbiw::stbi_write_png_to_func(&appendBytes, &out, width, height, 3, rgb.data(), width * 3) == 0) out.clear();
    return out;
}

std::vector<std::byte> encodeJpeg(int width, int height, std::span<const std::uint8_t> rgba, int quality) {
    std::vector<std::byte> out;
    if (width <= 0 || height <= 0 ||
        rgba.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4)
        return out;
    if (stbiw::stbi_write_jpg_to_func(&appendBytes, &out, width, height, 4, rgba.data(), quality) == 0) out.clear();
    return out;
}

} // namespace imlui
