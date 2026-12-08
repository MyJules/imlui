// PNG files of RasterImages, for the UI tests' screenshots (imlui.testing.snapshots): encodePng() with stb_image_write
// (vendored for imlui_testing only), decodePng() with the library's decoder (imlui.image.decode, stb_image), and the
// file reads and writes around them.
export module imlui.testing.png;

import std;

import stb_image_write;
import imlui.image.decode;
import imlui.resources.path_text;
import imlui.testing.rasterizer;

export namespace imlui::testing {

/// `image` as a PNG file's bytes, RGB (its alpha dropped: a window's pixels are opaque). The same image gives the same
/// bytes (stb_image_write's encoder has no options that vary).
[[nodiscard]] std::vector<std::byte> encodePng(const RasterImage& image);

/// The image in PNG bytes, as RGBA. On error, `error` says why and the image is empty.
[[nodiscard]] RasterImage decodePng(std::span<const std::byte> bytes, std::string& error);

/// Reads the PNG file at `path`; `error` says why it couldn't ("" on success).
[[nodiscard]] RasterImage readPng(const std::filesystem::path& path, std::string& error);

/// Writes `image` to `path` as a PNG, making its folder. Returns why it couldn't, or "".
[[nodiscard]] std::string writePng(const std::filesystem::path& path, const RasterImage& image);

} // namespace imlui::testing

module :private;

namespace imlui::testing {

namespace {

void appendBytes(void* context, void* data, int size) {
    auto* out = static_cast<std::vector<std::byte>*>(context);
    const auto* bytes = static_cast<const std::byte*>(data);
    out->insert(out->end(), bytes, bytes + size);
}

} // namespace

std::vector<std::byte> encodePng(const RasterImage& image) {
    std::vector<std::byte> out;
    if (image.width <= 0 || image.height <= 0) return out;
    std::vector<std::uint8_t> rgb;
    rgb.reserve(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 3);
    for (std::size_t i = 0; i + 3 < image.rgba.size(); i += 4)
        rgb.insert(rgb.end(), {image.rgba[i], image.rgba[i + 1], image.rgba[i + 2]});
    if (stbiw::stbi_write_png_to_func(&appendBytes, &out, image.width, image.height, 3, rgb.data(), image.width * 3) ==
        0)
        out.clear();
    return out;
}

RasterImage decodePng(std::span<const std::byte> bytes, std::string& error) {
    RasterImage image;
    const DecodedImage decoded = decodeImage(bytes);
    if (!decoded.ok()) {
        error = decoded.error.empty() ? "not an image" : decoded.error;
        return image;
    }
    error.clear();
    image.width = decoded.width;
    image.height = decoded.height;
    image.rgba.assign(decoded.rgba.begin(), decoded.rgba.end());
    return image;
}

RasterImage readPng(const std::filesystem::path& path, std::string& error) {
    std::ifstream in{path, std::ios::binary};
    if (!in) {
        error = "can't read it";
        return {};
    }
    std::vector<char> chars{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    return decodePng(std::as_bytes(std::span{chars}), error);
}

std::string writePng(const std::filesystem::path& path, const RasterImage& image) {
    const std::vector<std::byte> bytes = encodePng(image);
    if (bytes.empty()) return "can't encode the image";
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out{path, std::ios::binary | std::ios::trunc};
    if (!out) return "can't write " + pathToUtf8Lossy(path);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out) return "can't write " + pathToUtf8Lossy(path);
    return {};
}

} // namespace imlui::testing
